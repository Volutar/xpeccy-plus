// npchan-bench: netplay's stream (src/xcore/netplay_chan.cpp) between two sides in virtual
// time, over a path with a line rate, a queue that spills (drop-tail), a delay and loss. A
// card's worth of messages goes one way while both sides send a game's datagrams every 20 ms;
// a case passes when the messages come whole and in order, the stream takes most of the line,
// and the datagrams on the same path wait little longer than the path's own delay. Then
// the peer that falls silent: a busy one is waited for while its link answers, a lost one not.
// Then hostile packets: nothing past the window is kept, nothing breaks.
//
//   npchan-bench [-v] [-t CASE]	-v: the numbers of each case on stderr; -t: a case's window as it goes

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <queue>
#include <string>
#include <vector>

#include "../../../src/xcore/netplay_chan.h"

static bool verbose = false;
static const char* trace = nullptr;	// -t NAME: the case's window every 100 ms

static unsigned long long rng = 1;
static unsigned rnd() {
	rng = rng * 6364136223846793005ULL + 1442695040888963407ULL;
	return (unsigned)(rng >> 33);
}

#define WIRE_EXTRA 52		// the seal, UDP and IP around a packet
#define TICK_US 4000		// the link loop's wake

// one way of the path
struct path {
	double rate = 0;	// bytes a second, 0: no limit
	int64_t queue = 0;	// the longest wait in the line's queue (us), past it a packet is dropped
	int64_t delay = 0;	// one way (us)
	int lossPm = 0;		// lost at random, per mille
	int64_t jitter = 0;	// up to this much more (us), at random: packets overtake each other
	int64_t busy = 0;	// the line busy until
};

struct pkt {
	int64_t at;
	uint64_t n;
	int to;
	std::vector<uint8_t> b;
	bool operator<(const pkt& o) const {return (at != o.at) ? (at > o.at) : (n > o.n);}
};

struct sim {
	std::priority_queue<pkt> wire;
	uint64_t n = 0;
	int64_t now = 0;
	path way[2];		// 0: A to B, 1: B to A
	void put(int from, const uint8_t* p, size_t size) {
		path& w = way[from];
		if (w.lossPm && ((int)(rnd() % 1000) < w.lossPm)) return;
		int64_t at = now;
		if (w.rate > 0) {
			const int64_t start = std::max(now, w.busy);
			if (start - now > w.queue) return;
			w.busy = start + (int64_t)((size + WIRE_EXTRA) * 1e6 / w.rate);
			at = w.busy;
		}
		if (w.jitter) at += rnd() % (unsigned)w.jitter;
		wire.push({at + w.delay, n++, 1 - from, std::vector<uint8_t>(p, p + size)});
	}
};

struct result {
	bool whole = true;
	double mbs = 0;		// the stream's MB/s, its first fragment to its last message
	double rate = 0;	// the line's
	int64_t dgMean = 0, dgP95 = 0, dgMax = 0;	// A's datagrams: the wait over the path's delay (us)
	double dgLost = 0;	// ...and lost, of those sent while the stream went
	uint64_t resent = 0;
	int window = 0;
};

static uint8_t pattern(int msg, size_t at) {
	return (uint8_t)(msg * 31 + at * 7 + (at >> 9));
}

// msgs messages of size bytes from A to B
static result run(path ab, path ba, int msgs, size_t size, bool trace) {
	sim s;
	s.way[0] = ab;
	s.way[1] = ba;
	npChan a, b;
	a.out = [&s](const uint8_t* p, size_t n) {s.put(0, p, n);};
	b.out = [&s](const uint8_t* p, size_t n) {s.put(1, p, n);};
	result r;
	r.rate = ab.rate;
	int got = 0;
	int64_t lastMsg = 0;
	std::vector<int64_t> dg;
	std::vector<int64_t> dgSent;	// A's datagrams: when each went; dg: when and how late each came
	const int64_t start = 2000000;
	b.deliver = [&](int chan, const uint8_t* p, size_t n) {
		if (chan == 1) {
			if (n != size) r.whole = false;
			for (size_t i = 0; (i < n) && r.whole; i++)
				if (p[i] != pattern(got, i)) r.whole = false;
			got++;
			lastMsg = s.now;
		} else if ((chan == 2) && (n == 8)) {
			int64_t t;
			memcpy(&t, p, 8);
			dg.push_back(t);
			dg.push_back(s.now - t - ab.delay);
		}
	};
	a.deliver = [](int, const uint8_t*, size_t) {};
	// the link up and its ping heard before the card
	int64_t nextA = 0, nextB = TICK_US / 2, nextDg = 0;
	bool queued = false;
	const int64_t end = start + 600000000LL;
	while (s.now < end) {
		int64_t t = std::min({nextA, nextB, nextDg});
		if (!s.wire.empty()) t = std::min(t, s.wire.top().at);
		s.now = t;
		while (!s.wire.empty() && (s.wire.top().at <= s.now)) {
			pkt p = s.wire.top();
			s.wire.pop();
			npChan& c = p.to ? b : a;
			c.input(p.b.data(), p.b.size(), s.now);
		}
		if (!queued && (s.now >= start)) {
			queued = true;
			std::vector<uint8_t> m(size);
			for (int i = 0; i < msgs; i++) {
				for (size_t k = 0; k < size; k++) m[k] = pattern(i, k);
				a.send(1, m.data(), m.size());
			}
		}
		if (s.now == nextDg) {
			dgSent.push_back(s.now);
			uint8_t d[8];
			memcpy(d, &s.now, 8);
			a.datagram(2, d, 8);
			b.datagram(2, d, 8);
			nextDg += 20000;
		}
		if (s.now == nextA) {
			a.tick(s.now);
			nextA += TICK_US;
		}
		if (s.now == nextB) {
			b.tick(s.now);
			nextB += TICK_US;
		}
		if (trace && (s.now >= start) && (got < msgs) && !(s.now % 100000)) {
			int64_t base, now, to;
			a.measures(&base, &now, &to);
			fprintf(stderr, "  %6.2f s: window %4d, flight %4d, base %3lld, now %3lld, timeout %4lld ms, resent %llu, got %d\n",
				(s.now - start) / 1e6, a.window(), (int)a.inFlight(), (long long)base / 1000, (long long)now / 1000,
				(long long)to / 1000, (unsigned long long)a.resent, got);
		}
		if ((got == msgs) && (s.now > lastMsg + 1000000)) break;
	}
	if (got != msgs) r.whole = false;
	if (got) r.mbs = (double)msgs * size / 1e6 / ((lastMsg - start) / 1e6);
	// those sent while the stream went
	std::vector<int64_t> late;
	for (size_t i = 0; i + 1 < dg.size(); i += 2)
		if ((dg[i] >= start) && (dg[i] <= lastMsg)) late.push_back(dg[i + 1]);
	int sent = 0;
	for (int64_t t : dgSent) sent += (t >= start) && (t <= lastMsg);
	if (sent) r.dgLost = 1.0 - (double)late.size() / sent;
	if (!late.empty()) {
		std::sort(late.begin(), late.end());
		int64_t sum = 0;
		for (int64_t x : late) sum += x;
		r.dgMean = sum / (int64_t)late.size();
		r.dgP95 = late[late.size() * 95 / 100];
		r.dgMax = late.back();
	}
	r.resent = a.resent;
	r.window = a.window();
	return r;
}

struct caseDef {
	const char* name;
	double rate;		// MB/s
	int delayMs;		// one way
	int queueMs;
	int lossPm;
	int jitterMs;
	int msgs;
	double least;		// of the line the stream takes at least
	int dgP95Ms;		// A's datagrams wait at most this much more, 95 of 100
};

static void line_case(const caseDef& c) {
	path ab, ba;
	ab.rate = c.rate * 1e6;
	ab.queue = c.queueMs * 1000LL;
	ab.delay = ba.delay = c.delayMs * 1000LL;
	ab.lossPm = ba.lossPm = c.lossPm;
	ab.jitter = ba.jitter = c.jitterMs * 1000LL;
	ba.rate = ab.rate;
	ba.queue = ab.queue;
	result r = run(ab, ba, c.msgs, 540000, trace && !strcmp(trace, c.name));
	printf("== %s\n", c.name);
	printf("messages: %s\n", r.whole ? "whole, in order" : "BROKEN");
	const double share = r.mbs * 1e6 / ab.rate;
	printf("the line taken: %s\n", (share >= c.least) ? "enough" : "TOO LITTLE");
	printf("datagrams: %s\n", (r.dgP95 > c.dgP95Ms * 1000LL) ? "LATE" : (r.dgLost > c.lossPm / 1000.0 + 0.02) ? "LOST" : "on time");
	if (verbose)
		fprintf(stderr, "%-8s %5.2f MB/s of %5.2f (%3.0f%%), datagrams +%lld/%lld/%lld ms (mean/p95/max) %.1f%% lost, resent %llu, window %d\n",
			c.name, r.mbs, c.rate, share * 100, (long long)r.dgMean / 1000, (long long)r.dgP95 / 1000, (long long)r.dgMax / 1000,
			r.dgLost * 100, (unsigned long long)r.resent, r.window);
}

// ------------------------------------------------------------ a silent peer

// B's records stop at 5 s, and come again at back (0: never); all it sends stops at cut (0:
// never). When A, which waits for them, takes it for gone
static void silent_case(const char* name, int64_t back, int64_t cut, int lossPm) {
	const int64_t stop = 5000000;
	sim s;
	s.way[0].delay = s.way[1].delay = 25000;
	s.way[0].lossPm = s.way[1].lossPm = lossPm;
	npChan a, b;
	int64_t heard = 0;		// B's last record at A
	int64_t gone = 0;
	a.out = [&s](const uint8_t* p, size_t n) {s.put(0, p, n);};
	b.out = [&](const uint8_t* p, size_t n) {if (!cut || (s.now < cut)) s.put(1, p, n);};
	a.deliver = [&](int, const uint8_t*, size_t) {heard = s.now;};
	b.deliver = [](int, const uint8_t*, size_t) {};
	for (; !gone && (s.now < stop + 20000000); s.now += TICK_US) {
		while (!s.wire.empty() && (s.wire.top().at <= s.now)) {
			pkt p = s.wire.top();
			s.wire.pop();
			(p.to ? b : a).input(p.b.data(), p.b.size(), s.now);
		}
		if (!(s.now % 20000)) {
			const uint8_t d[1] = {0};
			a.datagram(2, d, 1);
			if ((s.now < stop) || (back && (s.now >= back))) b.datagram(2, d, 1);
		}
		a.tick(s.now);
		b.tick(s.now);
		if (np_peer_gone((s.now - heard) * 1000, (int)((s.now - a.lastHeard()) / 1000))) gone = s.now;
	}
	if (gone) printf("%s: gone after %.1f s\n", name, (gone - stop) / 1e6);
	else printf("%s: kept\n", name);
}

static void silent() {
	printf("== silent\n");
	silent_case("cut off", 0, 5000000, 0);
	silent_case("busy for 8 s", 13000000, 0, 0);
	silent_case("busy for good", 0, 0, 0);
	silent_case("busy, one packet in ten lost", 0, 0, 100);
	silent_case("busy, cut off at 4 s", 0, 9000000, 0);
}

// ------------------------------------------------------------ hostile packets

static void put32(uint8_t* p, uint32_t v) {
	for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static void hostile() {
	printf("== hostile\n");
	npChan c;
	size_t sent = 0;
	c.out = [&sent](const uint8_t*, size_t n) {sent += n;};
	c.deliver = [](int, const uint8_t*, size_t) {};
	int64_t t = 1000;
	// a gap at 1, then everything the window holds and far past it
	uint8_t d[6 + 16];
	for (uint32_t seq = 2; seq < 2 + NP_RWIN + 5000; seq++) {
		d[0] = NP_PT_DATA;
		put32(d + 1, seq);
		d[5] = 0;
		memset(d + 6, 0x55, 16);
		c.input(d, sizeof(d), t);
	}
	printf("past a gap, kept: %s\n", (c.held() <= NP_RWIN) ? "the window at most" : "TOO MANY");
	// acks of what was never sent: the most bits, a next far ahead, too long
	std::vector<uint8_t> ack(5 + 4000, 0xff);
	ack[0] = NP_PT_ACK;
	put32(ack.data() + 1, 0x7fffffff);
	bool ok = true;
	for (size_t n : {(size_t)1, (size_t)3, (size_t)5, (size_t)13, (size_t)261, ack.size()})
		ok &= c.input(ack.data(), n, t);
	// a stream sending meanwhile, its window acked by junk
	std::vector<uint8_t> m(300000, 1);
	c.send(1, m.data(), m.size());
	for (int i = 0; i < 20000; i++) {
		uint8_t junk[64];
		const size_t n = 1 + rnd() % sizeof(junk);
		for (size_t k = 0; k < n; k++) junk[k] = (uint8_t)rnd();
		junk[0] = (uint8_t)(1 + rnd() % 8);
		c.input(junk, n, t);
		if (!(i % 50)) c.tick(t += TICK_US);
	}
	printf("acks of nothing sent, junk: %s\n", ok ? "taken" : "REFUSED");
	printf("window: %s\n", ((c.window() >= NP_CWND_MIN) && (c.window() <= NP_RWIN) && (c.held() <= NP_RWIN)) ? "in bounds" : "OUT");
}

int main(int argc, char** argv) {
	for (int i = 1; i < argc; i++)
		if (!strcmp(argv[i], "-v")) verbose = true;
		else if (!strcmp(argv[i], "-t") && (i + 1 < argc)) trace = argv[++i];
	static const caseDef cases[] = {
		// name  MB/s  ms  queue  loss jitter msgs least  p95: the line, one way, its queue (ms), lost per
		// mille, more delay at random (ms); messages of 540 KB; the line's share at least; the
		// datagrams' wait over the path's own delay, 95 of 100 (ms)
		{"lan",     40.0,  2,  50,    0,   0,  100, 0.70,  30},
		{"dsl",      2.0, 25, 200,    0,   0,   20, 0.85,  40},
		{"fiber",   12.0, 50, 100,    0,   0,  100, 0.80,  40},
		{"far",      5.0, 90, 200,    0,   0,   60, 0.75,  40},
		{"slow",     0.5, 40, 300,    0,   0,    6, 0.85,  40},
		{"shallow",  3.0, 30,   8,    0,   0,   30, 0.60,  20},
		{"lossy",    5.0, 40, 100,    5,   0,   40, 0.70,  40},
		{"wifi",     4.0, 20, 100,    2,  15,   40, 0.50,  50},
	};
	for (const caseDef& c : cases) line_case(c);
	silent();
	hostile();
	return 0;
}
