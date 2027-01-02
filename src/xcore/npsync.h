// A netplay session's machine side. In a session the window never touches the machine:
// x_key() and friends (xcore.h) write this side's slot record, and the emulation thread
// applies every slot's at the frame end, the same T on every side (npinput.h).

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../libxpeccy/npinput.h"
#include "npcard.h"
#include "npwire.h"

// a session is on: input goes through the slots
extern std::atomic<int> npOn;
static inline bool np_active() {return npOn.load(std::memory_order_relaxed) != 0;}

// A session of one: this side owns slot 0, which drives everything (--np-local).
// For trying the latch out with no one else.
void np_local_start(Computer*);
// what a session turns off as it starts, out of the emulation's lock (the guards below
// keep it off): slow motion and fast forward, rewind, the bench's loop skipping, which
// goes by what this side has seen and a frame run again has not
void np_guards_on();

// What this side's devices did, for the local slot's record. Any thread.
void np_in_key(const keyEntry*, int down, int grab);
void np_in_key_raw(const keyEntry*, int down);		// past the board, as the virtual keyboard presses
void np_in_nxrow(int row, int col, int down);
void np_in_joy(int which, int mask, int down);		// joystick 0 or 1
void np_in_mouse_move(int dx, int dy);			// counter steps, as Mouse.xpos/ypos take them
void np_in_mouse_btn(int bit, int down);		// left 1, right 2, middle 4
void np_in_mouse_wheel(int steps);			// down +
void np_in_nmi(int down);
void np_in_keep(int on);					// what this thread presses next is down in the machine already: no record
void np_in_release_all();				// every key this side holds (not the pads' or the mouse's)
// the autostart's keys, between on and off on its thread: the machine's, so they go into this
// side's slot even while its hands reach none (np_sync_hands)
void np_in_machine(int on);
// what they reach: this side's slot's rule, NULL when it is no slot; out of a session all of it.
// Under emu_lock
const npSlotRule* np_hands_rule();

// Called at a frame end before a slot's record is taken: the bench's script presses its
// keys here, as a player would have during the frame. The slot and the session's frame
// (from 1) in the bench's peer; -1, -1 in a session of one (the local slot)
extern std::function<void(Computer*, int slot, int frame)> np_frame_source;

// The emulation thread, at a frame end: the frame's records applied
void np_frame_end(Computer*);

// Session events: what changes the machine from outside the records. Each is one at
// the frame end it comes at: no frame before it may be run again (a rollback would
// undo it), and the host sends it to every side. Called from:
//   NPV_STATE  x_state_replaced(): a reset, the power, a snapshot or file loaded, another machine
//   NPV_MEDIA  x_media_replaced(): a tape or disk put in or taken out
//   NPV_SPEED  xspeed_set(), xm_turbo_step(): the CPU's clock
//   NPV_POKE   a cheat or a poke of the user's; the tape's buttons go as NPV_MEDIA
// The autostart reads the machine and presses Play: the bench waits on it frame by frame.
enum {NPV_STATE = 1, NPV_MEDIA, NPV_SPEED, NPV_POKE};
void np_event(int kind);
// The host, before a change of its own to the machine from outside the records (a click, a
// key, a file): the frames that ran on a guess run again now on the records (made up where
// not heard), the writes they wanted made, so no rollback after undoes the change. Takes the
// emulation's lock; the change goes under the same lock after it
void np_settle_host();
// ...the change from the window, and its event, with no frame end between: the frames settled,
// fn under the emulation's lock, the event after it (kind -1: fn raises its own)
void np_change(int kind, const std::function<void()>& fn);
// A guest, a STATE in hand, before the host's machine comes in: the frames on a guess run again
// on the records known, the writes they wanted made; the rest the STATE replaces
void np_sync_state_settle(Computer* comp, int you);
// ...a STATE of another machine, before the lock goes for the switch: no frame until it is in
void np_sync_switching();

// What a session turns off or keeps to itself (the guards), and where:
// - slow motion and fast forward: refused (xspeed_toggle), every side runs at one pace;
// - rewind: refused (rewind_want); a rollback is the session's own;
// - fast loading's loop skipping: off (fastload_frame), it keeps state of the host's;
// - a medium is written only in a frame run on known input (x_media_spec, the writers,
//   a tape's SAVE trap and recording too); a frame on a guess that wants a write is run
//   again once the input is in;
// - the SAVE trap starting a recording (no flash): not in a session, the window would
//   start it at its own time; the user's Rec, Play and Stop are session events;
// - run-ahead: left on, it is this side's own and puts the machine back;
// - flash loading and the tape traps: run in a frame run again as in a live one (they
//   are the session's settings, the same on every side).
// - the serial lines: to nothing (serial_frame), the ESP-01 (the Next's, ZiFi's) taken out
//   and the host's ports closed; their far ends are this host's and are not run again;
// Where the join decides it: folder disks (their files are the host's),
// RZX play and recording; the Debugger's steps and anything else that runs the machine
// outside emuCycle (no np_frame_end there): refused in a session.

// --- A session over the link (netplay.h; the messages npwire.h) ---
// The host's machine is the session's. A guest gets it at a frame end (STATE), runs on
// the host's records to where the host stands, then plays its slot from a frame the host
// names. Every side runs the machine, sends its slot's records at each frame end and rolls
// back on its own. The window does the link and puts a STATE's machine in; the rest runs
// on the emulation thread at frame ends.
enum {NPS_OFF = 0, NPS_HOST, NPS_CATCHING, NPS_PLAYING, NPS_OBSERVING};

struct npSyncStatus {
	int state = NPS_OFF;
	int slot = -1;			// this side's
	int frame = 0;			// the frame end the machine stands at
	int guessed = 0;		// frames run on a guess
	long long rollbacks = 0, replayed = 0, stalls = 0;
	long long starved = 0;		// the machine stopped for the others' records: each a stutter
	int delay = 0;			// D: this side's presses go in this many frames later
	double ahead = 0;		// frames this side runs ahead of the slowest peer
	int resyncs = 0;		// host: the machines found apart; guest: the host's machine again
};
npSyncStatus np_sync_status();
bool np_sync_on();			// a session is on on this side (its state, no more)
// the session's table of who reaches what, NP_SLOTS rules (a copy)
void np_sync_table(npSlotRule* out);
// the machine's mouse is this side's to move: no session, or its slot has the mouse
bool np_sync_mouse_mine();
// host: its keys, pads and mouse reach its slot (it plays), or none (it points or observes:
// the slot stays, its records empty but for the autostart's keys); what is held goes up
void np_sync_hands(int on);
// paused here: what came is taken and the others hear this side (its silence rule runs)
void np_sync_idle();
// ...by the gui's timer: while a dialog of a load has the machine locked, the emulation's
// thread, which does the above, stands, and the others would end the session in 3 s
void np_sync_alive();
// host: a slot's rule, everyone's from the next frame end (the machine goes to all again)
void np_sync_set_rule(int slot, const npSlotRule& rule);

// once: the link's sync messages come here. HELLO, REFUSE and STATE go on to the window
// (on the netplay thread), the rest to the emulation thread
void np_sync_install(std::function<void(int peer, const std::vector<uint8_t>& msg)> window);
// host: the machine becomes the session's (out of the lock: it turns things off first)
void np_sync_host_start(Computer*);
// host: a guest whose HELLO was right: the machine goes to it at the next frame end, and
// slot `slot` once it has caught up. lists: its NPHF_LIST
void np_sync_admit(int peer, int slot, bool lists);
// host: the Next's card is a folder of the user's whose files take the machine's writes: it
// goes to guests once it takes no more (np_sync_card_keep), which the host is asked first.
// NPC_FOLDER: ask; NPC_BIG: its files are more than a card sends; NPC_NONE: nothing to ask
int np_sync_card_folder(Computer*);
// host: the folder takes no more writes, they stay in memory; for the rest of the session a
// folder card read again or put in goes the same way
void np_sync_card_keep(Computer*);
// host: a guest gone while others play: its slot is empty from the first record not heard
void np_sync_part(int peer);
// host: a guest's slot changed (-1 none, an observer): everyone has the machine again, each
// its slot with it; a player plays its new slot as a join does
void np_sync_role(int peer, int slot);
// A STATE as it came, opened (inflated); false: broken. Then read: its parts point into
// the message, which stays as long as they are used
bool np_sync_state_open(const std::vector<uint8_t>& wire, std::vector<uint8_t>* msg);
struct npSyncState {
	int frame = 0;
	int you = -1;			// the slot it gives this side, -1 none
	int nslots = 0;
	npSlotRule table[NP_SLOTS];
	const uint8_t* rec[NP_SLOTS] = {};	// each slot's record of the frame
	uint32_t recLen[NP_SLOTS] = {};
	const uint8_t* hold = nullptr;
	uint32_t holdLen = 0;
	unsigned ldc = 0;
	const uint8_t* head = nullptr;		// the next frame's first dots
	uint32_t headLen = 0;
	xSessionClock clock;
	int flash = 0, edge = 0, tape = 0;	// the tape's settings (NPT_*)
	int speed = 100;			// ...its speed, 95 to 105
	double frqMul = 0, turboStep = 0;
	int fdcFast = 0;
	std::string sig, hints;		// the machine: xm_signature() (its id first), xm_rom_hints()
	uint64_t print = 0;		// ...its fields: np_sync_print()
	int boot = 0;			// what a TR-DOS disk with no boot does: TDB_*
	const uint8_t* bootFile = nullptr;	// ...and its boot file, Hobeta
	uint32_t bootLen = 0;
	const uint8_t* szx = nullptr;	// the snapshot, for the window to put in first
	size_t szxLen = 0;
	bool drift = false;		// sent for this side's sums gone apart: its own machine told against it
	const uint8_t* held = nullptr;	// what this side's slot holds in the session (npt_hold), its
	uint32_t heldLen = 0;		// records to heldTo in (a guest's last ones may come after)
	int heldTo = 0;
	int card = 0;			// the Next's SD card: NPC_* (npcard.h)
	npcManifest cardMap;		// ...NPC_CARD: its parts, which came before it as serial
	uint32_t cardSerial = 0;
	uint32_t cardParts = 0;		// ...NPC_BIG: its non-empty parts, 0 an image file over the limit
	std::vector<npwExtra> extras;	// the named ones: npwExtra
	size_t size = 0;		// the message's bytes
};
// what the running machine's checksum is made of (np_print), under the emulation's lock
uint64_t np_sync_print();
// the TR-DOS boot settings changed: a host's go to its session, a STATE to all
void np_sync_boot();
bool np_sync_state_read(const std::vector<uint8_t>& msg, npSyncState*);
// a guest, before a STATE's machine goes in: the session's settings (the clock, the tape's,
// the disks')
bool np_sync_state_pre(Computer*, const npSyncState&);
// guest: a STATE's machine is in (np_szx_put, held): the session goes on from its frame end
bool np_sync_state_in(Computer*, int peer, const npSyncState&);
// the session over on this side (out of the lock)
void np_sync_end(Computer*);
// host: a game starts from here (a reset, another image): the guests' snow notices start again
void np_sync_again();
// host: the Next's card read ahead while hosting, so a guest's STATE finds it read (out of the
// lock; on again does nothing, off waits for the reader and forgets the card)
void np_sync_card_ahead(bool on);
// guest: the parts of the host's SD card a STATE of serial lacks (npc_guest_make): the host
// sends it the machine again with them
void np_sync_card_want(int peer, uint32_t serial, const std::vector<uint32_t>& parts);
// host: the card's parts the last STATE to each peer that took some went with: their bytes,
// the bytes of the STATE behind them, and which sending it was
struct npCardSent {
	uint64_t parts = 0;
	uint64_t after = 0;
	uint32_t serial = 0;
};
std::map<int, npCardSent> np_sync_card_sent();
// a guest's own settings a session put the host's in place of, for the config file: false
// with none kept (not a guest)
struct npOwnConf {
	int autostart = 0, rewind = 0, setNext = 0;
	int fast = 0, flash = 0, edge = 0;
	int speed = 100;		// the tape's
	int fdcFast = 0;
	int lba[2] = {0, 0};		// the IDE master's and slave's
	int gsReset = 0;		// General Sound reset with the machine
	int lock[3] = {};		// the lock switches: the SD card's, the divMMC's two
};
bool np_sync_own(npOwnConf*);
// between the emulation's cycles (held): true while the machine must wait for records
bool np_sync_wait(Computer*);
// host, each turn of the emulation's loop: a pause, autostart or fast loading holds the
// session (its guests wait), a STATE ends it
void np_sync_phase(Computer*);
int np_sync_held();			// host: holding, guest: held, as NPH_* (npwire.h); 0 not
bool np_sync_guest();			// this side is a guest in a session
// guest: Pause asks the host (on -1: the other way from how the session stands); nothing out
// of a session
void np_sync_guest_pause(int on);
// a guest's change to the machine is the host's: true there, and np_refused says so
bool np_sync_refuse();
extern std::function<void()> np_refused;
// tests: every final frame end's checksum and picture into this file, for the next session
void np_sync_log(const char* path);
// tests: a frame run again takes this many us more (a slower host), up to that frame end
// (0: all along)
void np_sync_test_cost(int us, int frames);
// tests: a guest changes a byte of its memory at that frame end (the host finds it and resyncs)
void np_sync_test_spoil(int frame);
// tests: a guest sends records far past the session for this many frame ends (the host lets it go)
void np_sync_test_far(int frames);
// tests: from this frame end every frame wants a medium write (one on a guess runs again once final)
void np_sync_test_writes(int frame);
// tests (--np-keys, ethread.cpp): the bench's key script pressed at the session's frame ends;
// it returns the frame end past its last key
int np_test_keys(const char* spec);
void np_test_keys_step(Computer*, int frame);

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
