// The drive sound's engine (src/xcore/drivesound.cpp) on its own, from the pack the app
// ships (res/drives/fdd525):
//   pack      it loads; what it holds, and a hash of every sample decoded
//   seek      a seek at the recording's 6 ms, by time, sample for sample as Volutar's own
//             engine3 plays it: the step's head, the seek's pieces, the last step's tail
//   joins     at 3/6/12/20/30 ms a step and a turbo burst: every piece joins the one
//             before on a rising zero crossing; the steps all played, or let go past the lag
//   motor     on, off, on again in its run-down: the joins at zero crossings, it stops
//   output    48000 and 44100, open and in a case: the rate, no sample past int16
//   two       two drives on the motor line: one recording, +3 dB
//   door      a door shut while it opens cuts the opening; a disk swapped, at rest or while
//             a sound plays, is heard going out and then in
// The time it takes goes to stderr, out of the comparison.
//
//   drivesound-bench <pack folder>

#include <chrono>
#include <cmath>
#include <cstdio>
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
static Pcm render_steps(HeadLayer& h, const std::vector<std::pair<double, int>>& steps, double lenMs, int from) {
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
		float v = h.next(t);
		out.push_back((int16_t)std::max(-32768.0f, std::min(32767.0f, v)));
	}
	return out;
}

static void seek_steps(std::vector<std::pair<double, int>>& ev, double at, int from, int to, double rate) {
	int d = (to > from) ? 1 : -1;
	for (int i = 0; i < abs(to - from); i++) ev.push_back({at + i * rate, d});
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

static void test_motor(Engine* e) {
	printf("== motor\n");
	const Pack& pk = e->pack();
	MotorLayer m;
	m.pk = &pk;
	int rate = pk.rate;
	struct {double ms; bool on;} ev[] = {{100, true}, {1600, false}, {1900, true}, {2700, false}};
	Pcm out;
	size_t ei = 0;
	for (long long t = 0; t < 6 * rate; t++) {
		while ((ei < 4) && ((long long)(ev[ei].ms * rate / 1000) <= t)) {
			m.on = ev[ei].on;
			ei++;
		}
		out.push_back((int16_t)m.next());
	}
	// the run-down reaches the end and stops: the last second silent
	bool stops = true;
	for (long long t = 5 * rate; t < 6 * rate; t++)
		if (out[t]) stops = false;
	// the largest step from a sample to the next, against the recordings' own largest
	int most = 0, own = 0;
	for (size_t i = 1; i < out.size(); i++) most = std::max(most, abs(out[i] - out[i - 1]));
	for (const Pcm* p : {&pk.motorStart, &pk.motorLoop, &pk.motorEnd})
		for (size_t i = 1; i < p->size(); i++) own = std::max(own, abs((*p)[i] - (*p)[i - 1]));
	int loopJoin = abs(pk.motorLoop.front() - pk.motorLoop.back());
	printf("on, off, on in its run-down, off: no jump past the recordings' own or the loop's: %s\n",
		ok(most <= std::max(own, loopJoin) + 2));
	printf("it runs down and stops: %s\n", ok(stops));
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

int main(int argc, char** argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: drivesound-bench <pack folder>\n");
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
	test_pack(e);
	test_seek(e);
	test_joins(e);
	test_motor(e);
	test_output(e);
	test_place(e);
	test_two(e);
	test_door(e);
	test_guards(e);
	time_it(e);
	delete e;
	return 0;
}
