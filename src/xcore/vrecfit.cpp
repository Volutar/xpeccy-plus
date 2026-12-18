#include <cmath>
#include <cstdlib>

#include "vrecfit.h"

static void fit_put(std::vector<short>& buf, sndPair lev) {
	buf.push_back((short)((lev.left < -32768) ? -32768 : (lev.left > 32767) ? 32767 : lev.left));
	buf.push_back((short)((lev.right < -32768) ? -32768 : (lev.right > 32767) ? 32767 : lev.right));
}

// n samples stretched or squeezed to get
static void fit_stretch(std::vector<short>& out, const sndPair* snd, long long n, long long get) {
	for (long long i = 0; i < get; i++) {
		double pos = (get > 1) ? (double)i * (n - 1) / (get - 1) : 0;
		long long a = (long long)pos;
		long long b = (a + 1 < n) ? a + 1 : n - 1;
		double f = pos - a;
		sndPair lev;
		lev.left = (int)(snd[a].left * (1 - f) + snd[b].left * f);
		lev.right = (int)(snd[a].right * (1 - f) + snd[b].right * f);
		fit_put(out, lev);
	}
}

static long long fit_clamp(long long v, long long lim) {
	return (v > lim) ? lim : (v < -lim) ? -lim : v;
}

// What n samples may be off by unheard: 2 for a frame's time rounded to whole samples either
// way, and 1 %, a pitch change of 17 cents
static long long fit_slack(long long n) {
	return 2 + n / 100;
}

void vrec_fit(vrecFit* st, const sndPair* snd, long long n, double smp, bool hostTimed, std::vector<short>& out) {
	out.clear();
	st->expect += smp;
	long long due = llround(st->expect) - st->written;	// below 0: the sound is ahead by more than this picture's time
	long long want = (due > 0) ? due : 0;
	long long get = want;
	long long head = 0;		// samples before the stream: silence in, or the stream's own left out
	if ((n > 0) && !hostTimed && !st->sounded) {
		// the first picture stands for its whole frame, the sound began somewhere in it
		head = want - n;
	} else if ((n > 0) && hostTimed) {
		if (std::llabs(n - want) <= fit_slack(want)) get = n;
	} else if (n > 0) {
		// the lead of one sign through the last pictures, its least: a drift, not a late end
		long long lead = n - want;
		for (int i = 0; (i < VREC_FIT_LOOK) && lead; i++) {
			long long d = st->lead[i];
			if ((d > 0) != (lead > 0) || (d < 0) != (lead < 0)) lead = 0;
			else if (std::llabs(d) < std::llabs(lead)) lead = d;
		}
		if (std::llabs(lead) <= fit_slack(want)) lead = 0;
		// taken back by the slack a frame at most
		get = n - fit_clamp(lead, fit_slack(n));
		// and held within a video frame of the pictures, the 2 samples of rounding over it
		long long frame = 2 + llround((st->frame > 0) ? st->frame : smp);
		if (get > due + frame) get = due + frame;
		if (get < due - frame) get = due - frame;
		if (get < 1) get = 1;
	}
	if (head) {
		out.assign((head > 0) ? head * 2 : 0, 0);
		for (long long i = (head < 0) ? -head : 0; i < n; i++) fit_put(out, snd[i]);
	} else if ((n > 0) && (get == n)) {
		for (long long i = 0; i < n; i++) fit_put(out, snd[i]);
	} else if (n > 0) {
		fit_stretch(out, snd, n, get);
	} else {
		out.assign(want * 2, 0);
	}
	st->written += get;
	if (n > 0) st->sounded = true;
	st->lead[st->pos] = st->written - llround(st->expect);
	st->pos = (st->pos + 1) % VREC_FIT_LOOK;
}
