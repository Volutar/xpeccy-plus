#pragma once

// The video recorder's sound, fitted to the time the pictures stand for (vidrec.cpp's
// writer). No Qt: tests/core/vrecfit runs it as it is.

#include <vector>

#include "../libxpeccy/sound/sndcommon.h"

#define VREC_FIT_LOOK	16	// pictures in a row the sound must lead (or lag) to be a drift, not a frame end seen late

struct vrecFit {
	double frame = 0;	// samples in a frame of video; 0: the picture's own time
	double expect = 0;	// samples the pictures so far stand for
	long long written = 0;	// ...and those put out
	long long lead[VREC_FIT_LOOK] = {0};	// the sound ahead of the last pictures, in samples
	int pos = 0;
	bool sounded = false;	// the first sound has come
};

// A picture's n samples, out as 16-bit stereo for the time smp it stands for. Timed by
// emulated time they are the output's own stream, cut where the frame ended: a cut off (a
// frame end seen late, as the Next's DMA holds the CPU past it) goes out as it came, the
// next picture making it up; a drift is taken back by 1 % a frame at most, and the sound
// is never more than a frame of video off the pictures. Timed by the host's clock (fast
// mode, rewind) they are stretched to the time.
void vrec_fit(vrecFit* st, const sndPair* snd, long long n, double smp, bool hostTimed, std::vector<short>& out);
