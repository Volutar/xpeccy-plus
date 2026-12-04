#pragma once

// Frames that reach the window late, told in the log so a user's log shows where the
// time went: a WARN line at most once a second, nothing while every frame is on time.
//
//   video: N frames late, worst M ms (machine X ms, window Y ms)
//
// M: the longest time between two pictures shown. X: the longest the emulation thread
// worked on one frame. Y: the longest from a frame's end to its picture painted.
// Only at normal speed, running: fast forward, slow motion, pause and the rewind's
// playback make frames at other rates. All times are paceClockNs().

// emulation thread: around each emulation cycle, and at every frame end - the rewind's
// and fast mode's too, as not watched
void flate_cycle_begin(long long now);
void flate_cycle_end(long long now);
void flate_frame_end(long long now, bool watched);

// emulation thread: a frame handed to the gui; fresh: the gui had taken the one before,
// so the wait starts with this one
void flate_handed(long long frameEnd, bool fresh);
// gui thread: a frame signal taken, before the emulation is told it may send the next
// (frame_taken); and a picture painted - one with nothing new on it is not counted
void flate_taken();
void flate_shown(long long now, int nsPerFrame, bool watched);

// the pacer's tick: the line, once a second
void flate_tick(long long now);
