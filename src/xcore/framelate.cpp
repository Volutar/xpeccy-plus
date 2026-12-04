#include <atomic>

#include "framelate.h"
#include "../libxpeccy/xlog.h"

#define FLATE_WINDOW_NS	1000000000LL	// a line at most this often

static void keep_max(std::atomic<long long>& v, long long x) {
	long long old = v.load(std::memory_order_relaxed);
	while ((x > old) && !v.compare_exchange_weak(old, x, std::memory_order_relaxed)) {}
}

// emulation thread
static long long cycleStart = -1;
static long long busyAcc = 0;
static long long lastBusy = 0;
static std::atomic<long long> worstBusy{0};	// the longest one frame's work in the window
static std::atomic<long long> waitSince{0};	// the hand-over of the first frame the gui has not taken
static std::atomic<bool> restartAsked{false};	// a frame at another rate, or the machine replaced

void flate_cycle_begin(long long now) {
	cycleStart = now;
}

void flate_cycle_end(long long now) {
	if (cycleStart >= 0) busyAcc += now - cycleStart;
	cycleStart = -1;
}

// a frame's work ends with its hand-over: run-ahead, the antiflicker mix and the copy included
void flate_handed(long long now, bool watched, bool fresh) {
	long long busy = busyAcc + ((cycleStart >= 0) ? now - cycleStart : 0);
	busyAcc = 0;
	lastBusy = busy;
	if (cycleStart >= 0) cycleStart = now;		// the rest of the cycle is the next frame's
	if (watched) keep_max(worstBusy, busy);
	else restartAsked.store(true, std::memory_order_relaxed);
	if (fresh) waitSince.store(now, std::memory_order_relaxed);
}

long long flate_last_busy() {
	return lastBusy;
}

void flate_restart() {
	restartAsked.store(true, std::memory_order_relaxed);
}

// gui thread
static long long lastShown = -1;	// the last new picture painted, -1: not counting
static long long takenAt = 0;		// the hand-over of the first frame taken since then, 0: none
static long long windowStart = -1;
static long long worstGap = 0;
static long long worstDelay = 0;
static int lateCount = 0;

void flate_taken() {
	if (!takenAt) takenAt = waitSince.load(std::memory_order_relaxed);
}

void flate_shown(long long now, int nsPerFrame, bool watched, bool fresh) {
	if (restartAsked.exchange(false, std::memory_order_relaxed) || !watched) {
		lastShown = (watched && fresh) ? now : -1;	// the gap before this one is no wait
		takenAt = 0;
		return;
	}
	if (!fresh) return;		// the same picture painted again
	// a 50 Hz machine on a 60 Hz display shows some frames two vblanks apart: no stutter
	if (lastShown >= 0) {
		long long gap = now - lastShown;
		if (gap > worstGap) worstGap = gap;
		if (gap > 2LL * nsPerFrame) lateCount++;
	}
	lastShown = now;
	if (takenAt && (now - takenAt > worstDelay)) worstDelay = now - takenAt;
	takenAt = 0;
	if (windowStart < 0) windowStart = now;
	if (now - windowStart < FLATE_WINDOW_NS) return;
	long long busy = worstBusy.exchange(0, std::memory_order_relaxed);
	if (lateCount > 0)
		xlog(XLG_VIDEO, XLL_WARN, "video: %i frame%s late, worst %.1f ms (machine %.1f ms, window %.1f ms)",
			lateCount, (lateCount == 1) ? "" : "s", worstGap / 1e6, busy / 1e6, worstDelay / 1e6);
	windowStart = now;
	worstGap = 0;
	worstDelay = 0;
	lateCount = 0;
}
