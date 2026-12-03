// Netplay's input: what one participant's devices did in one frame, as bytes, and
// what those bytes do to the machine.
//
// A slot is what one participant drives: its keyboard, two joysticks, a mouse, the
// NMI button. Each frame of each slot is a short record of events, made on the side
// that owns the slot and applied, unchanged, on every side at the same frame end -
// so the machines see the same input at the same T wherever they run.
//
// A key travels resolved: the sender's keymap and typing have already turned the
// host key into what the machine gets (keyEntry), so no keymap is sent and each
// participant keeps the layout of its own keyboard. The session's table then says
// which slots reach which device: keys of all slots OR by themselves (the matrix
// counts presses), joysticks are the OR of the slots on each, mouse moves add up.
//
// What the slots hold in the machine (their joysticks, their mouse buttons) is kept
// in npMach, beside the machine's own state: a rollback puts it back with the rest.

#pragma once

#include "spectrum.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NP_SLOTS	4

// what a slot's joystick drives
enum {
	NPJ_NONE = 0,
	NPJ_J1,		// comp->joy
	NPJ_J2		// comp->joyb
};

// the session's table, one per slot
typedef struct {
	unsigned char keys;	// its keyboard reaches the machine
	unsigned char joy[2];	// its joystick 1 and 2: NPJ_*
	unsigned char mouse;	// its mouse moves and buttons
	unsigned char nmi;	// it may press the NMI button
} npSlotRule;

// what the slots hold in the machine: put back with the machine on a rollback
typedef struct {
	unsigned char joy[NP_SLOTS][2];		// XJ_* contacts down
	unsigned char mbtn[NP_SLOTS];		// mouse buttons down: left 1, right 2, middle 4
} npMach;

// a record being written; grows as needed
typedef struct {
	unsigned char* data;
	int len;
	int cap;
} npRec;

void npr_clear(npRec*);
void npr_free(npRec*);
void npr_append(npRec*, const unsigned char*, int len);

// key flags
#define NPK_DOWN	1	// pressed, else let go
#define NPK_RAW		2	// to the keyboard itself (kbd_press), as the virtual keyboard does, not through the board
#define NPK_GRAB	4	// the host's keyboard grabbed: a Profi takes its xt layout

// The events, as the side owning a slot writes them
void npr_key(npRec*, const keyEntry*, int flags);
void npr_nxrow(npRec*, int row, int col, int down);	// a Next extended key on the membrane's rows
void npr_joy(npRec*, int which, int state);		// joystick 0/1, every contact as it stands now
void npr_mouse(npRec*, int dx, int dy, int buttons, int wheel);	// counter steps, buttons down, wheel steps (down +)
void npr_nmi(npRec*, int down);

// The records of one frame, slot by slot (NULL or empty: nothing), applied to the
// machine at its frame end. 0 when a record is broken: what came before it is applied.
int np_apply(Computer*, npMach*, const npSlotRule* table, const unsigned char* const* rec, const int* len);

// whatever the slots hold let go of, in the machine too (a new session, a join)
void np_mach_clear(Computer*, npMach*);

// The input beside the machine's state, which xstate leaves out on purpose: the
// keyboard with its clocks (a shift's lead, the PS/2 log, the repeat), the joysticks'
// contacts, the mouse's counters and buttons, the NMI button (held, let go), what the
// slots hold, and where the tape stands (rewind keeps it beside its states the same way). Not the settings: a
// joystick's type is the session's and stays as it is; the mouse's sensitivity is each
// side's own, its moves come in the record already scaled.
typedef struct {
	Keyboard kbd;
	int joy[2];
	int mx, my;
	unsigned char mwheel, mbtn;
	int nmiKey, nmiUp;
	npMach mach;
	Tape tape;
} npHold;

// in a process: a copy, and the copy put back
void np_hold_get(npHold*, Computer*, const npMach*);
void np_hold_put(const npHold*, Computer*, npMach*);
// for another process: field by field, no pointers; the tape's position travels in the
// snapshot. 0 when the bytes are broken, and then nothing is changed
void npr_hold(npRec*, Computer*, const npMach*);
int np_hold_read(Computer*, npMach*, const unsigned char*, int len);

// The machine as a number two processes can compare: its memory (RAM, the GS's, the
// divMMC's), the records a snapshot writes (szx_ext_sum) and the hold's bytes. Not
// xstate's bytes: those are full of this process's pointers.
unsigned long long np_checksum(Computer*, const npMach*);

#ifdef __cplusplus
}
#endif
