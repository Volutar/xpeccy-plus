#pragma once

// Late pictures in the log: "video: N frames late, worst M ms (machine X ms, window Y ms)", at most once a second.

// emulation thread: around each emulation cycle, and each frame handed to the gui (fresh: the gui had taken the one before)
void flate_cycle_begin(long long now);
void flate_cycle_end(long long now);
void flate_handed(long long now, bool watched, bool fresh);
// emulation thread: the last frame's work up to its hand-over, ns (netplay's fixed delay)
long long flate_last_busy();

// any thread: the machine replaced or reset, a file put in - the gap up to the next picture is not counted
void flate_restart();

// gui thread: a frame signal taken (before frame_taken), and a picture painted (fresh: a new frame on it)
void flate_taken();
void flate_shown(long long now, int nsPerFrame, bool watched, bool fresh);
