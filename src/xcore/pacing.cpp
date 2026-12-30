// CreateWaitableTimerEx is Windows Vista's; a 32-bit MinGW defaults below it (Qt 5 needs Windows 7)
#if defined(_WIN32) && (!defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0601))
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <QElapsedTimer>

#include <algorithm>
#include <atomic>
#include <chrono>

#include "pacing.h"
#include "sound.h"
#include "xcore.h"

#ifdef _WIN32
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

// the longest wait, independent of the audio buffer size
#define PACE_STEP_NS	2000000LL
// a frame that ends this soon after a step takes the step with it
#define PACE_JOIN_NS	1000000LL

// biggest backlog we let build up, in ms of sound. after a long stall (window
// drag, profile switch) the emulation should catch up a bit, not sprint
// through everything it missed
#define PACE_MAX_BACKLOG_MS 100
// no stall counts for more than this: hours of a sleeping computer do not fit an int of samples
#define PACE_STALL_NS	1000000000LL

// The ring has to hold the latency ceiling and a full backlog at once, at the
// highest rate offered. The three numbers live in two files and nothing else
// would notice if they stopped fitting.
static_assert(SND_LATENCY_MAX + PACE_MAX_BACKLOG_MS < SND_RING_SIZE * 250 / SND_MAX_RATE,
	"sound ring too small for the latency ceiling plus the pacer backlog");

// how far the pacer may stretch or squeeze emulated time to hold the ring at
// its target. 0.1% covers any crystal mismatch between this clock and the sound
// card's own, and is far too little to hear or to move the frame rate
#define PACE_TRIM_PPM 1000

// VSync: no vblank for this long and the clock takes over again, ns
#define LOCK_STALL_NS	100000000LL
// the most a stall leaves owed when the vblanks come back, in frames
#define LOCK_MAX_FRAMES	2
// how far the lock steers the sound's speed to hold the ring at its target:
// 0.5 % one target away, a pitch change nobody hears. It only has to take up
// what the display's clock and the sound card's disagree by, and what the rate
// asked of the system is off by.
#define LOCK_TRIM_PPM	5000
// the ring's fill is smoothed over about this many vblanks before it steers:
// the card takes it out a block at a time, and steering on every block jitters
#define LOCK_TRIM_AVG	64

static std::atomic<int> lockN{0};
static std::atomic<double> lockSpeed{1.0};
static std::atomic<double> npScale{1.0};	// a netplay session's: the side ahead runs a touch slower
static std::atomic<long long> lockLastNs{-1};	// the last vblank
static double lockOwedNs = 0;		// emulated time handed out, not yet a sample; vblank thread
static double lockErr = 0;		// the ring's smoothed shortfall, bytes; vblank thread
static std::atomic<int> lockReset{0};	// the vblank thread starts its sums again

static QElapsedTimer paceClock;
static paceNap* nap = nullptr;
// the emulation thread's
static qint64 paceLastNs = 0;
static qint64 paceRemainderNs = 0;
static bool paceFull = false;		// the ring was full: no samples were handed out
static long long paceToFrame = -1;	// what the last wait was told

// The sound card runs off its own crystal, this clock off the host's, and the
// two never quite agree - left alone the ring slowly empties (a click) or fills
// (added lag). Pull it back towards the target: make time run a touch fast when
// the ring is running dry, a touch slow when it is over full. Nothing plays the
// ring under the NULL device, so there is nothing to steer against there.
// what is made and not played: the ring, and what the sound thread has still to
// put into it
static int snd_made_bytes() {
	return sndGetRingDistance() + snd_queued_bytes();
}

static qint64 pace_trim(qint64 dtNs) {
	if (!sndPlaybackActive()) return dtNs;
	int target = sndGetRingTargetBytes();
	if (target < 1) return dtNs;
	int err = target - snd_made_bytes();			// > 0: ring is running dry
	int ppm = toLimits(err * PACE_TRIM_PPM / target, -PACE_TRIM_PPM, PACE_TRIM_PPM);	// full trim one target away
	return dtNs + dtNs * ppm / 1000000;
}

#ifdef _WIN32
paceNap::paceNap() {
	tmr = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	if (!tmr) tmr = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
	ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

paceNap::~paceNap() {
	if (tmr) CloseHandle(tmr);
	if (ev) CloseHandle(ev);
}

void paceNap::wake() {
	SetEvent(ev);
}

void paceNap::until(long long ns) {
	long long left = ns - paceClockNs();
	if (left <= 0) return;
	LARGE_INTEGER due;
	due.QuadPart = -(left / 100);		// relative, in 100 ns
	HANDLE han[2] = {ev, tmr};
	if (tmr && SetWaitableTimer(tmr, &due, 0, nullptr, nullptr, FALSE))
		WaitForMultipleObjects(2, han, FALSE, (DWORD)(left / 1000000) + 50);
	else
		WaitForSingleObject(ev, (DWORD)(left / 1000000) + 1);
}
#else
paceNap::paceNap() {}
paceNap::~paceNap() {}

void paceNap::wake() {
	{
		std::lock_guard<std::mutex> lock(guard);
		woken = true;
	}
	cond.notify_one();
}

void paceNap::until(long long ns) {
	long long left = ns - paceClockNs();
	if (left <= 0) return;
	std::unique_lock<std::mutex> lock(guard);
	cond.wait_for(lock, std::chrono::nanoseconds(left), [this]() {return woken;});
	woken = false;
}
#endif

void pacing_wake() {
	if (nap) nap->wake();
}

bool pacing_lock_stalled() {
	long long last = lockLastNs;
	return (last < 0) || (paceClock.nsecsElapsed() - last > LOCK_STALL_NS);
}

// this clock hands the time out, not the display's vblanks (pacing_vblank)
static bool clock_paces() {
	return !lockN || pacing_lock_stalled();
}

// the time since the last call, as samples to make
static void pace_hand_out() {
	qint64 nowNs = paceClock.nsecsElapsed();
	qint64 dtNs = std::min<qint64>(nowNs - paceLastNs, PACE_STALL_NS) + paceRemainderNs;
	paceLastNs = nowNs;
	paceFull = false;

	if (!clock_paces()) {
		paceRemainderNs = 0;
	} else if (!conf.emu.fast && !conf.emu.pause) {
		dtNs = pace_trim(dtNs);
		// samples for the elapsed time; keep the remainder to avoid drift
		qint64 samples = (dtNs * conf.snd.rate) / 1000000000LL;
		paceRemainderNs = dtNs - (samples * 1000000000LL) / conf.snd.rate;
		// the ring buffer is only drained by a device that plays it. the NULL
		// device never does, so waiting for it to drain would stop the
		// emulation for good - skip the check when nothing is playing.
		int wait = sndPlaybackActive() && (snd_made_bytes() >= SND_RING_HIGH_WATER);
		if ((samples > 0) && !wait) {
			int maxNeed = conf.snd.rate * PACE_MAX_BACKLOG_MS / 1000;
			conf.snd.need += (int)samples;
			if (conf.snd.need > maxNeed)
				conf.snd.need = maxNeed;
		}
		paceFull = wait;
	} else {
		conf.snd.need = 0;
		paceRemainderNs = 0;
	}
	sndAutoTick(nowNs);
}

void pacing_wait(long long toFrameNs) {
	qint64 till = paceLastNs + PACE_STEP_NS;
	// told the same twice, the machine stands (rewind, the file menu): no frame of its own is coming
	const bool runs = (toFrameNs >= 0) && (toFrameNs != paceToFrame);
	paceToFrame = toFrameNs;
	if ((toFrameNs >= 0) && (conf.snd.need > 0)) {
		// due now: the cycle was cut short for a thread that wanted the lock, or a vblank
		// came just after it
		till = 0;
	} else if (runs && !paceFull && clock_paces()) {
		// + 2: one sample to pass the frame's end, one for the part of a sample the machine is into
		long long n = (long long)(toFrameNs / sndNsPerOutSample()) + 2;
		qint64 due = paceLastNs - paceRemainderNs + n * 1000000000LL / conf.snd.rate;
		if (due < till + PACE_JOIN_NS) till = due;
	}
	nap->until(till);
	pace_hand_out();
}

void pacing_restart() {
	conf.snd.need = 0;
	paceLastNs = paceClock.nsecsElapsed();
	paceRemainderNs = 0;
	paceFull = false;
}

void pacing_run_on() {
	pace_hand_out();
}

void pacing_frame_end() {
	if (paceClock.nsecsElapsed() - paceLastNs >= PACE_STEP_NS) pace_hand_out();
}

void pacing_lock(int n, double speed) {
	if (n < 0) n = 0;
	if ((n == lockN) && (speed == lockSpeed)) return;
	if (n != lockN) lockReset = 1;
	lockSpeed = speed;
	lockN = n;
	// at once, not on the next vblank: the frame made meanwhile is at the new speed
	sndSetLockScale((n ? speed : 1.0) * npScale);
}

// Each sample stands for that much less emulated time: on the clock the machine runs
// slower while the card gets every sample it asks for; under the lock a vblank hands out
// that much less of a frame (pacing_vblank)
void pacing_np_scale(double s) {
	if ((s <= 0.0) || (s == npScale)) return;
	npScale = s;
	if (!lockN) sndSetLockScale(s);
}

int pacing_locked() {
	return lockN;
}

double pacing_lock_speed() {
	return lockN ? lockSpeed.load() : 1.0;
}

// One vblank: 1/n of a frame of emulated time, as samples to make. The time is
// kept in emulated ns, not samples: the steer below changes how much one sample
// stands for, and the frame's end has to stay where it is against the vblank.
void pacing_vblank(long long ns) {
	int n = lockN;
	if (!n) return;
	long long before = lockLastNs.exchange(ns);
	// back from a stall the clock has paid for the time meanwhile
	if (lockReset.exchange(0) || (before < 0) || (ns - before > LOCK_STALL_NS)) {
		lockOwedNs = 0;
		lockErr = 0;
	}
	Computer* comp = conf.zx;
	if (!comp || conf.emu.fast || conf.emu.pause) {
		lockOwedNs = 0;
		return;
	}
	double speed = lockSpeed;
	if (sndPlaybackActive()) {
		int target = sndGetRingTargetBytes();
		if (target > 0) {
			lockErr += ((target - snd_made_bytes()) - lockErr) / LOCK_TRIM_AVG;
			double e = lockErr / target;
			if (e > 1.0) e = 1.0;
			if (e < -1.0) e = -1.0;
			double trim = e * LOCK_TRIM_PPM / 1e6;
			static long long told = -1;
			if (xlog_on(XLG_SOUND, XLL_DEBUG) && ((told < 0) || (ns - told >= 10000000000LL))) {
				told = ns;
				xlog(XLG_SOUND, XLL_DEBUG, "vsync: the ring at %i of %i bytes, sound steered %+.0f ppm",
					snd_made_bytes(), target, -trim * 1e6);
			}
			// running dry: each sample spans less emulated time, so more of them
			// are made for the same frame
			sndSetLockScale(speed * (1.0 - trim) * npScale);
			// let go meanwhile (pacing_lock): its 1.0 is not to be lost under ours
			if (!lockN) sndSetLockScale(npScale);
		}
	}
	lockOwedNs += (double)comp->vid->nsPerFrame / n * npScale;
	double per = sndNsPerOutSample();
	if (per <= 0) return;
	int samples = (int)(lockOwedNs / per);
	lockOwedNs -= samples * per;
	// nothing plays what is made past the high water: no more of it
	if (sndPlaybackActive() && (snd_made_bytes() >= SND_RING_HIGH_WATER)) return;
	int maxNeed = (int)(LOCK_MAX_FRAMES * comp->vid->nsPerFrame / per);
	conf.snd.need += samples;
	if (conf.snd.need > maxNeed) conf.snd.need = maxNeed;
	pacing_wake();
}

long long paceClockNs() {
	return paceClock.nsecsElapsed();
}

void pacingInit() {
	paceClock.start();
	xlog_set_clock(paceClockNs);	// only now does it read anything sensible
	pacing_restart();
	nap = new paceNap;
}

void pacingClose() {
	delete nap;
	nap = nullptr;
}
