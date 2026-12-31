// Netplay's input. A slot is what one participant drives (keyboard, two joysticks,
// mouse, NMI); each frame of it is a record of events made by its owner and applied
// unchanged on every side at the same frame end. Keys travel resolved (keyEntry), so
// each side keeps its own keymap. The session's table routes slots to devices: keys
// add up (the matrix counts presses), joysticks OR, mouse moves add. What the slots
// hold in the machine is npMach, rolled back with it.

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
	unsigned short joy[NP_SLOTS][2];	// XJ_* contacts down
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

// What one slot's records hold down, followed record by record in order: its keys, the
// Next's rows, the joysticks, the mouse buttons, the NMI. A slot whose player is gone gets
// npt_release's record, which every side applies: nothing it held stays down.
#define NPT_KEYS	32
typedef struct {
	keyEntry key[NPT_KEYS];
	int flags[NPT_KEYS];		// NPK_RAW, NPK_GRAB as it went down
	int keys;
	unsigned char rows[8];
	unsigned short joy[2];
	unsigned char mbtn;
	unsigned char nmi;
} npTrack;
void npt_feed(npTrack*, const unsigned char* rec, int len);
void npt_release(const npTrack*, npRec* out);
// ...and the record that holds down all it holds, as from nothing (a STATE tells a guest so)
void npt_hold(const npTrack*, npRec* out);

// The input xstate leaves out, held beside it: the keyboard with its clocks, the
// joysticks, the mouse's counters and buttons, the NMI button, npMach, and where the tape
// stands. Not settings: a joystick's type is the session's, the mouse's sensitivity
// each side's own (its moves come scaled).
typedef struct {
	Keyboard kbd;
	int joy[2];
	int mx, my;
	unsigned char mwheel, mbtn;
	int nmiKey, nmiUp;
	long long nmiLeft;		// of the time a click holds the button (nmiUntil), ticks
	int nmiLine;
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
// part by part, each summed alone: "RAM 5", "GS RAM 0", "divMMC RAM", "CPU.regs", "hold"
typedef void (*npSumPart)(void* user, const char* name, unsigned long long h);
void np_checksum_parts(Computer*, const npMach*, npSumPart part, void* user);
// What the checksum is made of on this machine, the same in any state of it: two builds whose
// numbers differ do not play on it (a field one of them has not)
unsigned long long np_print(Computer*);
// the records' fields alone, named the same: of a file of ours (a STATE), or with file NULL
// of the machine; the records the two make otherwise left out (szx_ext_sum_file)
void np_ext_parts(Computer*, const unsigned char* file, size_t len, npSumPart part, void* user);

#ifdef __cplusplus
}
#endif
