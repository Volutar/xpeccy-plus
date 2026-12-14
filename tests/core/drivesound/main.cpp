// The drive sound's engine (src/xcore/drivesound.cpp) on its own, from the pack the app
// ships (res/drives/fdd525):
//   pack      it loads; what it holds, and a hash of every sample decoded
//   seek      a seek at the recording's 6 ms, by time, sample for sample as Volutar's own
//             engine3 plays it: the step's head, the seek's pieces, the last step's tail
//   joins     at 3/6/12/20/30 ms a step and a turbo burst: every piece joins the one
//             before on a rising zero crossing; the steps all played, or let go past the lag
//   past      seeks out past the pack's last track (to 127, from 120, a reversal there): no
//             piece twice in a row, the joins and the level as inside, the outward start
//             only where a seek starts; a single step there and every seek inside as before
//   motor     on, off, on again in its run-down: the joins at zero crossings, it stops
//   resume    a stop cut by a start and a start by a stop: the other piece comes in at the
//             same speed, as loud, and a start is at its own level by its loop; runs of
//             five; a 30 s start; a pack's recordings of other lengths
//   output    48000 and 44100, open and in a case: the rate, no sample past int16
//   two       two drives on the motor line: one recording, +3 dB
//   pulse     the motor line on or off for less than 10 ms is not heard: a program pulsing
//             HLD every frame is silent after the run-down; the start 10 ms after the line
//   door      a door shut while it opens cuts the opening; a disk swapped, at rest or while
//             a sound plays, is heard going out and then in
// The time it takes goes to stderr, out of the comparison.
//
//   drivesound-bench <pack folder>
//   drivesound-bench <pack folder> --wav <out.wav> [--ms 6] [--clamped] [--case] <from> <to|pN> ...
//             seeks for listening, the head alone; pN a pause, --clamped the pieces as before

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "drivesound.h"

using namespace dsnd;

static std::string packDir;

static bool read_file(const std::string& name, std::vector<unsigned char>& data) {
	FILE* f = fopen((packDir + "/" + name).c_str(), "rb");
	if (!f) return false;
	data.clear();
	unsigned char buf[65536];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) data.insert(data.end(), buf, buf + n);
	fclose(f);
	return true;
}

static const char* ok(bool b) {
	return b ? "ok" : "FAIL";
}

static unsigned long long fnv(unsigned long long h, const Pcm& p) {
	for (int16_t s : p) {
		h ^= (unsigned short)s;
		h *= 0x100000001b3ULL;
	}
	return h;
}

// engine3's press(): a seek from track to target as it plays one, piece after piece
struct Press {
	const Pack& pk;
	int track = 0, target = 0, dir = 1;
	enum {IDLE, HEAD, MID, TAIL} state = IDLE;
	int lastK = 0, lastSet = 0;
	explicit Press(const Pack& p) : pk(p) {}
	int sidx(int t, int d) const {return (d > 0) ? t : pk.tracks - t;}
	const Pcm* fetch() {
		for (;;) {
			const Pcm* seg;
			int set = (dir > 0) ? DIR_IN : DIR_OUT;
			if (state == IDLE) return nullptr;
			if (state == HEAD) {
				int k = sidx(track, dir);
				seg = &pk.head[set][k];
				state = MID;
			} else if (state == MID) {
				int k = sidx(track, dir);
				seg = &pk.mid[set][k];
				track += dir;
				lastK = k;
				lastSet = set;
				state = (track == target) ? TAIL : MID;
			} else {
				seg = &pk.tail[lastSet][lastK];
				state = IDLE;
			}
			if (seg->empty()) continue;
			return seg;
		}
	}
};

static Pcm trimmed(const Pcm& p) {
	size_t a = 0, b = p.size();
	while ((a < b) && !p[a]) a++;
	while ((b > a) && !p[b - 1]) b--;
	return Pcm(p.begin() + a, p.begin() + b);
}

// steps at their times, ms from the start, through the head as the engine runs it; samples
// at the pack's rate
static Pcm render_steps(HeadLayer& h, const std::vector<std::pair<double, int>>& steps, double lenMs, int from,
		std::vector<int>* letGo = nullptr) {
	h.clear();
	h.track = from;
	int rate = h.pk->rate;
	Pcm out;
	long long n = (long long)(lenMs * rate / 1000);
	size_t si = 0;
	for (long long t = 0; t < n; t++) {
		while ((si < steps.size()) && ((long long)(steps[si].first * rate / 1000) <= t)) {
			h.step(t, steps[si].second);
			si++;
		}
		int was = h.stats.dropped;
		float v = h.next(t);
		if (letGo)		// where the steps let go left the head
			for (int i = was; i < h.stats.dropped; i++) letGo->push_back(h.track);
		out.push_back((int16_t)std::max(-32768.0f, std::min(32767.0f, v)));
	}
	return out;
}

static void seek_steps(std::vector<std::pair<double, int>>& ev, double at, int from, int to, double rate) {
	int d = (to > from) ? 1 : -1;
	for (int i = 0; i < abs(to - from); i++) ev.push_back({at + i * rate, d});
}

// a seek from at to to, its steps after t; at moves there, the time after it is returned
static double seek_on(std::vector<std::pair<double, int>>& ev, double t, int& at, int to, double rate) {
	seek_steps(ev, t, at, to, rate);
	t += abs(to - at) * rate;
	at = to;
	return t;
}

static void test_pack(Engine* e) {
	const Pack& pk = e->pack();
	printf("== pack\n");
	printf("%s, by %s, %i Hz\n", pk.name.c_str(), pk.author.c_str(), pk.rate);
	printf("tracks %i; a step's mid %i samples after it, chained within %i, let go %i behind\n",
		pk.tracks, pk.lat, pk.chainIv, pk.lagCap);
	unsigned long long h = 0xcbf29ce484222325ULL;
	long long n = 0;
	for (int s = 0; s < 2; s++)
		for (int k = 0; k < pk.tracks; k++) {
			h = fnv(fnv(fnv(h, pk.head[s][k]), pk.mid[s][k]), pk.tail[s][k]);
			n += pk.head[s][k].size() + pk.mid[s][k].size() + pk.tail[s][k].size();
		}
	for (const Pcm* p : {&pk.motorStart, &pk.motorLoop, &pk.motorEnd, &pk.diskIn, &pk.diskOut}) {
		h = fnv(h, *p);
		n += p->size();
	}
	printf("%lli samples, hash %016llx\n", n, h);
	printf("the door: open %zu samples, shut %zu, hash %016llx\n", pk.doorOpen.size(), pk.doorShut.size(),
		fnv(fnv(0xcbf29ce484222325ULL, pk.doorOpen), pk.doorShut));
	bool heads = true;
	for (int s = 0; s < 2; s++)
		for (int k = 0; k < pk.tracks; k++)
			if (pk.lead[s][k] > (int)pk.head[s][k].size()) heads = false;
	printf("every head's lead inside it: %s\n", ok(heads));
	printf("every case chain read: %s\n", ok(!pk.chain[PART_HEAD].bq.empty() && !pk.chain[PART_MOTOR].bq.empty()
		&& !pk.chain[PART_DISK].bq.empty()));
}

static void test_seek(Engine* e) {
	printf("== seek\n");
	int pairs[][2] = {{0, 40}, {40, 0}, {0, 83}, {83, 0}, {10, 11}, {50, 49}, {5, 80}, {80, 3}, {20, 60}};
	for (auto& p : pairs) {
		Press ref(e->pack());
		ref.track = p[0];
		ref.target = p[1];
		ref.dir = (p[1] > p[0]) ? 1 : -1;
		ref.state = Press::HEAD;
		Pcm want;
		while (const Pcm* s = ref.fetch()) want.insert(want.end(), s->begin(), s->end());
		std::vector<std::pair<double, int>> ev;
		seek_steps(ev, 0, p[0], p[1], 6.0);
		HeadLayer h;
		h.pk = &e->pack();
		Pcm got = render_steps(h, ev, 3000, p[0]);
		size_t lead = 0;
		while ((lead < got.size()) && !got[lead]) lead++;
		Pcm a = trimmed(want), b = trimmed(got);
		printf("%i to %i: %zu samples, the same: %s; heard %.1f ms after the step\n", p[0], p[1], a.size(),
			ok(a == b), lead * 1000.0 / e->pack().rate);
	}
}

static void test_joins(Engine* e) {
	printf("== joins\n");
	std::vector<std::pair<int, int>> joins;
	for (double rate : {3.0, 6.0, 12.0, 20.0, 30.0, 0.02}) {
		joins.clear();
		HeadLayer h;
		h.pk = &e->pack();
		h.joins = &joins;
		std::vector<std::pair<double, int>> ev;
		double t = 100;
		ev.push_back({t, 1});
		t += 400;
		ev.push_back({t, -1});
		t += 400;
		seek_steps(ev, t, 0, 40, rate);
		t += 40 * rate + 500;
		seek_steps(ev, t, 40, 0, rate);
		t += 40 * rate + 500;
		seek_steps(ev, t, 0, 20, rate);
		t += 20 * rate + 60;			// a seek while the tail of one before rings
		seek_steps(ev, t, 20, 5, rate);
		t += 15 * rate + 500;
		seek_steps(ev, t, 5, 80, rate);
		t += 75 * rate + 1500;
		render_steps(h, ev, t, 0);
		int bad = 0;
		for (auto& j : joins)
			if (!((j.first < 0) && (j.second >= 0))) bad++;
		int steps = (int)ev.size();
		bool all = (h.stats.played + h.stats.dropped == steps) && h.q.empty();
		bool lag = (rate >= 3.0) ? (h.stats.dropped == 0) : (h.stats.dropped > 0);
		printf("%g ms: %i steps, %i joins, on a rising crossing: %s; played or let go: %s; let go only past the lag: %s; chained %i, own head %i\n",
			rate, steps, (int)joins.size(), ok(!bad), ok(all), ok(lag), h.stats.chained, h.stats.separate);
	}
}

// the RMS of v[a, b), clipped to it; 0 for nothing
template <typename T> static double rms_of(const std::vector<T>& v, long long a, long long b) {
	a = std::max(0LL, a);
	b = std::min((long long)v.size(), b);
	double s = 0;
	for (long long i = a; i < b; i++) s += (double)v[i] * v[i];
	return (b > a) ? sqrt(s / (b - a)) : 0;
}

// the motor switched on and off at these times (ms): the output and every change of piece,
// where the one left stood and where the next came in
struct MotorRun {
	struct Join {
		const Pcm* from; int cut; const Pcm* to; int at; size_t i;
		double gain;		// the level the one left had got to by its end (1: its own)
	};
	std::vector<float> out;
	std::vector<Join> joins;		// between a start and an end
	std::vector<Join> loops;		// a start into its loop
	int fromRest = 0, fromFull = 0;		// starts entered at their first sample, ends likewise
};

static MotorRun run_motor(const Pack& pk, const std::vector<std::pair<double, bool>>& ev, double secs) {
	MotorLayer m;
	m.pk = &pk;
	MotorRun r;
	size_t ei = 0;
	const Pcm* was = nullptr;
	int wasPos = 0;
	double wasGain = 1.0;
	for (long long t = 0; t < (long long)(secs * pk.rate); t++) {
		while ((ei < ev.size()) && ((long long)(ev[ei].first * pk.rate / 1000) <= t)) {
			m.on = ev[ei].second;
			ei++;
		}
		r.out.push_back(m.next());
		const Pcm* p = m.cur.p;
		if (p && (p != was)) {
			int at = m.cur.pos - 1;
			if ((p == &pk.motorStart) && !at) r.fromRest++;
			if ((p == &pk.motorEnd) && !at) r.fromFull++;
			MotorRun::Join j = {was, wasPos, p, at, r.out.size() - 1, wasGain};
			bool ends = (was == &pk.motorStart) || (was == &pk.motorEnd);
			if (ends && ((p == &pk.motorStart) || (p == &pk.motorEnd))) r.joins.push_back(j);
			if ((was == &pk.motorStart) && (p == &pk.motorLoop)) r.loops.push_back(j);
		}
		if (p) {
			was = p;
			wasPos = m.cur.pos;
			wasGain = m.gain;
		} else if (m.state == MotorLayer::OFF) {
			was = nullptr;
		}
	}
	return r;
}

// the largest step from a sample to the next in the recordings, or round the loop
static int own_step(const Pack& pk) {
	int own = 0;
	for (const Pcm* p : {&pk.motorStart, &pk.motorLoop, &pk.motorEnd})
		for (size_t i = 1; i < p->size(); i++) own = std::max(own, abs((*p)[i] - (*p)[i - 1]));
	if (!pk.motorLoop.empty()) own = std::max(own, abs(pk.motorLoop.front() - pk.motorLoop.back()));
	return own;
}

static int most_step(const std::vector<float>& o, size_t a, size_t b) {
	int most = 0;
	for (size_t i = std::max<size_t>(a, 1); (i <= b) && (i < o.size()); i++)
		most = std::max(most, (int)fabsf(o[i] - o[i - 1]));
	return most;
}

static bool silent_after(const MotorRun& r, const Pack& pk, double secs) {
	for (size_t i = r.out.size() - (size_t)(secs * pk.rate); i < r.out.size(); i++)
		if (r.out[i] != 0) return false;
	return true;
}

// --- past the pack's last track

static double piece_db(const Pcm& p) {
	return 20 * log10(std::max(1e-4, rms_of(p, 0, (long long)p.size())));
}

struct PastRun {
	std::vector<std::pair<int, int>> mids, joins;
	std::vector<int> letGo;
	Pcm out;
};

// seeks through the head alone, each straight after the one before, ms a step
static PastRun past_run(const Pack& pk, int from, const std::vector<int>& to, double ms, bool edge = true) {
	PastRun r;
	HeadLayer h;
	h.pk = &pk;
	h.edge = edge;
	h.mids = &r.mids;
	h.joins = &r.joins;
	std::vector<std::pair<double, int>> ev;
	double t = 10;
	int at = from;
	for (int x : to) t = seek_on(ev, t, at, x, ms);
	r.out = render_steps(h, ev, t + 1000, from, &r.letGo);
	return r;
}

static int twice_in_a_row(const PastRun& r) {
	int n = 0;
	for (size_t i = 1; i < r.mids.size(); i++)
		if (r.mids[i] == r.mids[i - 1]) n++;
	return n;
}

// from one seek's piece to the next: the step at the join, the level's change
static int piece_jump(const Pack& pk, std::pair<int, int> a, std::pair<int, int> b) {
	const Pcm& x = pk.mid[a.first][a.second];
	const Pcm& y = pk.mid[b.first][b.second];
	return (x.empty() || y.empty()) ? 0 : abs(y.front() - x.back());
}

static double piece_change(const Pack& pk, std::pair<int, int> a, std::pair<int, int> b) {
	return fabs(piece_db(pk.mid[b.first][b.second]) - piece_db(pk.mid[a.first][a.second]));
}

static void test_past(Engine* e) {
	printf("== past\n");
	const Pack& pk = e->pack();
	int T = pk.tracks, s = HeadLayer::OUT_START;
	// what inside gives, piece to piece as recorded: the step at the join, the level's change
	// (the outward start left out: it is heard only where a seek starts, as recorded)
	int jumpIn = 0;
	double levelIn = 0;
	for (int set = 0; set < 2; set++)
		for (int k = (set == DIR_OUT) ? s : 0; k + 1 < T; k++) {
			jumpIn = std::max(jumpIn, piece_jump(pk, {set, k}, {set, k + 1}));
			levelIn = std::max(levelIn, piece_change(pk, {set, k}, {set, k + 1}));
		}
	struct {int from; std::vector<int> to;} runs[] = {{0, {127, 0}}, {50, {127}}, {120, {0}}, {127, {0}},
		{80, {86, 80}}, {T - 1, {T + 1, T - 1, T + 1}}, {T + 1, {0}}, {T + 2, {0}}, {T + 3, {T - 20}},
		{T + 1, {127}}};
	for (auto& rn : runs) {
		for (double ms : {6.0, 3.0}) {
			PastRun r = past_run(pk, rn.from, rn.to, ms);
			// the outward start (the knock and its run-up) only where a seek starts out from the
			// pack's last track or past it: there, first and in order; nowhere else
			bool startsOut = (rn.from >= T) && (rn.to[0] < rn.from);
			int twice = twice_in_a_row(r), knocks = 0, jump = 0, spliced = 0;
			bool start = true;
			double level = 0;
			for (size_t i = 0; i < r.mids.size(); i++) {
				bool inStart = (r.mids[i].first == DIR_OUT) && (r.mids[i].second < s);
				if (inStart && !r.mids[i].second) knocks++;
				if (inStart != (startsOut && ((int)i < s))) start = false;
				if (inStart && (r.mids[i].second != (int)i)) start = false;
				if (!i) continue;
				// one set to the next (the head turned back) and the recorded start aside
				bool fromStart = (r.mids[i - 1].first == DIR_OUT) && (r.mids[i - 1].second < s);
				if ((r.mids[i].first == r.mids[i - 1].first) && !fromStart) {
					if (r.mids[i].second != r.mids[i - 1].second + 1) {	// a join not recorded
						jump = std::max(jump, piece_jump(pk, r.mids[i - 1], r.mids[i]));
						spliced++;
					}
					level = std::max(level, piece_change(pk, r.mids[i - 1], r.mids[i]));
				}
			}
			bool rising = true;
			for (auto& j : r.joins)
				if (!((j.first < 0) && (j.second >= 0))) rising = false;
			std::string path = std::to_string(rn.from);
			for (int x : rn.to) path += " to " + std::to_string(x);
			printf("%s at %g ms: %zu pieces, none twice in a row: %s; on a rising crossing: %s; %i joins not recorded, the largest jump %i (inside %i): %s; the largest level change %.1f dB (inside %.1f): %s; the knock %i, the start only where it starts: %s\n",
				path.c_str(), ms, r.mids.size(), ok(!twice), ok(rising), spliced, jump, jumpIn, ok(jump <= jumpIn), level, levelIn,
				ok(level <= levelIn + 1e-9), knocks, ok(start));
		}
	}
	// a single step out there is main's: its head, the clamped piece, its tail
	for (int dir : {1, -1}) {
		HeadLayer h;
		h.pk = &pk;
		Pcm got = render_steps(h, {{10, dir}}, 1000, 100);
		int set = (dir > 0) ? DIR_IN : DIR_OUT, k = h.sidx(100, dir);
		Pcm want = pk.head[set][k];
		want.insert(want.end(), pk.mid[set][k].begin(), pk.mid[set][k].end());
		want.insert(want.end(), pk.tail[set][k].begin(), pk.tail[set][k].end());
		printf("a single step %s at track 100: the clamped step's own: %s\n", (dir > 0) ? "in" : "out",
			ok(trimmed(got) == trimmed(want)));
	}
	// steps let go at the edge (a seek faster than the recorded one, a turbo's burst): no piece
	// twice in a row either
	std::vector<double> fast = {0.02};
	for (int r10 = 20; r10 < 60; r10++) fast.push_back(r10 / 10.0);
	int played = 0, letGo = 0, atEdge = 0, twice = 0;
	for (auto& rn : runs)
		for (double ms : fast) {
			PastRun r = past_run(pk, rn.from, rn.to, ms);
			played++;
			letGo += (int)r.letGo.size();
			for (int x : r.letGo) atEdge += (x >= T - s - 1);
			twice += twice_in_a_row(r);
		}
	printf("the same at 2.0-5.9 ms a step and a turbo, %i runs: %i steps let go, %i with the head at %i or past after them; none twice in a row: %s\n",
		played, letGo, atEdge, T - s - 1, ok(!twice));
	// random seeks round the pack's end, turns, pauses and bursts among them (steps let go
	// either way), on packs too short for the edge pieces (1, 2, 5 tracks) and this one: every
	// piece one the pack holds; on this one, no chained piece the one before (a step with its
	// own head plays the clamped one, as main)
	for (int n : {1, 2, 5, T}) {
		Pack sp = pk;
		for (int set = 0; set < 2; set++) {
			sp.head[set].resize(n);
			sp.mid[set].resize(n);
			sp.tail[set].resize(n);
			sp.lead[set].resize(n);
		}
		sp.tracks = n;
		unsigned rs = 7;
		auto rnd = [&rs](int m) {rs = rs * 1103515245u + 12345u; return (int)((rs >> 8) % (unsigned)m);};
		const double rates[] = {6.0, 3.0, 1.0, 0.02};
		int pieces = 0, outside = 0, again = 0;
		for (int run = 0; run < 300; run++) {
			HeadLayer h;
			h.pk = &sp;
			std::vector<std::pair<int, int>> mids;
			std::vector<char> chained;
			h.mids = &mids;
			h.midChained = &chained;
			std::vector<std::pair<double, int>> ev;
			int from = std::max(0, n - 8 + rnd(52)), at = from;
			double t = 10;
			for (int seg = 0; seg < 12; seg++) {
				t = seek_on(ev, t, at, std::max(0, n - 8 + rnd(52)), rates[rnd(4)]);
				if (!rnd(4)) t += rnd(40);
			}
			render_steps(h, ev, t + 1000, from);
			pieces += (int)mids.size();
			for (size_t i = 0; i < mids.size(); i++) {
				if ((mids[i].second < 0) || (mids[i].second >= n)) outside++;
				if (i && chained[i] && (mids[i] == mids[i - 1])) again++;
			}
		}
		if (n < T)
			printf("a pack of %i tracks, 300 random seeks round its end: %i pieces, all in the pack: %s; %i chained twice in a row (the clamped ones, as main)\n",
				n, pieces, ok(!outside), again);
		else
			printf("this pack, 300 random seeks round its end: %i pieces, all in the pack: %s; none chained twice in a row: %s\n",
				pieces, ok(!outside), ok(!again));
	}
	// inside the pack nothing moved: the same renders as main's (the hash) and as the clamped pieces
	unsigned long long hs = 0xcbf29ce484222325ULL;
	bool same = true;
	for (double ms : {6.0, 3.0, 12.0, 0.02}) {
		for (const std::vector<int>& to : {std::vector<int>{T, 0, 40, 5, 80, 20, T, 0}, std::vector<int>{T - 1, T, 0}}) {
			int from = (to.size() > 3) ? 0 : T;
			Pcm got = past_run(pk, from, to, ms).out;
			if (got != past_run(pk, from, to, ms, false).out) same = false;
			hs = fnv(hs, got);
		}
	}
	printf("inside the pack, seeks at 6, 3, 12 ms and a turbo: hash %016llx; as with the clamped pieces: %s\n", hs, ok(same));
}

static void test_motor(Engine* e) {
	printf("== motor\n");
	const Pack& pk = e->pack();
	MotorRun r = run_motor(pk, {{100, true}, {1600, false}, {1900, true}, {2700, false}}, 6);
	printf("on, off, on in its run-down, off: no jump past the recordings' own or the loop's: %s\n",
		ok(most_step(r.out, 1, r.out.size()) <= own_step(pk) + 2));
	printf("it runs down and stops: %s\n", ok(silent_after(r, pk, 1.0)));
}

// at each join between a start and an end: the same speed on both sides, no step past the
// recordings' own, as loud just after as just before (or as its own recording, where that is
// quieter); and a start into its loop: up to its own level by then, no step
struct Verdict {bool speed = true, step = true, level = true, loop = true;};

static Verdict judge_joins(const Pack& pk, const MotorRun& r) {
	MotorLayer m;
	m.pk = &pk;
	int w = pk.rate / 100, own = own_step(pk);
	Verdict v;
	for (const MotorRun::Join& j : r.joins) {
		if (fabsf(m.speed(j.to, j.at) - m.speed(j.from, j.cut)) > 0.05f) v.speed = false;
		if (most_step(r.out, j.i - 2, j.i + 2) > own + 2) v.step = false;
		double before = rms_of(r.out, (long long)j.i - w, (long long)j.i);
		size_t a = j.i;		// from where it is heard: a silence it comes in on is skipped
		while ((a + 1 < r.out.size()) && (a < j.i + 4 * w) && (r.out[a] == 0)) a++;
		double after = rms_of(r.out, (long long)a, (long long)a + w);
		long long at = j.at + (long long)(a - j.i);
		double want = std::min(before, rms_of(*j.to, at, at + w));
		if ((after > before * 1.41 + 1) || (after < want / 1.41 - 1)) v.level = false;
	}
	for (const MotorRun::Join& j : r.loops)
		if ((j.gain < 0.999) || (most_step(r.out, j.i - 2, j.i + 2) > own + 2)) v.loop = false;
	return v;
}

// a start in a run-down comes in where the motor's speed is, at the level it had, and the
// other way round; in a run of them a start comes in at rest only once the run-down before
// it is over
static void test_resume(Engine* e) {
	printf("== resume\n");
	const Pack& pk = e->pack();
	for (double c : {50.0, 150.0, 245.0, 400.0}) {
		MotorRun r = run_motor(pk, {{0, true}, {1500, false}, {1500 + c, true}, {3000, false}}, 4);
		Verdict v = judge_joins(pk, r);
		bool in = (r.joins.size() == 1) && (r.joins[0].to == &pk.motorStart) && (r.joins[0].at > 0);
		printf("a stop cut by a start at %g ms: the start entered at %.0f ms: %s; the same speed: %s; no step: %s; as loud: %s; into the loop at its own level, no step: %s\n",
			c, in ? r.joins[0].at * 1000.0 / pk.rate : -1.0, ok(in), ok(v.speed), ok(v.step), ok(v.level),
			ok(v.loop && (r.loops.size() == 2)));
	}
	for (double c : {30.0, 60.0, 90.0}) {
		MotorRun r = run_motor(pk, {{0, true}, {c, false}}, 1.5);
		Verdict v = judge_joins(pk, r);
		bool in = (r.joins.size() == 1) && (r.joins[0].to == &pk.motorEnd) && (r.joins[0].at > 0);
		printf("a start cut by a stop at %g ms: the end entered at %.0f ms: %s; the same speed: %s; no step: %s; as loud: %s; it stops: %s\n",
			c, in ? r.joins[0].at * 1000.0 / pk.rate : -1.0, ok(in), ok(v.speed), ok(v.step), ok(v.level), ok(silent_after(r, pk, 0.5)));
	}
	// SPACE.SCL with Fast Disk Access: on for 90 ms, off for 550 (the run-down over each
	// time); and a quicker run
	struct {const char* name; double on, off;} runs[] = {{"on 90 ms, off 550 ms", 90, 550}, {"on 60 ms, off 245 ms", 60, 245}};
	for (auto& rn : runs) {
		std::vector<std::pair<double, bool>> ev = {{0, true}, {2000, false}};
		double t = 2000;
		for (int k = 0; k < 5; k++) {
			ev.push_back({t += rn.off, true});
			ev.push_back({t += rn.on, false});
		}
		MotorRun r = run_motor(pk, ev, t / 1000 + 1.5);
		Verdict v = judge_joins(pk, r);
		printf("five times %s: %i joins; from rest %i, from full speed %i; the same speed: %s; no step: %s; as loud: %s; into the loop: %s; it stops: %s\n",
			rn.name, (int)r.joins.size(), r.fromRest, r.fromFull, ok(v.speed), ok(v.step), ok(v.level), ok(v.loop),
			ok(silent_after(r, pk, 0.5)));
	}
	// a start silent for 20 ms where it is entered: it comes in under its own level after it
	{
		Pack p = pk;
		long long a = (long long)(0.050 * pk.rate), b = (long long)(0.075 * pk.rate);
		std::fill(p.motorStart.begin() + a, p.motorStart.begin() + b, (int16_t)0);
		MotorRun r = run_motor(p, {{0, true}, {1500, false}, {1745, true}, {3000, false}}, 4);
		bool under = (r.joins.size() == 1) && (r.joins[0].to == &p.motorStart);
		if (under) {
			const MotorRun::Join& j = r.joins[0];
			size_t k = j.i;
			while ((k < r.out.size()) && (r.out[k] == 0)) k++;
			int w = pk.rate / 100, at = j.at + (int)(k - j.i);
			double heard = rms_of(r.out, (long long)k, (long long)k + w);
			under = (j.at >= a) && (j.at < b) && (heard < 0.5 * rms_of(p.motorStart, at, at + w));
		}
		printf("a start silent where it is entered: under its own level after it: %s\n", ok(under));
	}
	// an end with an offset, never crossing zero: it is entered where the speed is, not at
	// its last sample
	{
		Pack p = pk;
		int lo = 0;
		for (int16_t x : p.motorEnd) lo = std::min(lo, (int)x);
		for (int16_t& x : p.motorEnd) x = (int16_t)std::min(32767, x - lo + 100);
		MotorRun r = run_motor(p, {{0, true}, {60, false}}, 1.5);
		Verdict v = judge_joins(p, r);
		bool in = (r.joins.size() == 1) && (r.joins[0].to == &p.motorEnd);
		printf("an end with an offset, cut into at 60 ms: entered at %.0f ms; the same speed: %s\n",
			in ? r.joins[0].at * 1000.0 / pk.rate : -1.0, ok(in && v.speed));
	}
	// a 30 s start and end, the end at half its level: a start entered 5 s in rises over
	// 25 s, and is at its own level by the loop (a float's gain there: -0.6 dB)
	{
		Pack p = pk;
		Pcm s, d;
		while (s.size() < 30u * pk.rate) s.insert(s.end(), pk.motorStart.begin(), pk.motorStart.end());
		while (d.size() < 30u * pk.rate) for (int16_t x : pk.motorEnd) d.push_back((int16_t)(x / 2));
		p.motorStart = s;
		p.motorEnd = d;
		MotorRun r = run_motor(p, {{0, true}, {31000, false}, {56000, true}, {82000, false}}, 83);
		Verdict v = judge_joins(p, r);
		bool in = (r.joins.size() == 1) && (r.joins[0].to == &p.motorStart) && (r.loops.size() == 2);
		printf("a 30 s start, entered 5 s in: %s; as loud: %s; into the loop at its own level, no step: %s\n",
			ok(in), ok(v.level), ok(v.loop));
	}
	// a folder pack's recordings of other lengths, none of them a reason to stop working
	struct {const char* name; int start, end;} odd[] = {{"a 1-sample start, a 10-sample end", 1, 10},
		{"no start", 0, -1}, {"no end", -1, 0}, {"neither", 0, 0}};
	for (auto& o : odd) {
		Pack p = pk;
		if (o.start >= 0) p.motorStart.resize(o.start);
		if (o.end >= 0) p.motorEnd.resize(o.end);
		// and a start that a stop catches before the run-down it cuts has got to its crossing
		std::vector<std::pair<double, bool>> ev = {{0, true}, {500, false}, {530, true}, {530.03, false}};
		double t = 1000;
		ev.push_back({t, true});
		ev.push_back({t += 500, false});
		for (int k = 0; k < 5; k++) {
			ev.push_back({t += 3, true});
			ev.push_back({t += 2, false});
		}
		MotorRun r = run_motor(p, ev, t / 1000 + 1.5);
		bool fine = true;
		for (float v : r.out)
			if (!std::isfinite(v) || (fabsf(v) > 32767)) fine = false;
		// with an end of 100 ms or more, every stop is heard running down 20..60 ms after it
		const char* heard = "n/a (an end under 100 ms)";
		if ((int)p.motorEnd.size() >= p.rate / 10) {
			bool all = true;
			for (const auto& x : ev) {
				if (x.second) continue;
				bool any = false;
				long long i0 = (long long)((x.first + 20) * p.rate / 1000), i1 = (long long)((x.first + 60) * p.rate / 1000);
				for (long long i = i0; (i < i1) && (i < (long long)r.out.size()); i++)
					if (r.out[i] != 0) any = true;
				if (!any) all = false;
			}
			heard = ok(all);
		}
		printf("%s, five quick stops and starts: finite, inside int16: %s; every stop heard: %s; it stops: %s\n", o.name,
			ok(fine), heard, ok(silent_after(r, p, 0.5)));
	}
}

static void test_output(Engine* e) {
	printf("== output\n");
	for (int rate : {48000, 44100}) {
		for (int inCase = 0; inCase < 2; inCase++) {
			e->silence();
			e->set_rate(rate);
			e->set_case(inCase != 0);
			e->disk(0, true);
			e->motor(1);
			long long n = 8LL * rate, made = 0;
			float peak = 0;
			bool finite = true;
			double sum2 = 0;
			for (long long i = 0; i < n; i++) {
				if (i == rate * 2) e->step(0, 1, 40);
				if (i == rate * 3) e->step(1, -1, 1);
				if (i == rate * 4) e->motor(0);
				if (i == rate * 5) e->disk(0, false);
				if (i == rate * 6) e->door(1, true);
				if (i == rate * 7) e->door(1, false);
				float v = e->next();
				if (!std::isfinite(v)) finite = false;
				peak = std::max(peak, fabsf(v));
				sum2 += (double)v * v;
				made++;
			}
			// and at rest after: nothing
			bool rest = true;
			for (long long i = 0; i < 2LL * rate; i++)
				if (e->next() != 0) rest = false;
			printf("%i, %s: %lli samples, finite: %s, inside int16: %s, heard: %s, silent after: %s\n", rate,
				inCase ? "in a case" : "open", made, ok(finite), ok(peak < 32767), ok(sqrt(sum2 / made) > 30), ok(rest));
		}
	}
	e->set_case(false);
	e->set_rate(e->pack().rate);
}

// the drives taken anew (a reset, a rewind) while a step's head sounds: its step is gone,
// the head plays out and the layer comes to rest
static void test_place(Engine* e) {
	printf("== place\n");
	e->silence();
	e->set_rate(e->pack().rate);
	e->step(0, 1, 1);
	HeadLayer& h = e->head(0);
	bool inHead = false, finite = true;
	for (int i = 0; (i < e->pack().rate) && !inHead; i++) {
		if (!std::isfinite(e->next())) finite = false;
		inHead = (h.state == HeadLayer::HEAD);
	}
	e->place(0, 10);
	for (int i = 0; i < e->pack().rate; i++)
		if (!std::isfinite(e->next())) finite = false;
	printf("taken anew in a head: it plays out and rests: %s\n",
		ok(inHead && finite && h.q.empty() && (h.state == HeadLayer::IDLE) && (h.track == 10)));
}

// two drives on the motor line: one recording, about +3 dB over one (two
// motors' hums do not add in phase), not +6 dB, and no second copy beating against it
static double motors_rms(Engine* e, int count) {
	int rate = e->pack().rate;
	e->silence();
	e->motor(0);
	for (int i = 0; i < rate; i++) e->next();		// the run-down over
	e->silence();
	e->motor(count);
	double s2 = 0;
	long long n = 0;
	for (long long i = 0; i < 6LL * rate; i++) {
		float v = e->next();
		if (i >= rate) {
			s2 += (double)v * v;
			n++;
		}
	}
	e->motor(0);
	return sqrt(s2 / n);
}

static void test_two(Engine* e) {
	printf("== two\n");
	e->set_rate(e->pack().rate);
	for (int inCase = 0; inCase < 2; inCase++) {
		e->set_case(inCase != 0);
		double db = 20 * log10(motors_rms(e, 2) / motors_rms(e, 1));
		printf("%s: two drives about 3 dB over one: %s\n", inCase ? "in a case" : "open",
			ok((db > 2.5) && (db < 3.5)));
	}
	e->set_case(false);
}

// the motor line on (count) or off at these times (ms), the engine at rate: what came out
static std::vector<float> run_line(Engine* e, int rate, const std::vector<std::pair<double, int>>& ev, double secs) {
	e->set_rate(rate);
	e->silence();
	e->motor(0);		// the drives taken anew, stopped
	std::vector<float> out;
	size_t ei = 0;
	for (long long i = 0; i < (long long)(secs * rate); i++) {
		while ((ei < ev.size()) && ((long long)(ev[ei].first * rate / 1000) <= i)) e->motor(ev[ei++].second);
		out.push_back(e->next());
	}
	return out;
}

static bool zero(const std::vector<float>& o, double fromS, double toS, int rate) {
	for (size_t i = (size_t)(fromS * rate); (i < (size_t)(toS * rate)) && (i < o.size()); i++)
		if (o[i] != 0) return false;
	return true;
}

static double rms_of(const std::vector<float>& o, double fromS, double toS, int rate) {
	double s2 = 0;
	size_t a = (size_t)(fromS * rate), b = std::min(o.size(), (size_t)(toS * rate));
	for (size_t i = a; i < b; i++) s2 += (double)o[i] * o[i];
	return (b > a) ? sqrt(s2 / (b - a)) : 0;
}

// The motor line pulsed shorter than 10 ms is not heard, either way: work 005.TRD's
// program raises HLD for 0.15 ms every frame (a RESTORE with h=1, then MR low), which once
// played the start's first kick and the end's last samples 50 times a second
static void test_pulse(Engine* e) {
	printf("== pulse\n");
	e->set_case(false);
	// on 1 s, off; from 2 s on 7 of every 976 samples at 48000 for 3 s, two drives
	int rate = 48000;
	std::vector<std::pair<double, int>> ev = {{0, 2}, {1000, 0}};
	for (int k = 0; k < 3 * rate / 976; k++) {
		double t = 2000 + k * 976 * 1000.0 / rate;
		ev.push_back({t, 2});
		ev.push_back({t + 7 * 1000.0 / rate, 0});
	}
	std::vector<float> o = run_line(e, rate, ev, 5.5);
	printf("a load, then 0.15 ms of every 20 ms: the run heard, nothing after its run-down: %s\n",
		ok((rms_of(o, 0.2, 0.9, rate) > 30) && zero(o, 1.5, 5.5, rate)));
	// a gap of 1 ms in a run (SPACE.SCL with Fast Disk Access on): as if there were none
	rate = e->pack().rate;
	std::vector<float> gap = run_line(e, rate, {{0, 1}, {2000, 0}, {2001, 1}, {4000, 0}}, 5);
	std::vector<float> none = run_line(e, rate, {{0, 1}, {4000, 0}}, 5);
	printf("a gap of 1 ms in a run is not heard: %s\n", ok(gap == none));
	// the start heard 10 ms on: its first sounding sample, against the recording's
	size_t first = 0, own = 0;
	while ((first < none.size()) && (none[first] == 0)) first++;
	const Pcm& st = e->pack().motorStart;
	while ((own < st.size()) && (st[own] == 0)) own++;
	printf("the start heard 10 ms after the line: %s\n", ok(first == (size_t)(rate / 100) + own));
	// short runs: 9 ms is not heard, 11, 15 and 22 ms (SPACE's shortest) are, and run down
	for (double ms : {9.0, 11.0, 15.0, 22.0}) {
		std::vector<float> r = run_line(e, rate, {{0, 1}, {ms, 0}}, 2);
		bool heard = rms_of(r, 0, 0.5, rate) > 0;
		printf("on %g ms: %s, silent after: %s\n", ms, heard ? "heard" : "not heard", ok(zero(r, 1.0, 2.0, rate)));
	}
	// a line mostly on is heard, one mostly off is not: on 9 ms, off 1, for 1 s, and the other way
	for (int mostly = 1; mostly >= 0; mostly--) {
		std::vector<std::pair<double, int>> pv;
		for (int k = 0; k < 100; k++) {
			pv.push_back({k * 10.0, 1});
			pv.push_back({k * 10.0 + (mostly ? 9 : 1), 0});
		}
		pv.push_back({1000, 0});
		std::vector<float> r = run_line(e, rate, pv, 2.5);
		printf("on %i ms of every 10: %s\n", mostly ? 9 : 1, (rms_of(r, 0, 1, rate) > 0) ? "heard" : "not heard");
	}
	// Drive Sound switched off while the motor runs, on again once it has stopped: the drives
	// taken anew, nothing heard
	run_line(e, rate, {{0, 1}}, 1);
	e->silence();
	e->motor(0);
	bool quietOn = true;
	for (int i = 0; i < rate; i++)
		if (e->next() != 0) quietOn = false;
	printf("silenced running, taken anew stopped: nothing heard: %s\n", ok(quietOn));
}

// the door shut 50 ms after it began to open: the shut heard at once, not after the whole
// opening; the opening cut at a zero crossing
static void test_door(Engine* e) {
	printf("== door\n");
	const Pack& pk = e->pack();
	int rate = pk.rate;
	e->silence();
	e->set_case(false);
	e->set_rate(rate);
	e->door(0, true);
	for (int i = 0; i < rate / 20; i++) e->next();
	e->door(0, false);
	long long left = 0;
	for (long long i = 0; i < 4LL * rate; i++) {
		if (e->next() != 0) left = i + 1;
	}
	// what sounded after the shut: about the shut's own length, not the opening's rest too
	long long shut = (long long)pk.doorShut.size();
	printf("the shut follows at once: %s\n", ok((left >= shut) && (left < shut + 2100)));
	// a disk swapped for another: out and in at the same sample, both heard, one after the other
	e->silence();
	e->disk(0, false);
	e->disk(0, true);
	long long last = 0;
	for (long long i = 0; i < 4LL * rate; i++) {
		if (e->next() != 0) last = i + 1;
	}
	long long both = (long long)(pk.diskOut.size() + pk.diskIn.size());
	printf("a disk swapped: out, then in: %s\n", ok((last > both - 2100) && (last <= both)));
	// ...and again while the disk put in before still sounds: that one cut, out and in follow
	e->silence();
	e->disk(0, true);
	for (int i = 0; i < rate / 10; i++) e->next();
	e->disk(0, false);
	e->disk(0, true);
	last = 0;
	for (long long i = 0; i < 4LL * rate; i++) {
		if (e->next() != 0) last = i + 1;
	}
	printf("a disk swapped while one sounds: out, then in: %s\n", ok((last > both - 2100) && (last < both + 2100)));
}

// a pack's text read with care: a cue line of no whole number skipped, numbers out of their
// range or not finite refused; skip() leaves the engine as next() would
static bool loads_with(const std::string& file, const std::string& extra, std::string& err) {
	FileReader rd = [&](const std::string& name, std::vector<unsigned char>& data) {
		if (!read_file(name, data)) return false;
		if (name == file) data.insert(data.begin(), extra.begin(), extra.end());
		return true;
	};
	Engine* e = Engine::load(rd, err);
	delete e;
	return e != nullptr;
}

static void test_guards(Engine* e) {
	printf("== guards\n");
	std::string err;
	printf("a cue line starting 1.5 skipped: %s\n", ok(loads_with("fdd5_out_0_83_cue.txt", "1.5 2 3 4\n", err)));
	bool refused = true;
	for (const char* bad : {"rate = nan\n", "level = inf\n", "gain.head = 1e300\n", "seek.ms = 0\n",
			"case.head = peak 900 1e300 4\n", "case.disk = echo 0.7 nan\n", "case.motor = gain 1e9\n"}) {
		// the last of a key counts: the bad line after the file's own
		FileReader rd = [&](const std::string& name, std::vector<unsigned char>& data) {
			if (!read_file(name, data)) return false;
			if (name == "pack.conf") {
				data.push_back('\n');
				data.insert(data.end(), bad, bad + strlen(bad));
			}
			return true;
		};
		Engine* x = Engine::load(rd, err);
		if (x) refused = false;
		delete x;
	}
	printf("numbers out of range, inf and nan refused: %s\n", ok(refused));
	// a pack with no door sounds (the last of a key counts): it loads, and the door is not heard
	FileReader noDoor = [&](const std::string& name, std::vector<unsigned char>& data) {
		if (!read_file(name, data)) return false;
		if (name == "pack.conf") {
			const char* none = "\ndoor.open =\ndoor.shut =\n";
			data.insert(data.end(), none, none + strlen(none));
		}
		return true;
	};
	Engine* nd = Engine::load(noDoor, err);
	bool quiet = nd && nd->pack().doorOpen.empty();
	if (nd) {
		nd->door(0, true);
		for (int i = 0; i < 4096; i++)
			if (nd->next() != 0) quiet = false;
	}
	delete nd;
	printf("no door in the pack: loads, the door silent: %s\n", ok(quiet));
	// skip() against next(): the same events, then the same samples
	int rate = 48000;
	std::string err2;
	Engine* a = Engine::load(read_file, err2);
	Engine* b = Engine::load(read_file, err2);
	bool same = a && b;
	if (same) {
		for (Engine* x : {a, b}) {
			x->set_rate(rate);
			x->set_case(true);
			x->disk(0, true);
			x->motor(1);
			x->step(0, 1, 30);
		}
		for (int i = 0; i < rate / 3; i++) a->next();
		b->skip(rate / 3);
		for (int i = 0; i < rate / 10; i++)
			if (fabsf(a->next() - b->next()) > 0.01f) same = false;
	}
	delete a;
	delete b;
	printf("skip() as next() would: %s\n", ok(same));
	(void)e;
}

static void time_it(Engine* e) {
	e->silence();
	e->set_rate(48000);
	e->set_case(true);
	e->motor(2);
	auto t0 = std::chrono::steady_clock::now();
	long long n = 60LL * 48000;
	float sink = 0;
	for (long long i = 0; i < n; i++) {
		if ((i % 24000) == 0) e->step(i % 48000 ? 0 : 1, (i / 48000) % 2 ? -1 : 1, 40);
		sink += e->next();
	}
	double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	fprintf(stderr, "a minute at 48000, in a case, two motors, a 40-track seek every half second: %.1f ms (%g)\n",
		s * 1000, (double)(sink != 0));
}

static void put32(FILE* f, unsigned v) {
	unsigned char b[4] = {(unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24)};
	fwrite(b, 1, 4, f);
}

static void put16(FILE* f, unsigned v) {
	unsigned char b[2] = {(unsigned char)v, (unsigned char)(v >> 8)};
	fwrite(b, 1, 2, f);
}

// --wav: seeks played for listening, the head alone at the pack's rate, into a mono WAV
static int render_wav(Engine* e, int argc, char** argv) {
	std::string out;
	double ms = 6;
	bool clamped = false;
	bool inCase = false;
	std::vector<std::string> path;
	for (int i = 2; i < argc; i++) {
		std::string a = argv[i];
		if ((a == "--wav") && (i + 1 < argc)) out = argv[++i];
		else if ((a == "--ms") && (i + 1 < argc)) ms = atof(argv[++i]);
		else if (a == "--clamped") clamped = true;
		else if (a == "--case") inCase = true;
		else path.push_back(a);
	}
	if (out.empty() || (path.size() < 2) || !isdigit((unsigned char)path[0][0]) || (ms <= 0)) {
		fprintf(stderr, "usage: drivesound-bench <pack folder> --wav <out.wav> [--ms 6] [--clamped] [--case] <from> <to|pN> ...\n"
			"  pN: a pause of N ms; --clamped: the clamped pieces past the pack, as before\n");
		return 2;
	}
	const Pack& pk = e->pack();
	e->set_rate(pk.rate);
	e->set_case(inCase);
	e->head(0).edge = !clamped;
	int at = atoi(path[0].c_str());
	e->place(0, at);
	std::vector<std::pair<double, int>> ev;
	double t = 100;
	for (size_t i = 1; i < path.size(); i++) {
		if (path[i][0] == 'p') {
			t += atof(path[i].c_str() + 1);
			continue;
		}
		t = seek_on(ev, t, at, atoi(path[i].c_str()), ms);
	}
	long long n = (long long)((t + 1500) * pk.rate / 1000);
	std::vector<int16_t> pcm;
	size_t si = 0;
	for (long long i = 0; i < n; i++) {
		while ((si < ev.size()) && ((long long)(ev[si].first * pk.rate / 1000) <= i)) {
			e->step(0, ev[si].second, 1);
			si++;
		}
		pcm.push_back((int16_t)std::max(-32768.0f, std::min(32767.0f, e->next())));
	}
	FILE* f = fopen(out.c_str(), "wb");
	if (!f) {
		fprintf(stderr, "%s: not written\n", out.c_str());
		return 1;
	}
	unsigned bytes = (unsigned)pcm.size() * 2;
	fwrite("RIFF", 1, 4, f);
	put32(f, 36 + bytes);
	fwrite("WAVEfmt ", 1, 8, f);
	put32(f, 16);
	put16(f, 1);
	put16(f, 1);
	put32(f, pk.rate);
	put32(f, pk.rate * 2);
	put16(f, 2);
	put16(f, 16);
	fwrite("data", 1, 4, f);
	put32(f, bytes);
	fwrite(pcm.data(), 2, pcm.size(), f);
	fclose(f);
	fprintf(stderr, "%s: %.2f s\n", out.c_str(), pcm.size() / (double)pk.rate);
	return 0;
}

int main(int argc, char** argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: drivesound-bench <pack folder> [--wav ...]\n");
		return 2;
	}
	packDir = argv[1];
	std::string err;
	auto t0 = std::chrono::steady_clock::now();
	Engine* e = Engine::load(read_file, err);
	fprintf(stderr, "the pack read and decoded in %.1f ms\n",
		std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 1000);
	if (!e) {
		printf("== pack\nnot loaded: %s\n", err.c_str());
		return 1;
	}
	if (argc > 2) {
		int rc = render_wav(e, argc, argv);
		delete e;
		return rc;
	}
	test_pack(e);
	test_seek(e);
	test_joins(e);
	test_past(e);
	test_motor(e);
	test_resume(e);
	test_output(e);
	test_place(e);
	test_two(e);
	test_pulse(e);
	test_door(e);
	test_guards(e);
	time_it(e);
	delete e;
	return 0;
}
