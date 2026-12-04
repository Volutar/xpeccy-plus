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

// emulation thread: around each emulation cycle, and at every frame end
void flate_cycle_begin(long long now);
void flate_cycle_end(long long now);
void flate_frame_end(long long now, bool watched);

// emulation thread: a frame handed to the gui; fresh: the gui had taken the one before,
// so the wait starts with this one
void flate_handed(long long frameEnd, bool fresh);
// gui thread: frames taken - the end of the first of them, the one waited for longest -
// and the picture painted, frameEnd 0 when nothing new was taken
long long flate_take();
void flate_shown(long long frameEnd, long long now, int nsPerFrame, bool watched);

// the pacer's tick: the line, once a second
void flate_tick(long long now);
