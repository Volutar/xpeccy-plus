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
void np_in_release_all();				// every key, contact and button this side holds

// Called at a frame end before the local record is taken: the bench's script presses
// its keys here, as a player would have during the frame
extern std::function<void(Computer*)> np_frame_source;

// The emulation thread, at a frame end: the frame's records applied
void np_frame_end(Computer*);
