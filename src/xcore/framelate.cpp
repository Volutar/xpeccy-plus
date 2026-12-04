#include <atomic>

#include "framelate.h"
#include "../libxpeccy/xlog.h"

#define FLATE_WINDOW_NS	1000000000LL	// a line at most this often

// the worst of each, since the last line; written by their own threads, taken by the pacer's
static std::atomic<long long> worstGap{0};	// between two pictures shown
static std::atomic<long long> worstBusy{0};	// the emulation thread's work on one frame
static std::atomic<long long> worstDelay{0};	// a frame's end to its picture
static std::atomic<int> lateCount{0};

static void keep_max(std::atomic<long long>& v, long long x) {
	long long old = v.load(std::memory_order_relaxed);
	while ((x > old) && !v.compare_exchange_weak(old, x, std::memory_order_relaxed)) {}
}

// emulation thread
static long long cycleStart = -1;
static long long busyAcc = 0;

void flate_cycle_begin(long long now) {
	cycleStart = now;
}

void flate_cycle_end(long long now) {
	if (cycleStart >= 0) busyAcc += now - cycleStart;
	cycleStart = -1;
}

// a frame at another rate (fast, rewind): the gap up to the next picture is not one to count
static std::atomic<bool> unwatched{false};

void flate_frame_end(long long now, bool watched) {
	long long busy = busyAcc + ((cycleStart >= 0) ? now - cycleStart : 0);
	busyAcc = 0;
	if (cycleStart >= 0) cycleStart = now;		// the rest of the cycle is the next frame's
	if (watched) keep_max(worstBusy, busy);
	else unwatched.store(true, std::memory_order_relaxed);
}

// the end of the first frame handed over that the gui has not taken yet
static std::atomic<long long> waitSince{0};

void flate_handed(long long frameEnd, bool fresh) {
	if (fresh) waitSince.store(frameEnd, std::memory_order_relaxed);
}

// gui thread
static long long lastShown = -1;	// when the last new picture was painted, -1: not counting
static long long takenEnd = 0;		// the end of the first frame taken since then, 0: none

void flate_taken() {
	if (!takenEnd) takenEnd = waitSince.load(std::memory_order_relaxed);
}

void flate_shown(long long now, int nsPerFrame, bool watched) {
	bool restart = unwatched.exchange(false, std::memory_order_relaxed);
	long long end = takenEnd;
	takenEnd = 0;
	if (!watched) {
		lastShown = -1;		// the next gap is not one the player waited through
		return;
	}
	if (!end) return;		// the same picture painted again: nothing new shown
	if (restart) lastShown = -1;
	if (lastShown >= 0) {
		long long gap = now - lastShown;
		keep_max(worstGap, gap);
		if (gap > nsPerFrame * 3LL / 2) lateCount.fetch_add(1, std::memory_order_relaxed);
	}
	lastShown = now;
	keep_max(worstDelay, now - end);
}

// the pacer
static long long lastTick = -1;

void flate_tick(long long now) {
	if ((lastTick >= 0) && (now - lastTick < FLATE_WINDOW_NS)) return;
	lastTick = now;
	int late = lateCount.exchange(0);
	long long gap = worstGap.exchange(0);
	long long busy = worstBusy.exchange(0);
	long long delay = worstDelay.exchange(0);
	if (late > 0)
		xlog(XLG_VIDEO, XLL_WARN, "video: %i frame%s late, worst %.1f ms (machine %.1f ms, window %.1f ms)",
			late, (late == 1) ? "" : "s", gap / 1e6, busy / 1e6, delay / 1e6);
}
