// The drive sound's engine (src/xcore/drivesound.cpp) on its own, from the pack the app
// ships (res/drives/fdd525):
//   pack      it loads; what it holds, and a hash of every sample decoded
//   seek      a seek at the recording's 6 ms, by time, sample for sample as Volutar's own
//             engine3 plays it: the step's head, the seek's pieces, the last step's tail
//   joins     at 3/6/12/20/30 ms a step and a turbo burst: every piece joins the one
//             before on a rising zero crossing; the steps all played, or let go past the lag
//   past      a seek across the whole seek recording and back: each piece once a way, in
//             order. Seeks past the seek's last track (to 127, from 120, a reversal there), on
//             the pack cut to as many pieces as steps and to 100 when its seek is longer: no
//             piece twice in a row, the joins and the level as inside (on a pack's own end),
//             the outward start only where a seek starts; a single step there (its track's
//             piece) and every seek inside as before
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
// Each pack after the first (res/drives/fdd35), the same in sections named after its folder,
// the first pack's recordings' own cases aside, and:
//   whole     a single step from every track its recording, sample for sample, as the cue
//             pack.conf names cuts it; from the second step on the seek's pieces
//   rates     a seek at 12 ms plays the pieces recorded at 12 ms, sample for sample; what every
//             other rate plays; rates mixed at random; the keys of such a seek
//   picks     the motor switched on 30 times: the first start after each disk put in, the
//             other starts, the loops and the ends each picked; the same seed, the same sound
//   guards    the lines of a cue taken, the motor's lists, steps.whole read with care
//   mixed     drive A heard as the first pack and B as this one: each as it is alone, a motor each
// The time it takes goes to stderr, out of the comparison.
//
//   drivesound-bench <pack folder> [<pack folder> ...]
//   drivesound-bench <pack folder> --wav <out.wav> [--ms 6] [--clamped] [--case] <from> <to|pN> ...
//             seeks for listening, the head alone; pN a pause, --clamped the pieces as before
//   drivesound-bench <pack folder> --demo <out.wav> [--case]
//             a session for listening: a disk in, the motor, engine3's --demo steps and seeks,
//             the motor on and off, the door, the disk out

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
#include "dr_flac.h"

using namespace dsnd;

static std::string packDir;
static int write_wav(const std::string& out, const std::vector<int16_t>& pcm, int rate);
static std::string secPrefix;	// "": the first pack's sections; else its folder's name and a space

static void section(const char* name) {
	printf("== %s%s\n", secPrefix.c_str(), name);
}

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
	bool fresh = false;		// the mid after a head: with whole steps, the step's own window
	explicit Press(const Pack& p) : pk(p) {}
	// the step's index and the seek's piece's, clamped as the engine does
	static int clamp_idx(int t, int d, int n) {return std::max(0, std::min(n - 1, (d > 0) ? t : n - t));}
	int sidx(int t, int d) const {return clamp_idx(t, d, pk.tracks);}
	int pidx(int t, int d) const {return clamp_idx(t, d, pk.seekTracks);}
	const Pcm* fetch() {
		for (;;) {
			const Pcm* seg;
			int set = (dir > 0) ? DIR_IN : DIR_OUT;
			if (state == IDLE) return nullptr;
			if (state == HEAD) {
				int k = sidx(track, dir);
				seg = &pk.head[set][k];
				state = MID;
				fresh = true;
			} else if (state == MID) {
				int k = sidx(track, dir);
				seg = (pk.whole && fresh) ? &pk.win[set][k] : &pk.mid[set][pidx(track, dir)];
				fresh = false;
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

// the motor's recordings: the starts, the first start, the loops, the ends
static std::vector<const Pcm*> motor_pieces(const Pack& pk) {
	std::vector<const Pcm*> v;
	for (const Pcm& p : pk.motorStart) v.push_back(&p);
	if (!pk.motorFirst.empty()) v.push_back(&pk.motorFirst);
	for (const Pcm& p : pk.motorLoop) v.push_back(&p);
	for (const Pcm& p : pk.motorEnd) v.push_back(&p);
	return v;
}

// every start (the first too) or every end of a pack's copy, changed alike
template <typename F> static void each_start(Pack& p, F f) {
	for (Pcm& s : p.motorStart) f(s);
	if (!p.motorFirst.empty()) f(p.motorFirst);
}

template <typename F> static void each_end(Pack& p, F f) {
	for (Pcm& s : p.motorEnd) f(s);
}

static size_t shortest(const std::vector<Pcm>& v) {
	size_t n = v.empty() ? 0 : v[0].size();
	for (const Pcm& p : v) n = std::min(n, p.size());
	return n;
}

// a recording's length up to its last sound
static size_t trimmed_end(const Pcm& p) {
	size_t b = p.size();
	while (b && !p[b - 1]) b--;
	return b;
}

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
	section("pack");
	printf("%s, by %s, %i Hz\n", pk.name.c_str(), pk.author.c_str(), pk.rate);
	std::string seek = (pk.seekTracks == pk.tracks) ? "" : ", the seek " + std::to_string(pk.seekTracks);
	printf("tracks %i%s; a step's mid %i samples after it, chained within %i, let go %i behind\n",
		pk.tracks, seek.c_str(), pk.lat, pk.chainIv, pk.lagCap);
	unsigned long long h = 0xcbf29ce484222325ULL;
	long long n = 0;
	for (int s = 0; s < 2; s++) {
		for (int k = 0; k < pk.tracks; k++) {
			h = fnv(fnv(fnv(h, pk.head[s][k]), pk.mid[s][k]), pk.tail[s][k]);
			n += pk.head[s][k].size() + pk.mid[s][k].size() + pk.tail[s][k].size();
		}
		for (int k = pk.tracks; k < pk.seekTracks; k++) {	// an equal pack's hash as before
			h = fnv(h, pk.mid[s][k]);
			n += pk.mid[s][k].size();
		}
	}
	for (const Pcm* p : motor_pieces(pk)) {
		h = fnv(h, *p);
		n += p->size();
	}
	for (const Pcm* p : {&pk.diskIn, &pk.diskOut}) {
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
	if ((pk.motorStart.size() > 1) || !pk.motorFirst.empty() || (pk.motorLoop.size() > 1) || (pk.motorEnd.size() > 1)
			|| pk.whole || (pk.knock != 4))
		printf("the motor: %zu starts%s, %zu loops, %zu ends; a single step whole: %s; the outward knock %i pieces\n",
			pk.motorStart.size(), pk.motorFirst.empty() ? "" : " and the first", pk.motorLoop.size(), pk.motorEnd.size(),
			pk.whole ? "yes" : "no", pk.knock);
}

static void test_seek(Engine* e) {
	section("seek");
	int pairs[][2] = {{0, 40}, {40, 0}, {0, 83}, {83, 0}, {10, 11}, {50, 49}, {5, 80}, {80, 3}, {20, 60},
		{0, 127}, {127, 0}, {100, 30}};
	for (auto& p : pairs) {
		if (std::max(p[0], p[1]) > e->pack().seekTracks) continue;	// engine3 knows no end of the seek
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
	section("joins");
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
			int kp = pk.piece_kind(p), kw = pk.piece_kind(was);
			if ((kp == PIECE_START) && !at) r.fromRest++;
			if ((kp == PIECE_END) && !at) r.fromFull++;
			MotorRun::Join j = {was, wasPos, p, at, r.out.size() - 1, wasGain};
			bool ends = (kw == PIECE_START) || (kw == PIECE_END);
			if (ends && ((kp == PIECE_START) || (kp == PIECE_END))) r.joins.push_back(j);
			if ((kw == PIECE_START) && (kp == PIECE_LOOP)) r.loops.push_back(j);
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
	for (const Pcm* p : motor_pieces(pk))
		for (size_t i = 1; i < p->size(); i++) own = std::max(own, abs((*p)[i] - (*p)[i - 1]));
	for (const Pcm& l : pk.motorLoop)
		if (!l.empty()) own = std::max(own, abs(l.front() - l.back()));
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

// seeks round the end of pk's seek, label before each line; judged: joins and level held to inside's
static void past_runs(const Pack& pk, const std::string& label, bool judged) {
	int S = pk.seekTracks, s = pk.knock;
	// what inside gives, piece to piece as recorded: the step at the join, the level's change
	// (the outward start left out: it is heard only where a seek starts, as recorded)
	int jumpIn = 0;
	double levelIn = 0;
	for (int set = 0; set < 2; set++)
		for (int k = (set == DIR_OUT) ? s : 0; k + 1 < S; k++) {
			jumpIn = std::max(jumpIn, piece_jump(pk, {set, k}, {set, k + 1}));
			levelIn = std::max(levelIn, piece_change(pk, {set, k}, {set, k + 1}));
		}
	struct {int from; std::vector<int> to;} runs[] = {{0, {127, 0}}, {50, {127}}, {120, {0}}, {127, {0}},
		{80, {86, 80}}, {S - 1, {S + 1, S - 1, S + 1}}, {S + 1, {0}}, {S + 2, {0}}, {S + 3, {S - 20}},
		{S + 1, {127}}};
	for (auto& rn : runs) {
		for (double ms : {6.0, 3.0}) {
			PastRun r = past_run(pk, rn.from, rn.to, ms);
			// the outward start (the knock and its run-up) only where a seek starts out from the
			// seek's last track or past it: there, first and in order; nowhere else
			bool startsOut = (rn.from >= S) && (rn.to[0] < rn.from);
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
			std::string vj = judged ? std::string(": ") + ok(jump <= jumpIn) : "";
			std::string vl = judged ? std::string(": ") + ok(level <= levelIn + 1e-9) : "";
			printf("%s%s at %g ms: %zu pieces, none twice in a row: %s; on a rising crossing: %s; %i joins not recorded, the largest jump %i (inside %i)%s; the largest level change %.1f dB (inside %.1f)%s; the knock %i, the start only where it starts: %s\n",
				label.c_str(), path.c_str(), ms, r.mids.size(), ok(!twice), ok(rising), spliced, jump, jumpIn, vj.c_str(),
				level, levelIn, vl.c_str(), knocks, ok(start));
		}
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
			for (int x : r.letGo) atEdge += (x >= S - s - 1);
			twice += twice_in_a_row(r);
		}
	printf("%sthe same at 2.0-5.9 ms a step and a turbo, %i runs: %i steps let go, %i with the head at %i or past after them; none twice in a row: %s\n",
		label.c_str(), played, letGo, atEdge, S - s - 1, ok(!twice));
}

// pk with its seek cut to its first n pieces a set (and its steps, if fewer)
static Pack cut_pack(const Pack& pk, int n) {
	Pack sp = pk;
	for (int set = 0; set < 2; set++) {
		sp.mid[set].resize(n);
		sp.into[set].resize(n);
		if (n < pk.tracks) {
			sp.head[set].resize(n);
			sp.tail[set].resize(n);
			sp.lead[set].resize(n);
			sp.win[set].resize(n);
		}
	}
	for (Seek& s : sp.more) {
		s.seekTracks = std::min(n, s.seekTracks);
		for (int set = 0; set < 2; set++) {
			s.mid[set].resize(s.seekTracks);
			s.into[set].resize(s.seekTracks);
			int& last = s.into[set].back();		// no piece after it to go on in
			last = std::min(last, (int)s.mid[set].back().size());
		}
	}
	sp.tracks = std::min(n, pk.tracks);
	sp.seekTracks = n;
	return sp;
}

static void test_past(Engine* e) {
	section("past");
	const Pack& pk = e->pack();
	int T = pk.tracks, S = pk.seekTracks;
	// across the whole seek and straight back (a disk of 128 cylinders): every piece recorded,
	// once each way, in order
	{
		PastRun r = past_run(pk, 0, {S, 0}, 6.0);
		bool order = ((int)r.mids.size() == 2 * S);
		for (int i = 0; order && (i < 2 * S); i++)
			if (r.mids[i] != std::make_pair((i < S) ? (int)DIR_IN : (int)DIR_OUT, i % S)) order = false;
		bool rising = true;
		for (auto& j : r.joins)
			if (!((j.first < 0) && (j.second >= 0))) rising = false;
		printf("0 to %i to 0 at 6 ms: %zu pieces, each recorded one once a way, in order: %s; on a rising crossing: %s\n",
			S, r.mids.size(), ok(order), ok(rising));
	}
	// the rules past a seek's end: on this pack if it ends there, else on it cut to as many
	// pieces as steps (as the packs before) and to 100 (between the steps' end and 127)
	if (S == T) {
		past_runs(pk, "", true);
	} else {
		past_runs(cut_pack(pk, T), "a seek of " + std::to_string(T) + ": ", false);
		past_runs(cut_pack(pk, 100), "a seek of 100: ", false);
	}
	// a single step out there: its head, its track's piece, its tail - the last step's head and
	// tail past the steps, the piece past the seek the last one (the step whole with steps.whole)
	for (int at : {100, 127})
		for (int dir : {1, -1}) {
			HeadLayer h;
			h.pk = &pk;
			Pcm got = render_steps(h, {{10, dir}}, 1000, at);
			int set = (dir > 0) ? DIR_IN : DIR_OUT, k = h.sidx(at, dir);
			Pcm want = pk.head[set][k];
			const Pcm& m = pk.whole ? pk.win[set][k] : pk.mid[set][h.pidx(at, dir, pk)];
			want.insert(want.end(), m.begin(), m.end());
			want.insert(want.end(), pk.tail[set][k].begin(), pk.tail[set][k].end());
			printf("a single step %s at track %i: the last step's head and tail, %s: %s\n", (dir > 0) ? "in" : "out", at,
				pk.whole ? "its window" : "the track's piece", ok(trimmed(got) == trimmed(want)));
		}
	// random seeks round the seek's end, turns, pauses and bursts among them (steps let go
	// either way), on packs too short for the edge pieces (1, 2, 5 tracks), on one of as many
	// pieces as steps and on this one: every piece one the pack holds; on the last two, no
	// chained piece the one before (a step with its own head plays its track's, as main)
	std::vector<int> sizes = {1, 2, 5, T};
	if (S > T) sizes.push_back(S);
	for (int n : sizes) {
		Pack sp = cut_pack(pk, n);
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
		std::string what = (n < T) ? "a pack of " + std::to_string(n) + " tracks"
			: (n == T) ? std::string("this pack") : "its seek of " + std::to_string(n);
		std::string twice = (n < T) ? std::to_string(again) + " chained twice in a row (the clamped ones, as main)"
			: std::string("none chained twice in a row: ") + ok(!again);
		printf("%s, 300 random seeks round its end: %i pieces, all in the pack: %s; %s\n", what.c_str(), pieces,
			ok(!outside), twice.c_str());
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
	section("motor");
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
	section("resume");
	const Pack& pk = e->pack();
	// another pack: the stops cut where its shortest end still runs, and the cases made of the
	// first pack's recordings left to it
	bool own = !secPrefix.empty();
	double endMs = shortest(pk.motorEnd) * 1000.0 / pk.rate;
	std::vector<double> cuts = {50.0, 150.0, 245.0, 400.0};
	if (own) cuts = {round(endMs * 0.2), round(endMs * 0.5), round(endMs * 0.8)};
	for (double c : cuts) {
		MotorRun r = run_motor(pk, {{0, true}, {1500, false}, {1500 + c, true}, {3000, false}}, 4);
		Verdict v = judge_joins(pk, r);
		bool in = (r.joins.size() == 1) && (pk.piece_kind(r.joins[0].to) == PIECE_START) && (r.joins[0].at > 0);
		printf("a stop cut by a start at %g ms: the start entered at %.0f ms: %s; the same speed: %s; no step: %s; as loud: %s; into the loop at its own level, no step: %s\n",
			c, in ? r.joins[0].at * 1000.0 / pk.rate : -1.0, ok(in), ok(v.speed), ok(v.step), ok(v.level),
			ok(v.loop && (r.loops.size() == 2)));
	}
	for (double c : {30.0, 60.0, 90.0}) {
		MotorRun r = run_motor(pk, {{0, true}, {c, false}}, 1.5);
		Verdict v = judge_joins(pk, r);
		bool in = (r.joins.size() == 1) && (pk.piece_kind(r.joins[0].to) == PIECE_END) && (r.joins[0].at > 0);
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
	if (own) return;
	// a start silent for 20 ms where it is entered: it comes in under its own level after it
	{
		Pack p = pk;
		long long a = (long long)(0.050 * pk.rate), b = (long long)(0.075 * pk.rate);
		each_start(p, [&](Pcm& x) {std::fill(x.begin() + a, x.begin() + b, (int16_t)0);});
		MotorRun r = run_motor(p, {{0, true}, {1500, false}, {1745, true}, {3000, false}}, 4);
		bool under = (r.joins.size() == 1) && (p.piece_kind(r.joins[0].to) == PIECE_START);
		if (under) {
			const MotorRun::Join& j = r.joins[0];
			size_t k = j.i;
			while ((k < r.out.size()) && (r.out[k] == 0)) k++;
			int w = pk.rate / 100, at = j.at + (int)(k - j.i);
			double heard = rms_of(r.out, (long long)k, (long long)k + w);
			under = (j.at >= a) && (j.at < b) && (heard < 0.5 * rms_of(*j.to, at, at + w));
		}
		printf("a start silent where it is entered: under its own level after it: %s\n", ok(under));
	}
	// an end with an offset, never crossing zero: it is entered where the speed is, not at
	// its last sample
	{
		Pack p = pk;
		each_end(p, [&](Pcm& e) {
			int lo = 0;
			for (int16_t x : e) lo = std::min(lo, (int)x);
			for (int16_t& x : e) x = (int16_t)std::min(32767, x - lo + 100);
		});
		MotorRun r = run_motor(p, {{0, true}, {60, false}}, 1.5);
		Verdict v = judge_joins(p, r);
		bool in = (r.joins.size() == 1) && (p.piece_kind(r.joins[0].to) == PIECE_END);
		printf("an end with an offset, cut into at 60 ms: entered at %.0f ms; the same speed: %s\n",
			in ? r.joins[0].at * 1000.0 / pk.rate : -1.0, ok(in && v.speed));
	}
	// a 30 s start and end, the end at half its level: a start entered 5 s in rises over
	// 25 s, and is at its own level by the loop (a float's gain there: -0.6 dB)
	{
		Pack p = pk;
		each_start(p, [&](Pcm& x) {
			Pcm s;
			while (s.size() < 30u * pk.rate) s.insert(s.end(), x.begin(), x.end());
			x = s;
		});
		each_end(p, [&](Pcm& x) {
			Pcm d;
			while (d.size() < 30u * pk.rate) for (int16_t y : x) d.push_back((int16_t)(y / 2));
			x = d;
		});
		MotorRun r = run_motor(p, {{0, true}, {31000, false}, {56000, true}, {82000, false}}, 83);
		Verdict v = judge_joins(p, r);
		bool in = (r.joins.size() == 1) && (p.piece_kind(r.joins[0].to) == PIECE_START) && (r.loops.size() == 2);
		printf("a 30 s start, entered 5 s in: %s; as loud: %s; into the loop at its own level, no step: %s\n",
			ok(in), ok(v.level), ok(v.loop));
	}
	// a folder pack's recordings of other lengths, none of them a reason to stop working
	struct {const char* name; int start, end;} odd[] = {{"a 1-sample start, a 10-sample end", 1, 10},
		{"no start", 0, -1}, {"no end", -1, 0}, {"neither", 0, 0}};
	for (auto& o : odd) {
		Pack p = pk;
		if (o.start >= 0) each_start(p, [&](Pcm& x) {x.resize(o.start);});
		if (o.end >= 0) each_end(p, [&](Pcm& x) {x.resize(o.end);});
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
		if ((int)shortest(p.motorEnd) >= p.rate / 10) {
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
	section("output");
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
	section("place");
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
	e->seed(7);		// the same recordings for one drive and two
	e->motor_of(0).first = false;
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
	section("two");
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
	e->seed(7);		// the same picks each run, from the first start
	e->motor_of(0).first = true;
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

// the motor line on or off for less than 10 ms is not heard, either way
static void test_pulse(Engine* e) {
	section("pulse");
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
	const Pack& pk = e->pack();
	const Pcm& st = pk.motorFirst.empty() ? pk.motorStart[0] : pk.motorFirst;
	while ((own < st.size()) && (st[own] == 0)) own++;
	printf("the start heard 10 ms after the line: %s\n", ok(first == (size_t)(rate / 100) + own));
	// short runs: 9 ms is not heard, 11, 15 and 22 ms (SPACE's shortest) are, and run down
	for (double ms : {9.0, 11.0, 15.0, 22.0}) {
		std::vector<float> r = run_line(e, rate, {{0, 1}, {ms, 0}}, 2);
		bool heard = rms_of(r, 0, 0.5, rate) > 0;
		printf("on %g ms: %s: %s, silent after: %s\n", ms, heard ? "heard" : "not heard", ok(heard == (ms > 10)),
			ok(zero(r, 1.0, 2.0, rate)));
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
		bool heard = rms_of(r, 0, 1, rate) > 0;
		printf("on %i ms of every 10: %s: %s\n", mostly ? 9 : 1, heard ? "heard" : "not heard", ok(heard == (mostly != 0)));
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
	section("door");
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
	long long shut = (long long)trimmed_end(pk.doorShut);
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
	section("guards");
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

// --- a pack of whole steps, of several motor recordings, two packs at once

// a key of the pack's pack.conf as written there ("" for none)
static std::string conf_value(const std::string& key) {
	std::vector<unsigned char> d;
	if (!read_file("pack.conf", d)) return "";
	std::string text(d.begin(), d.end()), val;
	size_t at = 0;
	while (at < text.size()) {
		size_t eol = text.find('\n', at);
		if (eol == std::string::npos) eol = text.size();
		std::string line = text.substr(at, eol - at);
		at = eol + 1;
		size_t eq = line.find('=');
		if (line.empty() || (line[0] == '#') || (eq == std::string::npos)) continue;
		auto trim = [](std::string x) {
			while (!x.empty() && isspace((unsigned char)x.back())) x.pop_back();
			while (!x.empty() && isspace((unsigned char)x[0])) x.erase(0, 1);
			return x;
		};
		if (trim(line.substr(0, eq)) == key) val = trim(line.substr(eq + 1));
	}
	return val;
}

// a mono FLAC, as dr_flac decodes it (the engine's own decoder, read here apart from it)
static bool decode_flac(const std::vector<unsigned char>& d, Pcm& out) {
	unsigned ch = 0, sr = 0;
	drflac_uint64 n = 0;
	drflac_int16* s = drflac_open_memory_and_read_pcm_frames_s16(d.data(), d.size(), &ch, &sr, &n, NULL);
	if (!s) return false;
	if (ch == 1) out.assign(s, s + n);
	drflac_free(s, NULL);
	return ch == 1;
}

static std::vector<std::string> split(const std::string& s) {
	std::vector<std::string> w;
	std::string x;
	for (char c : s) {
		if (isspace((unsigned char)c)) {
			if (!x.empty()) w.push_back(x);
			x.clear();
		} else {
			x += c;
		}
	}
	if (!x.empty()) w.push_back(x);
	return w;
}

// a set's steps straight from its recording and cue, as pack.conf names them: each the
// recording from its step_start to its step_end
static std::vector<Pcm> recorded_steps(const char* key) {
	std::vector<Pcm> res;
	std::vector<std::string> w = split(conf_value(key));
	if (w.size() < 2) return res;
	std::vector<unsigned char> d, c;
	if (!read_file(w[0], d) || !read_file(w[1], c)) return res;
	// the cue's lines that start with a number
	std::vector<std::vector<long>> rows;
	std::string text(c.begin(), c.end());
	size_t at = 0;
	while (at < text.size()) {
		size_t eol = text.find('\n', at);
		if (eol == std::string::npos) eol = text.size();
		std::string line = text.substr(at, eol - at);
		at = eol + 1;
		while (!line.empty() && isspace((unsigned char)line[0])) line.erase(0, 1);
		if (line.empty() || !isdigit((unsigned char)line[0])) continue;
		std::vector<long> r;
		for (const std::string& x : split(line)) r.push_back(atol(x.c_str()));
		if (r.size() >= 4) rows.push_back(r);
	}
	if (rows.empty()) return res;
	long lo = 0, hi = (long)rows.size() - 1;
	if (w.size() > 2) sscanf(w[2].c_str(), "%ld-%ld", &lo, &hi);
	Pcm o;
	if (!decode_flac(d, o)) return res;
	long base = rows[0][0];
	if ((lo < 0) || (hi >= (long)rows.size())) return res;
	for (long i = lo; i <= hi; i++)
		res.push_back(Pcm(o.begin() + (rows[i][0] - base), o.begin() + (rows[i][1] - base)));
	return res;
}

static void test_whole(Engine* e) {
	const Pack& pk = e->pack();
	if (!pk.whole) return;
	section("whole");
	// a step on its own, at the recording's rate: its recording, sample for sample (zeros at
	// either end aside), against the recording and cue pack.conf names
	std::vector<Pcm> rec[2] = {recorded_steps("steps.in"), recorded_steps("steps.out")};
	bool counts = ((int)rec[0].size() == pk.tracks) && ((int)rec[1].size() == pk.tracks);
	printf("the steps read from the recordings: %zu in, %zu out, as the pack's tracks: %s\n", rec[0].size(),
		rec[1].size(), ok(counts));
	if (!counts) return;
	int same = 0, all = 0;
	for (int dir : {1, -1}) {
		int set = (dir > 0) ? DIR_IN : DIR_OUT;
		for (int t = (dir > 0) ? 0 : 1; t <= ((dir > 0) ? pk.tracks - 1 : pk.tracks); t++) {
			HeadLayer h;
			h.pk = &pk;
			Pcm got = render_steps(h, {{10, dir}}, 600, t);
			if (trimmed(got) == trimmed(rec[set][h.sidx(t, dir)])) same++;
			all++;
		}
	}
	printf("a single step from every track, in and out: %i of %i its recorded step: %s\n", same, all, ok(same == all));
	// two steps and more at the seek's rate: the first step's head and window as recorded, then
	// the seek's pieces from the window's right edge on, the last step's tail
	struct {int from, to;} runs[] = {{10, 12}, {50, 48}, {0, 2}, {83, 81}, {30, 40}};
	for (auto& r : runs) {
		int dir = (r.to > r.from) ? 1 : -1, set = (dir > 0) ? DIR_IN : DIR_OUT;
		HeadLayer h;
		h.pk = &pk;
		std::vector<std::pair<int, int>> mids;
		h.mids = &mids;
		std::vector<std::pair<double, int>> ev;
		seek_steps(ev, 10, r.from, r.to, 6.0);
		Pcm got = render_steps(h, ev, 1500, r.from);
		int k0 = h.sidx(r.from, dir);
		Pcm want = pk.head[set][k0];
		want.insert(want.end(), pk.win[set][k0].begin(), pk.win[set][k0].end());
		int t = r.from + dir, kl = k0;
		while (t != r.to) {
			int k = h.sidx(t, dir), m = h.pidx(t, dir, pk);
			want.insert(want.end(), pk.mid[set][m].begin(), pk.mid[set][m].end());
			kl = k;
			t += dir;
		}
		want.insert(want.end(), pk.tail[set][kl].begin(), pk.tail[set][kl].end());
		printf("%i to %i at 6 ms: the first step's window, the seek's pieces after it: %s\n", r.from, r.to,
			ok(trimmed(got) == trimmed(want)));
	}
	// steps 300 ms apart: each on its own, each its recording
	{
		HeadLayer h;
		h.pk = &pk;
		Pcm got = render_steps(h, {{10, 1}, {310, 1}, {610, -1}}, 1200, 20);
		int rate = pk.rate;
		bool each = true;
		const int at[3] = {20, 21, 22};
		const int dirs[3] = {1, 1, -1};
		for (int i = 0; i < 3; i++) {
			long long a = (long long)((10 + i * 300) * rate / 1000), b = a + (long long)(0.3 * rate);
			Pcm part(got.begin() + a, got.begin() + std::min<long long>(b, got.size()));
			int set = (dirs[i] > 0) ? DIR_IN : DIR_OUT;
			if (trimmed(part) != trimmed(rec[set][h.sidx(at[i], dirs[i])])) each = false;
		}
		printf("three steps 300 ms apart: each its recorded step: %s\n", ok(each));
	}
}

// seeks at other rates (seek.<ms>.in and .out): each step takes the one recorded at its rate
static void test_rates(Engine* e) {
	const Pack& pk = e->pack();
	if (pk.more.empty()) return;
	section("rates");
	auto name = [](const Seek* s) {
		return s ? "the " + std::to_string(lround(s->ms)) + " ms seek" : std::string("each on its own");
	};
	for (const Seek& s : pk.more) {
		unsigned long long h = 0xcbf29ce484222325ULL;
		size_t lo = (size_t)-1, hi = 0;
		int into = 0;
		for (int set = 0; set < 2; set++) {
			for (const Pcm& p : s.mid[set]) {
				h = fnv(h, p);
				lo = std::min(lo, p.size());
				hi = std::max(hi, p.size());
			}
			for (int v : s.into[set]) {
				h = fnv(h, {(Pcm::value_type)v});
				into += (v > 0);
			}
		}
		printf("%s: %i tracks, for steps %i to %i samples apart, pieces of %zu to %zu, hash %016llx; %i first steps go on in it\n",
			name(&s).c_str(), s.seekTracks, s.ivFrom, s.chainIv, lo, hi, h, into);
	}
	const Seek& sk = pk.more[0];
	double ms = sk.ms;
	// a seek one way: the first step's own head, then its window or, where the cue table says so,
	// this seek's recording; its pieces; the last one's tail
	struct {int from, to;} runs[] = {{0, 79}, {79, 0}, {0, 39}, {39, 0}, {0, 83}, {83, 0}, {0, 2}, {2, 0}, {10, 13}, {50, 49},
			{72, 80}, {72, 74}, {68, 60}};
	for (auto& r : runs) {
		int dir = (r.to > r.from) ? 1 : -1, set = (dir > 0) ? DIR_IN : DIR_OUT;
		HeadLayer h;
		h.pk = &pk;
		std::vector<const Seek*> seeks;
		std::vector<std::pair<int, int>> joins;
		h.midSeeks = &seeks;
		h.joins = &joins;
		std::vector<std::pair<double, int>> ev;
		seek_steps(ev, 10, r.from, r.to, ms);
		Pcm got = render_steps(h, ev, 1800, r.from);
		int kl = h.sidx(r.from, dir);
		Pcm want = pk.head[set][kl];
		int m0 = h.pidx(r.from, dir, sk), from = (abs(r.to - r.from) > 1) ? sk.into[set][m0] : 0;
		const Pcm& first = from ? sk.mid[set][m0] : pk.win[set][kl];
		size_t cut = want.size();
		want.insert(want.end(), first.begin(), first.end());
		for (int t = r.from + dir; t != r.to; t += dir) {
			kl = h.sidx(t, dir);
			const Pcm& m = sk.mid[set][h.pidx(t, dir, sk)];
			want.insert(want.end(), m.begin(), m.end());
		}
		want.erase(want.begin() + cut, want.begin() + cut + from);
		want.insert(want.end(), pk.tail[set][kl].begin(), pk.tail[set][kl].end());
		bool one = true, rising = true;
		if (abs(r.to - r.from) > 1)
			for (const Seek* s : seeks) one = one && (s == &sk);
		for (auto& j : joins) rising = rising && (j.first < 0) && (j.second >= 0);
		printf("%i to %i at %g ms: its pieces in order after the first step: %s; no other seek's: %s; on a rising crossing: %s; let go %i, own head %i\n",
			r.from, r.to, ms, ok(trimmed(got) == trimmed(want)), ok(one), ok(rising), h.stats.dropped, h.stats.separate);
	}
	// what each rate plays, a seek across the disk
	for (double r : {0.02, 3.0, 6.0, 6.1, 8.0, 10.0, 11.1, 11.7, 12.0, 12.1, 12.4, 16.0, 20.0, 24.0, 30.0}) {
		HeadLayer h;
		h.pk = &pk;
		std::vector<const Seek*> seeks;
		h.midSeeks = &seeks;
		std::vector<std::pair<double, int>> ev;
		seek_steps(ev, 10, 0, 79, r);
		render_steps(h, ev, 79 * r + 1500, 0);
		const Seek* want = pk.seek_of((long long)(r * pk.rate / 1000));
		int off = 0;
		for (const Seek* s : seeks) off += (s != (want ? want : &pk));
		printf("%g ms a step: %s; %zu steps heard, %i of another seek, %i let go: %s\n", r, name(want).c_str(), seeks.size(), off,
			h.stats.dropped, ok(!off && ((r < 3) || !h.stats.dropped) && (!want || !h.stats.separate)));
	}
	// where the first steps go on: the steps round there (from 4 ms before it to 3 after) against the
	// recording, all of them together; best alike where the table says, within half a millisecond
	for (int set = 0; set < 2; set++) {
		Pcm rec;
		for (const Pcm& m : sk.mid[set]) rec.insert(rec.end(), m.begin(), m.end());
		const int A = pk.rate * 4 / 1000, B = pk.rate * 3 / 1000, R = pk.rate * 4 / 1000;
		std::vector<double> like(2 * R + 1);
		int n = 0;
		long long at = 0;
		for (int k = 0; k < pk.tracks; at += sk.mid[set][k++].size()) {
			const Pcm &h = pk.head[set][k], &w = pk.win[set][k];
			long long c = at + sk.into[set][k];
			if (!sk.into[set][k] || ((int)h.size() < A) || ((int)w.size() < B) || (c < A + R) || (c + B + R > (long long)rec.size())) continue;
			Pcm s(h.end() - A, h.end());
			s.insert(s.end(), w.begin(), w.begin() + B);
			double ss = 0;
			for (auto v : s) ss += (double)v * v;
			for (int o = -R; o <= R; o++) {
				double rr = 0, sr = 0;
				for (int i = 0; i < A + B; i++) {
					double v = rec[c - A + o + i];
					rr += v * v;
					sr += v * s[i];
				}
				like[o + R] += sr / sqrt(ss * rr + 1);
			}
			n++;
		}
		if (!n) continue;
		int off = (int)(std::max_element(like.begin(), like.end()) - like.begin()) - R;
		printf("%i first steps %s: the recording goes on in time with them: %s\n", n, (set == DIR_IN) ? "in" : "out",
			ok(abs(off) <= pk.rate / 2000));
	}
	// back at once after a first step whose head ran past its piece: the piece back whole
	for (int set = 0; set < 2; set++) {
		int dir = (set == DIR_IN) ? 1 : -1;
		for (int k = 0; k < pk.tracks; k++) {
			if (sk.into[set][k] <= (int)sk.mid[set][k].size()) continue;
			int t = (dir > 0) ? k : pk.tracks - k;
			HeadLayer h;
			h.pk = &pk;
			Pcm got = render_steps(h, {{10, dir}, {10 + ms, -dir}}, 600, t);
			Pcm want = pk.head[set][k];
			const Pcm &m = sk.mid[!set][h.pidx(t + dir, -dir, sk)], &e1 = pk.tail[!set][h.sidx(t + dir, -dir)];
			want.insert(want.end(), m.begin(), m.end());
			want.insert(want.end(), e1.begin(), e1.end());
			printf("%i to %i and back at %g ms, the head past its piece: the piece back whole: %s\n", t, t + dir, ms,
				ok(trimmed(got) == trimmed(want)));
		}
	}
	// past its last track: its two edge pieces, turn about
	{
		PastRun r = past_run(pk, 70, {100, 70}, ms);
		bool rising = true;
		for (auto& j : r.joins) rising = rising && (j.first < 0) && (j.second >= 0);
		printf("70 to 100 to 70 at %g ms: %zu pieces, none twice in a row: %s; on a rising crossing: %s\n", ms, r.mids.size(),
			ok(!twice_in_a_row(r)), ok(rising));
	}
	// rates, turns and pauses at random: every step heard or let go, every join on a rising crossing
	unsigned rs = 11;
	auto rnd = [&rs](int m) {rs = rs * 1103515245u + 12345u; return (int)((rs >> 8) % (unsigned)m);};
	const double rates[] = {6.0, 12.0, 11.7, 3.0, 20.0, 8.0, 0.02};
	int steps = 0, heard = 0, bad = 0, other = 0;
	for (int run = 0; run < 200; run++) {
		HeadLayer h;
		h.pk = &pk;
		std::vector<std::pair<int, int>> joins;
		std::vector<const Seek*> seeks;
		h.joins = &joins;
		h.midSeeks = &seeks;
		std::vector<std::pair<double, int>> ev;
		int from = rnd(84), at = from;
		double t = 10;
		for (int i = 0; i < 8; i++) {
			t = seek_on(ev, t, at, rnd(84), rates[rnd(7)]);
			if (!rnd(3)) t += rnd(60);
		}
		render_steps(h, ev, t + 1000, from);
		steps += (int)ev.size();
		heard += h.stats.played + h.stats.dropped;
		for (auto& j : joins) bad += !((j.first < 0) && (j.second >= 0));
		for (const Seek* s : seeks) other += (s != &pk);
	}
	printf("200 runs of seeks at mixed rates: %i steps, %i by another seek, played or let go: %s; on a rising crossing: %s\n",
		steps, other, ok(steps == heard), ok(!bad));
	// its keys read with care
	std::string in = conf_value("seek.12.in"), out = conf_value("seek.12.out"), first = conf_value("seek.in");
	bool refused = !in.empty();
	std::string err;
	for (const std::string& bad1 : std::vector<std::string>{"seek.0.in = " + in, "seek.101.in = " + in, "seek.20.in = " + in,
			"seek.12.out =", "seek.12.in = nothere.flac nothere.txt", "seek.12.out = " + first,
			"seek.1.in = " + in + "\nseek.1.out = " + out + "\nseek.2.in = " + in + "\nseek.2.out = " + out
				+ "\nseek.3.in = " + in + "\nseek.3.out = " + out}) {
		FileReader rd = [&](const std::string& file, std::vector<unsigned char>& data) {
			if (!read_file(file, data)) return false;
			if (file == "pack.conf") {
				std::string line = "\n" + bad1 + "\n";
				data.insert(data.end(), line.begin(), line.end());
			}
			return true;
		};
		Engine* x = Engine::load(rd, err);
		if (x) refused = false;
		delete x;
	}
	// a first step outside its piece and the next, or at its very start: refused; not read with
	// steps not whole
	std::string table = in.substr(in.find(' ') + 1);
	int told = 0, read = 0;
	for (const char* first : {"1", "99999"}) {
		for (bool whole : {true, false}) {
			FileReader rd = [&](const std::string& file, std::vector<unsigned char>& data) {
				if (!read_file(file, data)) return false;
				std::string s = (file == "pack.conf") ? std::string("\nsteps.whole = ") + (whole ? "yes\n" : "no\n") : "";
				if (file == table) {
					data.clear();
					s = "0 1 1 0 - - - - - " + std::string(first) + "\n";
					for (int i = 1; i <= sk.seekTracks; i++) s += std::to_string(i) + " 0 " + std::to_string(1 + i * 500) + "\n";
				}
				data.insert(data.end(), s.begin(), s.end());
				return true;
			};
			err.clear();
			Engine* x = Engine::load(rd, err);
			if (whole) told += !x && (err.find("a first step outside") != std::string::npos);
			else read += (x != nullptr);
			delete x;
		}
	}
	printf("a first step outside its piece and the next: refused: %s; no matter with steps not whole: %s\n", ok(told == 2), ok(read == 2));
	// seeks at near rates, the first at 12 ms and another at 13: the nearest that takes the steps
	FileReader near = [&](const std::string& file, std::vector<unsigned char>& data) {
		if (!read_file(file, data)) return false;
		if (file == "pack.conf") {
			std::string line = "\nseek.ms = 12\nseek.13.in = " + in + "\nseek.13.out = " + out + "\n";
			data.insert(data.end(), line.begin(), line.end());
		}
		return true;
	};
	Engine* x = Engine::load(near, err);
	bool nearest = x != nullptr;
	const double by[][2] = {{0.02, 12}, {6, 12}, {12, 12}, {12.1, 12}, {12.6, 13}, {13, 13}, {13.1, 13}, {14, 0}};
	for (auto& b : by) {
		const Seek* s = x ? x->pack().seek_of((long long)(b[0] * x->pack().rate / 1000)) : nullptr;
		if ((s ? s->ms : 0) != b[1]) nearest = false;
	}
	delete x;
	printf("seeks at 12 and 13 ms: steps take the nearer: %s\n", ok(nearest));
	printf("a rate out of range, one way only, no file, ways of two lengths, too many rates: refused: %s\n", ok(refused));
}

// the motor's picks over a run of switch-ons, the drive's disk put in before some
static void test_picks(Engine* e) {
	const Pack& pk = e->pack();
	if ((pk.motorStart.size() < 2) && pk.motorFirst.empty() && (pk.motorLoop.size() < 2) && (pk.motorEnd.size() < 2))
		return;
	section("picks");
	int rate = pk.rate;
	e->silence();
	e->set_rate(rate);
	e->set_case(false);
	e->seed(1);
	e->motor(0);
	MotorLayer& m = e->motor_of(0);
	std::vector<int> nStart(pk.motorStart.size()), nLoop(pk.motorLoop.size()), nEnd(pk.motorEnd.size());
	int firsts = 0, firstAfterDisk = 0, disks = 0, rests = 0, runs = 0;
	bool firstOnlyAfter = true, loopKept = true;
	const Pcm* lastLoop = nullptr;
	auto index = [](const std::vector<Pcm>& v, const Pcm* p) {
		for (size_t i = 0; i < v.size(); i++)
			if (&v[i] == p) return (int)i;
		return -1;
	};
	for (int run = 0; run < 30; run++) {
		bool disk = (run % 5) == 0;
		if (disk) {
			e->disk(0, true);
			disks++;
		}
		e->motor(1);
		for (int i = 0; i < rate * 3 / 2; i++) e->next();	// a start and a second of its loop
		bool isFirst = (m.pStart == &pk.motorFirst);
		firsts += isFirst;
		if (isFirst && disk) firstAfterDisk++;
		if (isFirst != (disk && !pk.motorFirst.empty())) firstOnlyAfter = false;
		int s = index(pk.motorStart, m.pStart), l = index(pk.motorLoop, m.pLoop);
		if (s >= 0) nStart[s]++;
		// the loop is the disk's: picked after it is put in, the same until the next one
		if (disk && (l >= 0)) nLoop[l]++;
		if (!disk && (m.pLoop != lastLoop)) loopKept = false;
		lastLoop = m.pLoop;
		e->motor(0);
		for (int i = 0; i < rate; i++) e->next();		// its end and a rest
		int x = index(pk.motorEnd, m.pEnd);
		if (x >= 0) nEnd[x]++;
		if (m.state == MotorLayer::OFF) rests++;
		runs++;
	}
	auto list = [](const std::vector<int>& v) {
		std::string s;
		for (int n : v) s += (s.empty() ? "" : " ") + std::to_string(n);
		return s;
	};
	auto every = [](const std::vector<int>& v) {
		for (int n : v)
			if (!n) return false;
		return true;
	};
	printf("%i switch-ons, a disk put in before %i: the first start %i times, after each disk: %s\n", runs, disks,
		firsts, ok(firstOnlyAfter && (firstAfterDisk == (pk.motorFirst.empty() ? 0 : disks))));
	printf("the other starts %s, every one picked: %s; the ends %s: %s\n", list(nStart).c_str(),
		ok(every(nStart)), list(nEnd).c_str(), ok(every(nEnd)));
	printf("the loops at each disk %s, every one picked: %s; kept until the next disk: %s\n", list(nLoop).c_str(),
		ok(every(nLoop)), ok(loopKept));
	printf("every run down to rest: %s\n", ok(rests == runs));
	// a disk there unheard (a snapshot): the next start the first, the loop picked for it
	{
		const Pcm* loopWas = m.pLoop;
		bool anyNew = false, firstEach = true;
		for (int k = 0; k < 8; k++) {
			e->fresh(0);
			e->motor(1);
			for (int i = 0; i < rate / 2; i++) e->next();
			if ((m.pStart != &pk.motorFirst) && !pk.motorFirst.empty()) firstEach = false;
			if (m.pLoop != loopWas) anyNew = true;
			loopWas = m.pLoop;
			e->motor(0);
			for (int i = 0; i < rate; i++) e->next();
		}
		printf("a disk there unheard, 8 times: the first start each time: %s; the loop picked anew: %s\n",
			ok(firstEach), ok(anyNew));
	}
	// the same seed, the same picks: a run over again
	unsigned long long h[2];
	for (int k = 0; k < 2; k++) {
		e->silence();
		e->seed(5);
		e->motor(0);
		h[k] = 0xcbf29ce484222325ULL;
		for (int run = 0; run < 6; run++) {
			e->motor(1);
			Pcm out;
			for (int i = 0; i < rate / 2; i++) out.push_back((int16_t)std::max(-32768.0f, std::min(32767.0f, e->next())));
			e->motor(0);
			for (int i = 0; i < rate / 2; i++) out.push_back((int16_t)std::max(-32768.0f, std::min(32767.0f, e->next())));
			h[k] = fnv(h[k], out);
		}
	}
	printf("the same seed, the same sound: %s\n", ok(h[0] == h[1]));
	e->seed(1);
	e->motor(0);
}

// a drive heard as the first pack, another as this one: each as it is alone, the two summed
static Pcm render_drive(Engine* e, int drv, bool motorOn) {
	int rate = e->pack().rate;
	e->silence();
	e->set_rate(rate);
	e->seed(3);
	for (int g = 0; g < DSND_DRIVES; g++) e->motor_of(g).first = true;
	e->motors(motorOn ? (1u << drv) : 0);
	e->place(drv, 30);
	Pcm out;
	for (long long i = 0; i < 3LL * rate; i++) {
		if (i == rate / 2) e->step(drv, 1, 1);
		if (i == rate) e->step(drv, 1, 10);
		if (i == rate * 2) e->motors(0);
		out.push_back((int16_t)lrintf(std::max(-32768.0f, std::min(32767.0f, e->next() * 4))));
	}
	return out;
}

static void test_mixed(const std::string& dir1, const std::string& dir2) {
	section("mixed");
	std::string err;
	std::string keep = packDir;
	packDir = dir1;
	Engine* two = Engine::load(read_file, err);
	Engine* a = Engine::load(read_file, err);
	packDir = dir2;
	bool added = two && two->add(read_file, err);
	Engine* b = Engine::load(read_file, err);
	packDir = keep;
	printf("two packs in one engine: %s\n", ok(added && a && b));
	if (added && a && b) {
		for (int inCase = 0; inCase < 2; inCase++) {
			two->set_drive(0, 0, inCase != 0);
			two->set_drive(1, 1, inCase != 0);
			a->set_drive(0, 0, inCase != 0);
			b->set_drive(1, 0, inCase != 0);
			Pcm a0 = render_drive(a, 0, true), t0 = render_drive(two, 0, true);
			Pcm b1 = render_drive(b, 1, true), t1 = render_drive(two, 1, true);
			bool heads = (two->head(0).pk == &two->pack(0)) && (two->head(1).pk == &two->pack(1));
			printf("%s: A as the first pack alone: %s; B as the second alone: %s; each its own pack's head: %s\n",
				inCase ? "in a case" : "open", ok(a0 == t0), ok(b1 == t1), ok(heads));
		}
		// both motors at once, a group each: the line turns both, each heard from its own
		two->set_drive(0, 0, true);
		two->set_drive(1, 1, true);
		two->silence();
		two->motors(3);
		for (int i = 0; i < two->pack().rate; i++) two->next();
		MotorLayer& m0 = two->motor_of(0);
		MotorLayer& m1 = two->motor_of(1);
		printf("both on the motor line: two motors, each of its pack: %s\n",
			ok((&m0 != &m1) && m0.on && m1.on && (m0.pk == &two->pack(0)) && (m1.pk == &two->pack(1))));
		// a drive moved to another pack while it plays: what it played stops, the head stays
		two->silence();
		two->place(1, 40);
		two->step(1, 1, 5);
		for (int i = 0; i < 200; i++) two->next();
		two->set_drive(1, 0, true);
		bool moved = (two->head(1).pk == &two->pack(0)) && two->head(1).idle() && (two->head(1).track == 40);
		printf("B moved to the first pack mid-seek: silent there, its track kept: %s\n", ok(moved));
		// a pack number not there: the first one (the drive on the second pack before)
		two->set_drive(2, 1, true);
		two->set_drive(2, 5, false);
		printf("a pack not there: the first: %s\n", ok(two->head(2).pk == &two->pack(0)));
	}
	delete two;
	delete a;
	delete b;
}

// this pack's own keys read with care: the lines taken, the motor's lists, steps.whole
static void test_guards2(Engine* e) {
	(void)e;
	section("guards");
	std::string err;
	std::string in = conf_value("steps.in");
	std::vector<std::string> w = split(in);
	std::string files = (w.size() >= 2) ? w[0] + " " + w[1] : std::string();
	bool refused = !files.empty();
	std::string loop = split(conf_value("motor.loop")).empty() ? std::string() : split(conf_value("motor.loop"))[0];
	std::string many = "motor.loop =";
	for (int i = 0; i <= DSND_PIECES; i++) many += " " + loop;
	for (std::string bad : std::vector<std::string>{"steps.in = " + files + " 0-900\n", "steps.in = " + files + " 5\n",
			"steps.in = " + files + " 9-3\n", "steps.in = " + files + " x-3\n", "motor.loop = nothere.flac\n",
			"motor.start =\n", "motor.start.first = nothere.flac\n", "steps.whole = maybe\n", "seek.knock = -1\n", many + "\n"}) {
		FileReader rd = [&](const std::string& name, std::vector<unsigned char>& data) {
			if (!read_file(name, data)) return false;
			if (name == "pack.conf") {
				data.push_back('\n');
				data.insert(data.end(), bad.begin(), bad.end());
			}
			return true;
		};
		Engine* x = Engine::load(rd, err);
		if (x) refused = false;
		delete x;
	}
	printf("lines out of the cue, a motor's list naming nothing, no file or too many, steps.whole not yes or no: refused: %s\n",
		ok(refused));
	// the whole cue taken, its click too: a step more than the seek has pieces
	FileReader all = [&](const std::string& name, std::vector<unsigned char>& data) {
		if (!read_file(name, data)) return false;
		if (name == "pack.conf") {
			std::string line = "\nsteps.in = " + files + "\n";
			data.insert(data.end(), line.begin(), line.end());
		}
		return true;
	};
	Engine* x = Engine::load(all, err);
	printf("the cue's every line, its click too: refused, the steps and the seek's pieces apart: %s\n",
		ok(!x && !files.empty()));
	delete x;
}

// --demo: a session for listening - a disk put in, the motor, steps and seeks as engine3's
// --demo presses them, the door, the motor on and off, the disk taken out
static int render_demo(Engine* e, int argc, char** argv) {
	std::string out;
	bool inCase = false;
	for (int i = 2; i < argc; i++) {
		std::string a = argv[i];
		if ((a == "--demo") && (i + 1 < argc)) out = argv[++i];
		else if (a == "--case") inCase = true;
	}
	if (out.empty()) {
		fprintf(stderr, "usage: drivesound-bench <pack folder> --demo <out.wav> [--case]\n");
		return 2;
	}
	const Pack& pk = e->pack();
	int rate = pk.rate;
	e->set_rate(rate);
	e->set_case(inCase);
	e->seed(1);
	e->place(0, 0);
	struct Ev {double t; int kind, val;};		// 0 seek to val, 1 motor, 2 disk, 3 door
	std::vector<Ev> ev;
	double t = 200;
	ev.push_back({t, 2, 1});
	t += 1600;
	ev.push_back({t, 1, 1});
	t += 900;
	int at = 0;
	auto seek = [&](int to) {
		to = std::max(0, std::min(83, to));
		if (to == at) return;
		ev.push_back({t, 0, to});
		t += abs(to - at) * 6.0 + 450;
		at = to;
	};
	// engine3's demo: step +1, -1, fwd +12, back -5, to 30, to 60, to 83, 0 and back, back -20,
	// fwd +25, to 0
	seek(at + 1);
	seek(at - 1);
	seek(at + 12);
	seek(at - 5);
	seek(30);
	seek(60);
	seek(83);
	int back = at;
	seek(0);
	seek(back);
	seek(at - 20);
	seek(at + 25);
	seek(0);
	ev.push_back({t, 1, 0});
	t += 1200;
	for (int k = 0; k < 2; k++) {		// the motor on and off again: the other starts
		ev.push_back({t, 1, 1});
		t += 1500;
		ev.push_back({t, 1, 0});
		t += 1200;
	}
	ev.push_back({t, 3, 1});
	t += 900;
	ev.push_back({t, 3, 0});
	t += 1200;
	ev.push_back({t, 2, 0});
	t += 1800;
	std::vector<int16_t> pcm;
	size_t ei = 0;
	int head = 0;
	std::deque<std::pair<long long, int>> steps;	// due sample, direction
	for (long long i = 0; i < (long long)(t * rate / 1000); i++) {
		while ((ei < ev.size()) && ((long long)(ev[ei].t * rate / 1000) <= i)) {
			const Ev& x = ev[ei++];
			if (x.kind == 0) {
				int d = (x.val > head) ? 1 : -1;
				for (int k = 0; k < abs(x.val - head); k++)
					steps.push_back({i + (long long)(k * 6.0 * rate / 1000), d});
				head = x.val;
			} else if (x.kind == 1) {
				e->motor(x.val);
			} else if (x.kind == 2) {
				e->disk(0, x.val != 0);
			} else {
				e->door(0, x.val != 0);
			}
		}
		while (!steps.empty() && (steps.front().first <= i)) {
			e->step(0, steps.front().second, 1);
			steps.pop_front();
		}
		pcm.push_back((int16_t)std::max(-32768.0f, std::min(32767.0f, e->next())));
	}
	return write_wav(out, pcm, rate);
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

// a mono 16-bit WAV
static int write_wav(const std::string& out, const std::vector<int16_t>& pcm, int rate) {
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
	put32(f, rate);
	put32(f, rate * 2);
	put16(f, 2);
	put16(f, 16);
	fwrite("data", 1, 4, f);
	put32(f, bytes);
	fwrite(pcm.data(), 2, pcm.size(), f);
	fclose(f);
	fprintf(stderr, "%s: %.2f s\n", out.c_str(), pcm.size() / (double)rate);
	return 0;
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
	return write_wav(out, pcm, pk.rate);
}

int main(int argc, char** argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: drivesound-bench <pack folder> [<pack folder> ...] | <pack folder> --wav ... | --demo ...\n");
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
	if ((argc > 2) && !strncmp(argv[2], "--", 2)) {
		bool demo = false;
		for (int i = 2; i < argc; i++)
			if (!strcmp(argv[i], "--demo")) demo = true;
		int rc = demo ? render_demo(e, argc, argv) : render_wav(e, argc, argv);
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
	// the other packs: the same, their own sections named after their folders
	int rc = 0;
	for (int i = 2; i < argc; i++) {
		packDir = argv[i];
		std::string base = packDir;
		while (!base.empty() && ((base.back() == '/') || (base.back() == '\\'))) base.pop_back();
		size_t cut = base.find_last_of("/\\");
		secPrefix = ((cut == std::string::npos) ? base : base.substr(cut + 1)) + " ";
		Engine* x = Engine::load(read_file, err);
		if (!x) {
			section("pack");
			printf("not loaded: %s\n", err.c_str());
			rc = 1;
			continue;
		}
		test_pack(x);
		test_seek(x);
		test_joins(x);
		test_past(x);
		test_motor(x);
		test_resume(x);
		test_output(x);
		test_place(x);
		test_two(x);
		test_pulse(x);
		test_door(x);
		test_whole(x);
		test_rates(x);
		test_picks(x);
		test_guards2(x);
		test_mixed(argv[1], argv[i]);
		delete x;
	}
	return rc;
}
