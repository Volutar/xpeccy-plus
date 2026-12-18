// vrecfit-bench: the video recorder's sound fitted to the pictures (src/xcore/vrecfit.cpp).
// A continuous stream cut into frames as the emulation hands it over: where a frame end was
// seen late (the Next's DMA) the cut is uneven, and the recording must still be the stream
// itself. A stream that drifts (VSync's steer) is taken back gently; host-timed frames are
// stretched to their time; a stream off its time all along is kept to it, never squeezed hard.
//
//   vrecfit-bench

#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <vector>

#include "../../../src/xcore/vrecfit.h"

#define FRAMES 200
#define SMP 893.44		// a Next frame at 44100 Hz, as in Crazy Cars 3

static std::vector<sndPair> ramp(long long n) {
	std::vector<sndPair> v(n);
	for (long long i = 0; i < n; i++) {
		v[i].left = (int)(i % 30011) - 15000;
		v[i].right = -v[i].left;
	}
	return v;
}

// frame k's samples: whole ones by the time, moved by shift[k] at its end
static std::vector<long long> cuts(const int* shift) {
	std::vector<long long> c;
	long long prev = 0;
	for (int k = 0; k < FRAMES; k++) {
		long long end = (long long)((k + 1) * SMP) + shift[k];
		c.push_back(end - prev);
		prev = end;
	}
	return c;
}

struct res {
	std::vector<short> all;
	long long worst = 0;		// the furthest the sound got from the pictures, in samples
	int stretched = 0;		// frames not as they came
	double most = 0;		// the most a frame was stretched or squeezed, as a share of it
	double least = 1;		// the least a frame was squeezed to, as a share of it
	long long last = 0;		// the furthest off over the last 100 pictures
};

// each picture k standing for smp[k] samples, a frame of video SMP
static res run(const std::vector<sndPair>& s, const std::vector<long long>& n, const std::vector<double>& smp, bool host) {
	res r;
	vrecFit st;
	st.frame = SMP;
	std::vector<short> out;
	long long pos = 0;
	for (size_t k = 0; k < n.size(); k++) {
		vrec_fit(&st, s.data() + pos, n[k], smp[k], host, out);
		bool same = ((long long)out.size() == n[k] * 2);
		for (long long i = 0; same && (i < n[k]); i++)
			same = (out[2 * i] == s[pos + i].left) && (out[2 * i + 1] == s[pos + i].right);
		if (!same) r.stretched++;
		if (!same && (k > 0) && n[k]) {
			double d = std::fabs((double)out.size() / 2 / n[k] - 1);
			if (d > r.most) r.most = d;
			if ((double)out.size() / 2 / n[k] < r.least) r.least = (double)out.size() / 2 / n[k];
		}
		pos += n[k];
		r.all.insert(r.all.end(), out.begin(), out.end());
		long long off = std::llabs(st.written - llround(st.expect));
		if (off > r.worst) r.worst = off;
		if ((k + 100 >= n.size()) && (off > r.last)) r.last = off;
	}
	return r;
}

static res run(const std::vector<sndPair>& s, const std::vector<long long>& n, double smp, bool host) {
	return run(s, n, std::vector<double>(n.size(), smp), host);
}

// pictures standing for SMP each, their samples ending as ends[] say
static std::vector<long long> by_ends(const std::vector<long long>& ends) {
	std::vector<long long> n;
	long long prev = 0;
	for (long long e : ends) {
		n.push_back(e - prev);
		prev = e;
	}
	return n;
}

static bool verbatim(const res& r, const std::vector<sndPair>& s) {
	if (r.all.size() != s.size() * 2) return false;
	for (size_t i = 0; i < s.size(); i++)
		if ((r.all[2 * i] != s[i].left) || (r.all[2 * i + 1] != s[i].right)) return false;
	return true;
}

int main() {
	// the tunnel's frames: a late end takes 15, 5 and 36 samples of the next frame
	int shift[FRAMES] = {0};
	shift[40] = 15;
	shift[60] = 5;
	shift[80] = 36;
	shift[120] = 36;
	shift[121] = 20;
	shift[150] = 36;		// late by as much two frames running
	shift[151] = 36;
	std::vector<long long> n = cuts(shift);
	long long total = 0;
	for (long long k : n) total += k;
	std::vector<sndPair> s = ramp(total);

	printf("== uneven\n");
	res r = run(s, n, SMP, false);
	printf("verbatim: %s\n", verbatim(r, s) ? "yes" : "no");
	printf("frames stretched: %d\n", r.stretched);
	printf("sound off the pictures: %s\n", (r.worst <= 36) ? "36 samples at most" : "more");

	// a frame end seen most of a frame late (a long DMA run at 3.5 MHz): still the stream
	printf("== late by a frame\n");
	int far[FRAMES] = {0};
	far[50] = 800;
	n = cuts(far);
	r = run(s, n, SMP, false);
	printf("verbatim: %s\n", verbatim(r, s) ? "yes" : "no");

	// VSync steering the sound 0.17 % one way, then the other, and with late frame ends in
	// most frames too: the drift taken back by 1 % a frame (and 2 samples), the sound within a frame
	for (int kind = 0; kind < 3; kind++) {
		double e = (kind == 1) ? -0.0017 : 0.0017;
		printf("== drift %s\n", (kind == 0) ? "ahead" : (kind == 1) ? "behind" : "with late ends");
		int frames = 3000;
		std::vector<long long> ends;
		for (int k = 0; k < frames; k++) {
			long long late = (kind == 2) && (k % 5) && (k < frames - 1) ? (k * 7919) % 200 : 0;
			ends.push_back((long long)((k + 1) * SMP * (1 + e)) + late);
		}
		std::vector<long long> d = by_ends(ends);
		std::vector<sndPair> sd = ramp(ends.back());
		r = run(sd, d, SMP, false);
		printf("frames stretched: %s\n", (r.most <= 0.015) ? "1.5 % at most" : "more");
		if (kind < 2)
			printf("sound off the pictures: %s\n", (r.worst <= 44) ? "a ms at most" : "more");
		else
			printf("sound off the pictures: %s\n", (r.worst <= 2 + (long long)SMP) ? "a frame at most" : "more");
	}

	// fast mode or rewind: 1.3 times the time's samples, each frame stretched to its time
	printf("== host timed\n");
	std::vector<long long> fast(FRAMES, (long long)(SMP * 1.3));
	std::vector<sndPair> sf = ramp((long long)(SMP * 1.3) * FRAMES);
	r = run(sf, fast, SMP, true);
	printf("frames stretched: %d of %d\n", r.stretched, FRAMES);
	printf("sound off the pictures: %s\n", (r.worst <= 1) ? "a sample at most" : "more");

	// emulated time with a stream off its time all along: kept within a frame of the pictures,
	// each frame fitted to its time, no frame squeezed to a fraction of it
	printf("== off its time\n");
	r = run(sf, fast, SMP, false);
	printf("sound off the pictures: %s\n", (r.worst <= (long long)SMP + 2) ? "a frame at most" : "more");
	printf("frames squeezed: %s\n", (r.most <= 0.25) ? "by a quarter at most" : "harder");

	// past a frame off (a stream far off its time for a while), then a drift of 0.3 %: back
	printf("== back from a frame off\n");
	std::vector<long long> ends;
	for (int k = 0; k < 3000; k++)
		ends.push_back((long long)((k < 10) ? (k + 1) * SMP * 1.3 : 10 * SMP * 1.3 + (k - 9) * SMP * 1.003));
	n = by_ends(ends);
	std::vector<sndPair> sb = ramp(ends.back());
	r = run(sb, n, SMP, false);
	printf("off by a frame: %s\n", (r.worst > (long long)SMP) ? "yes" : "no");
	printf("at the end: %s\n", (r.last <= 88) ? "2 ms at most" : "more");

	// pictures of one and a half and of half a frame by turns (60 Hz pictures, slow motion),
	// the stream off its time: held a frame off, and no picture's sound crushed
	printf("== long and short pictures\n");
	std::vector<double> turns;
	std::vector<long long> nt;
	for (int k = 0; k < FRAMES; k++) {
		turns.push_back((k & 1) ? SMP / 2 : SMP * 1.5);
		nt.push_back((long long)(turns.back() * 1.3));
	}
	long long tt = 0;
	for (long long k : nt) tt += k;
	r = run(ramp(tt), nt, turns, false);
	printf("sound off the pictures: %s\n", (r.worst <= (long long)SMP + 2) ? "a frame at most" : "more");
	printf("pictures squeezed: %s\n", (r.least >= 0.5) ? "to half at most" : "harder");

	// a lead within the slack all along (a frame end late by 8 from frame 10 on): as it came
	printf("== a lead within the slack\n");
	int small[FRAMES] = {0};
	for (int k = 10; k < FRAMES - 1; k++) small[k] = 8;
	n = cuts(small);
	r = run(s, n, SMP, false);
	printf("verbatim: %s\n", verbatim(r, s) ? "yes" : "no");

	// the recording starts within a frame: its sound only from there, silence before it
	printf("== starts within a frame\n");
	n = cuts(shift);
	n[0] -= 500;
	std::vector<sndPair> s0(s.begin() + 500, s.end());
	r = run(s0, n, SMP, false);
	std::vector<sndPair> lead(500 + s0.size());
	std::copy(s0.begin(), s0.end(), lead.begin() + 500);
	printf("silence, then the stream as it came: %s\n", verbatim(r, lead) ? "yes" : "no");

	// no sound made: silence as long as the pictures
	printf("== silent\n");
	std::vector<long long> none(FRAMES, 0);
	r = run(s, none, SMP, false);
	bool quiet = true;
	for (short v : r.all) quiet = quiet && (v == 0);
	printf("samples: %lld for %lld, silent: %s\n", (long long)r.all.size() / 2, llround(SMP * FRAMES), quiet ? "yes" : "no");
	return 0;
}
