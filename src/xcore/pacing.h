#pragma once

#ifndef _WIN32
#include <condition_variable>
#include <mutex>
#endif

// Paces the emulation thread from the wall clock instead of the audio callback.
//
// Why:
// The emulation thread runs until it has made conf.snd.need samples. That
// counter used to be filled by the SDL audio callback - once per audio
// buffer. So the emulation ran in bursts the size of the audio buffer.
// Two problems came from that:
//  1) The buffer is not a whole number of frames, so the number of frames
//     made per burst slowly drifts. About every 3 seconds one frame comes
//     out late or is skipped - a visible hitch, very clear on gigascreen
//     (it alternates two pictures every frame, so a lost frame flashes).
//  2) Input is only read while the thread runs, so a big audio buffer means
//     big input lag.
//
// Fix:
// Between its runs the emulation thread waits here, 2 ms at a time, and fills
// conf.snd.need from the real time that passed, no matter how big the audio
// buffer is. Input is then read often. It also wakes at the moment the machine's
// frame ends: a frame left to the next 2 ms step comes up to a step late, each by
// a different amount, and a VRR display's rate wavers with it. The audio ring
// buffer already separates making sound from playing it (see sndGetRingDistance
// in sound.cpp), so pacing from the clock instead of the callback does not hurt
// audio.

// monotonic ns since pacingInit(), the timebase the emulation thread runs on
long long paceClockNs();

// One thread's wait for a moment of paceClockNs, to well under a millisecond
// where the system has the timer for it (Windows 10 1803 and newer)
class paceNap {
	public:
		paceNap();
		~paceNap();
		paceNap(const paceNap&) = delete;
		paceNap& operator=(const paceNap&) = delete;
		void until(long long ns);	// or until wake()
		void wake();			// from any thread; with no one waiting it ends the next wait
	private:
#ifdef _WIN32
		void* tmr;
		void* ev;
#else
		std::mutex guard;
		std::condition_variable cond;
		bool woken = false;
#endif
};

void pacingInit();
void pacingClose();	// the emulation thread has ended

// On the emulation thread. Waits for the next step or the end of the machine's frame,
// toFrameNs of its time from here (-1: not known), and hands the samples out
void pacing_wait(long long toFrameNs);
void pacing_run_on();		// fast mode's: no wait
void pacing_restart();		// the machine owes nothing for the time up to now
// at a frame's end mid-run: hands out the time so far, 2 ms of it or more, so that
// conf.snd.need says how far the machine is behind (Frame skip reads it)
void pacing_frame_end();
// any thread: the wait is over
void pacing_wake();

// VSync (xgui/dispsync.h). While locked the display's vblanks hand out the time
// instead of the clock: one machine frame for every n of them, the machine run
// at speed (the display's rate over n times its own) and the sound with it.
// n = 0 lets go.
void pacing_lock(int n, double speed);
int pacing_locked();		// n, 0 when not locked
double pacing_lock_speed();	// the speed the lock runs the machine at, 1.0 when not locked
void pacing_vblank(long long ns);	// on the vblank thread
// a netplay session's time sync: the machine at s of its speed (1.0 none), on the clock
// and under the lock alike
void pacing_np_scale(double s);
// the lock holds but its vblanks stopped coming (a window drag, a screen asleep):
// the clock stands in until they are back
bool pacing_lock_stalled();
