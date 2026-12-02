// A netplay session's machine side: the input of every slot latched at the frame end.
//
// With no session, input reaches the machine as it always did: the window writes it
// under the emulation's lock at whatever T it gets there. In a session nothing from
// the window touches the machine. What this side's devices do goes into the record of
// the slot it owns, and the emulation thread applies the records of all slots at the
// frame end - the same frame end on every side, so every side's machine sees the same
// input at the same T (npinput.h).
//
// The window and the emulation thread both write the local record: x_key() and
// friends (xcore.h) send here while a session is on.

#pragma once

#include <atomic>
#include <functional>
#include <vector>

#include "../libxpeccy/npinput.h"

// a session is on: input goes through the slots
extern std::atomic<int> npOn;
static inline bool np_active() {return npOn.load(std::memory_order_relaxed) != 0;}

// A session of one: this side owns slot 0, which drives everything (--np-local).
// For trying the latch out with no one else.
void np_local_start(Computer*);
void np_stop(Computer*);

// What this side's devices did, for the local slot's record. Any thread.
void np_in_key(const keyEntry*, int down, int grab);
void np_in_key_raw(const keyEntry*, int down);		// past the board, as the virtual keyboard presses
void np_in_nxrow(int row, int col, int down);
void np_in_joy(int which, int mask, int down);		// joystick 0 or 1
void np_in_mouse_move(int dx, int dy);			// counter steps, as Mouse.xpos/ypos take them
void np_in_mouse_btn(int bit, int down);		// left 1, right 2, middle 4
void np_in_mouse_wheel(int steps);			// down +
void np_in_nmi(int down);
void np_in_release_all();				// every key this side holds (not the pads' or the mouse's)

// Called at a frame end before a slot's record is taken: the bench's script presses its
// keys here, as a player would have during the frame. The slot and the session's frame
// (from 1) in the bench's peer; -1, -1 in a session of one (the local slot)
extern std::function<void(Computer*, int slot, int frame)> np_frame_source;

// The emulation thread, at a frame end: the frame's records applied
void np_frame_end(Computer*);

// Session events: what changes the machine from outside the records. Each is one at
// the frame end it comes at: no frame before it may be run again (a rollback would
// undo it), and netplay-sync sends it to every side. Called from:
//   NPV_STATE  x_state_replaced(): a reset, the power, a snapshot or file loaded, another machine
//   NPV_MEDIA  x_media_replaced(): a tape or disk put in or taken out
//   NPV_SPEED  xspeed_set(), xm_turbo_step(): the CPU's clock
// The autostart reads the machine and presses Play: the bench waits on it frame by frame.
enum {NPV_STATE = 1, NPV_MEDIA, NPV_SPEED};
void np_event(int kind);

// What a session turns off or keeps to itself (the guards), and where:
// - slow motion and fast forward: refused (xspeed_toggle), every side runs at one pace;
// - rewind: refused (rewind_want); a rollback is the session's own;
// - fast loading's loop skipping: off (fastload_frame), it keeps state of the host's;
// - a medium is written only in a frame run on known input (x_media_spec, the writers);
//   a frame on a guess that wants a write is run again once the input is in;
// - run-ahead: left on, it is this side's own and puts the machine back;
// - flash loading and the tape traps: run in a frame run again as in a live one (they
//   are the session's settings, the same on every side).
// - the serial lines: to nothing (serial_frame), the ESP-01 (the Next's, ZiFi's) taken out
//   and the host's ports closed; their far ends are this host's and are not run again;
// For netplay-sync, where the join decides it: folder disks (their files are the host's),
// RZX play and recording.

// The bench's peer (--bench-np, npsync.cpp): one side of a session of `slots`, owning
// `local`; the others' records come lateMin-lateMax frames late, from the seed. noise:
// every slot presses its joystick's contacts at random, that often in 100 frames.
// log: every final frame end's checksum and picture. portable: a rollback puts the input
// back from the hold's bytes (npr_hold, as another process would get it), over input let go.
typedef struct {
	int nslots, local;
	int lateMin, lateMax;
	unsigned seed;
	int noise;
	const char* log;
	int portable;
} npBenchCfg;
extern npBenchCfg np_bench_cfg;

// one frame run again, as the emulation runs it (ethread.cpp)
extern int (*np_replay_frame)(Computer*);

// a session on np_bench_cfg; events: the frames a session event comes at
void np_bench_start(Computer*, const std::vector<int>& events);
int np_bench_frame();				// the frame end the machine stands at
unsigned long long np_bench_finish(Computer*);	// the frames hash; prints the counts
