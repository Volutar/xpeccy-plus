#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <random>
#include <string.h>
#include <vector>

#include "npsync.h"
#include "npwire.h"
#include "netplay.h"
#include "netplay_chan.h"
#include "xcore.h"
#include "pacing.h"
#include "framelate.h"
#include "../filer.h"
#include "autostart.h"
#include "press.h"
#include "tapetrap.h"
#include "rewind.h"
#include "fastload.h"
#include "xthread.h"
#include "../libxpeccy/filetypes/szx.h"
#include "../libxpeccy/xlog.h"
#include "../libxpeccy/basictype.h"
#include "../libxpeccy/trdosboot.h"
#include "../libxpeccy/xstate.h"
#include "../libxpeccy/video/video.h"
#include "../libxpeccy/xhash.h"
#include <zlib.h>

std::atomic<int> npOn(0);
std::function<void(Computer*, int, int)> np_frame_source;
int (*np_replay_frame)(Computer*) = NULL;
npBenchCfg np_bench_cfg = {0, 0, 0, 0, 1, 0, NULL, 0};

// the session: who drives what, and what the slots hold in the machine
static npSlotRule npTable[NP_SLOTS];
static npMach npM;
static npTrack npTr[NP_SLOTS];		// what each slot's records hold down (npe_known)
// host: the same on the records the machine has had, to the frame before the one it is at
// (npl_lag_to); a jump over frames (npl_jump_tracks) leaves theirs out
static npTrack npTrLag[NP_SLOTS];
static int npTrLagTo[NP_SLOTS];
static std::vector<std::pair<int, int>> npSkip;	// host: frame ends jumped over, first and last

static bool npe_skipped(int f) {
	for (const auto& r : npSkip)
		if ((f >= r.first) && (f <= r.second)) return true;
	return false;
}
static int npLocal = 0;			// the slot this side owns, -1 none (an observer)

// Each slot's input since the last frame end. Keys go into the record as they come, pads,
// buttons and moves once at the frame end; what went down and up within a frame is down for
// that frame and up in the next, or the machine would never see it.
typedef struct {
	keyEntry ent;
	int flags;			// NPK_RAW, NPK_GRAB as it went down: its release goes so
	int fresh;			// its press is in the record not taken yet
	int machine;			// the autostart's (np_in_machine), not the hands'
} npHeldKey;

typedef struct {
	npRec rec;			// keys, rows, NMI, in their order
	std::vector<npHeldKey> keys;	// down now: a release goes as its press went
	std::vector<npHeldKey> later;	// up in the frame they went down in: released next frame
	unsigned char rows[8];		// the Next's extended keys down now
	unsigned char rowsFresh[8], rowsLater[8];
	int nmi, nmiFresh, nmiLater;
	int joy[2], joySent[2], joyFresh[2];	// fresh: down since the last frame end
	int mbtn, mbtnSent, mbtnFresh;
	int dx, dy, wheel;
} npInSlot;

static std::mutex npInMx;
static npInSlot npIn[NP_SLOTS + 1];	// the last: an observer's input, taken and dropped
static int npInTo = 0;			// the slot np_in_* write to, under npInMx
static int npHandsOff = 0;		// this side's hands reach no slot (a host that points or observes)
static thread_local int npInMachine = 0;	// the autostart's keys on this thread: the slot's
static thread_local int npInKept = 0;	// np_in_keep()

// this side's input's slot: its own, or with none the last, dropped
static int np_in_own() {
	return (npLocal < 0) ? NP_SLOTS : npLocal;
}

// where this side's hands go: its slot, or the last with none
static int np_in_hands() {
	return npHandsOff ? NP_SLOTS : np_in_own();
}

// nothing held, nothing written (under npInMx)
static void np_in_clear(npInSlot& n) {
	npRec rec = n.rec;		// its buffer kept
	npr_clear(&rec);
	n = npInSlot{};
	n.rec = rec;
}

static void np_in_reset() {
	std::lock_guard<std::mutex> lk(npInMx);
	for (int i = 0; i <= NP_SLOTS; i++)
		np_in_clear(npIn[i]);
	npInTo = np_in_hands();
}

const npSlotRule* np_hands_rule() {
	static const npSlotRule all = {1, {NPJ_J1, NPJ_J2}, 1, 1};
	if (!np_active()) return &all;
	const int s = np_in_hands();
	return (s == NP_SLOTS) ? NULL : &npTable[s];
}

void np_in_machine(int on) {
	npInMachine = on;
}

void np_in_keep(int on) {
	npInKept = on;
}

static void np_in_slot(int slot) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInTo = slot;
}

// every slot reaches everything: keys, both joysticks, the mouse, the NMI
static void np_table_all(int n) {
	memset(npTable, 0, sizeof(npTable));
	for (int i = 0; i < n; i++) {
		npTable[i].keys = 1;
		npTable[i].joy[0] = NPJ_J1;
		npTable[i].joy[1] = NPJ_J2;
		npTable[i].mouse = 1;
		npTable[i].nmi = 1;
	}
}

void np_guards_on() {
	if (!np_sync_guest()) press_drop(conf.zx);	// pressed in the machine, not in a slot
	xspeed_modes_off();
	rewind_want(0);
	if (fastload_on) fprintf(stdout, "np: --bench-loops is off in a session\n");
	fastload_bench(0);
}

// no tape set in a session: its next tape is a file of this host's (under the lock)
static void np_host_off(Computer* comp) {
	comp->tape->inSet = 0;
	comp->tape->wantNext = 0;
}

void np_local_start(Computer* comp) {
	np_guards_on();
	np_table_all(1);
	npLocal = 0;
	np_in_reset();
	emu_lock();
	np_host_off(comp);
	x_keys_gone();
	np_mach_clear(comp, &npM);
	// the session's clock and seed: this host's, as the host of a session gives them
	xhost_session_start(comp, xhost_local_secs(), xhost_seed());
	xm_ghost_set(comp, 1);
	emu_unlock();
	npOn.store(1);
	xlog(XLG_INPUT, XLL_INFO, "netplay: a session of one, the input latched at the frame end");
}

// A key kept is down in the machine with no record to say so: the tracks are told, or a jump
// would find it missing there and press it once more (np_in_put_right). One that went down
// before the hold is in them already
static void np_keep_track(const npInSlot& n, const keyEntry* ent, int flags) {
	if ((npLocal < 0) || (npInTo != npLocal)) return;
	auto same = [&](const keyEntry* e, int f) {return ((f & NPK_RAW) == (flags & NPK_RAW)) && key_same(e, ent);};
	int more = 0;
	for (const npHeldKey& k : n.keys) more += same(&k.ent, k.flags);
	for (int i = 0; i < npTr[npLocal].keys; i++) more -= same(&npTr[npLocal].key[i], npTr[npLocal].flags[i]);
	if (more <= 0) return;
	static npRec r = {NULL, 0, 0};
	npr_clear(&r);
	npr_key(&r, ent, flags | NPK_DOWN);
	npt_feed(&npTr[npLocal], r.data, r.len);
	npt_feed(&npTrLag[npLocal], r.data, r.len);
}

static void np_key_event(const keyEntry* ent, int down, int raw, int grab) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[npInMachine ? np_in_own() : npInTo];
	int flags = (raw ? NPK_RAW : 0) | (grab ? NPK_GRAB : 0);
	if (down && npInKept) {
		n.keys.push_back({*ent, flags, 0, npInMachine});
		np_keep_track(n, ent, flags);
		return;
	}
	if (down) {
		// up and down again before the frame end: it stays down
		for (size_t i = 0; i < n.later.size(); i++) {
			if (((n.later[i].flags & NPK_RAW) != (flags & NPK_RAW)) || !key_same(&n.later[i].ent, ent)) continue;
			n.keys.push_back(n.later[i]);
			n.later.erase(n.later.begin() + i);
			return;
		}
		n.keys.push_back({*ent, flags, 1, npInMachine});
		npr_key(&n.rec, ent, flags | NPK_DOWN);
		return;
	}
	// typed by its symbol, pressed under another layout or with the grab other since:
	// let go of as it went down
	for (size_t i = 0; i < n.keys.size(); i++) {
		npHeldKey& k = n.keys[i];
		if (((k.flags & NPK_RAW) != (flags & NPK_RAW)) || !key_same(&k.ent, ent)) continue;
		if (k.fresh) n.later.push_back(k);
		else npr_key(&n.rec, &k.ent, k.flags);
		n.keys.erase(n.keys.begin() + i);
		return;
	}
	npr_key(&n.rec, ent, flags);
}

void np_in_key(const keyEntry* ent, int down, int grab) {
	np_key_event(ent, down, 0, grab);
}

void np_in_key_raw(const keyEntry* ent, int down) {
	np_key_event(ent, down, 1, 0);
}

void np_in_nxrow(int row, int col, int down) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[npInTo];
	row &= 7;
	unsigned char bit = 1 << (col & 7);
	if (down) {
		n.rows[row] |= bit;
		if (n.rowsLater[row] & bit) {		// up and down again before the frame end
			n.rowsLater[row] &= ~bit;
			return;
		}
		n.rowsFresh[row] |= bit;
	} else if (n.rows[row] & n.rowsFresh[row] & bit) {
		n.rows[row] &= ~bit;
		n.rowsLater[row] |= bit;
		return;
	} else {
		n.rows[row] &= ~bit;
	}
	npr_nxrow(&n.rec, row, col, down);
}

void np_in_joy(int which, int mask, int down) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[npInTo];
	which &= 1;
	if (down && npInKept && (npInTo == npLocal)) npM.joy[npLocal][which] |= mask & XJ_ALL;
	if (down) {
		n.joy[which] |= mask & XJ_ALL;
		n.joyFresh[which] |= mask & XJ_ALL;
	} else {
		n.joy[which] &= ~mask;
	}
}

void np_in_mouse_move(int dx, int dy) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[npInTo];
	n.dx += dx;
	n.dy += dy;
}

void np_in_mouse_btn(int bit, int down) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[npInTo];
	if (down) {
		n.mbtn |= bit;
		n.mbtnFresh |= bit;
	} else {
		n.mbtn &= ~bit;
	}
}

void np_in_mouse_wheel(int steps) {
	std::lock_guard<std::mutex> lk(npInMx);
	npIn[npInTo].wheel += steps;
}

void np_in_nmi(int down) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[npInTo];
	if (down) {
		n.nmi = 1;
		if (npInKept) {
			// (in the first alone, its record is still to come: the jump leaves it out)
			if ((npLocal >= 0) && (npInTo == npLocal) && !npTr[npLocal].nmi) npTr[npLocal].nmi = npTrLag[npLocal].nmi = 1;
			return;
		}
		if (n.nmiLater) {		// up and down again before the frame end
			n.nmiLater = 0;
			return;
		}
		n.nmiFresh = 1;
	} else if (n.nmi && n.nmiFresh) {
		n.nmi = 0;
		n.nmiLater = 1;
		return;
	} else {
		n.nmi = 0;
	}
	npr_nmi(&n.rec, down);
}

// the keys only, as kbdReleaseAll() outside a session: the pads' contacts and the mouse
// buttons are let go of by their own paths (syncJoy, x_mouse_release_all)
// hands: only theirs, the autostart's held on (under npInMx)
static void np_in_release(npInSlot& n, bool hands) {
	std::vector<npHeldKey> kept;
	for (const npHeldKey& k : n.keys) {
		if (hands && k.machine) kept.push_back(k);
		else if (k.fresh) n.later.push_back(k);
		else npr_key(&n.rec, &k.ent, k.flags);
	}
	n.keys.swap(kept);
	for (int r = 0; r < 8; r++) {
		for (int c = 0; c < 8; c++) {
			if (!(n.rows[r] & (1 << c))) continue;
			if (n.rowsFresh[r] & (1 << c)) n.rowsLater[r] |= (1 << c);
			else npr_nxrow(&n.rec, r, c, 0);
		}
		n.rows[r] = 0;
	}
}

void np_in_release_all() {
	std::lock_guard<std::mutex> lk(npInMx);
	np_in_release(npIn[npInTo], false);
}

// A STATE says what the slot holds in the session (on its records to then, and the record
// not taken yet on top): what the hands hold now and it does not goes down in that record,
// what it holds and they do not goes up. Pads and mouse buttons go as they stand at the next
// frame end where they differ. Returns how many things it put right.
static int np_in_put_right(int slot, const npTrack* held) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[slot];
	npTrack t = *held;
	npt_feed(&t, n.rec.data, n.rec.len);
	// down for the hands: held, or up in the frame it went down in (let go of next frame)
	std::vector<npHeldKey> hands = n.keys;
	hands.insert(hands.end(), n.later.begin(), n.later.end());
	auto same = [](const keyEntry* a, int fa, const keyEntry* b, int fb) {
		return ((fa & NPK_RAW) == (fb & NPK_RAW)) && key_same(a, b);
	};
	// one for one: a key the session has down twice (pressed again, its release lost
	// between) is let go of once more than the hands do
	int fixed = 0;
	std::vector<bool> met(hands.size(), false);
	for (int i = 0; i < t.keys; i++) {
		bool down = false;
		for (size_t h = 0; !down && (h < hands.size()); h++) {
			if (met[h] || !same(&hands[h].ent, hands[h].flags, &t.key[i], t.flags[i])) continue;
			met[h] = true;
			down = true;
		}
		if (down) continue;
		npr_key(&n.rec, &t.key[i], t.flags[i]);
		fixed++;
	}
	for (size_t h = 0; h < hands.size(); h++) {
		if (met[h]) continue;
		npr_key(&n.rec, &hands[h].ent, hands[h].flags | NPK_DOWN);
		fixed++;
	}
	for (int r = 0; r < 8; r++) {
		const unsigned char want = n.rows[r] | n.rowsLater[r];
		for (int c = 0; c < 8; c++) {
			const int bit = 1 << c;
			if ((want & bit) == (t.rows[r] & bit)) continue;
			npr_nxrow(&n.rec, r, c, (want & bit) ? 1 : 0);
			fixed++;
		}
	}
	const int nmi = (n.nmi || n.nmiLater) ? 1 : 0;
	if (nmi != t.nmi) {
		npr_nmi(&n.rec, nmi);
		fixed++;
	}
	for (int j = 0; j < 2; j++) {
		if (n.joySent[j] != t.joy[j]) fixed++;
		n.joySent[j] = t.joy[j];
	}
	if (n.mbtnSent != t.mbtn) fixed++;
	n.mbtnSent = t.mbtn;
	return fixed;
}

// a slot's record of the frame that has just ended, the states put in last
static void np_take(int slot, npRec* out) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[slot];
	npr_clear(out);
	npr_append(out, n.rec.data, n.rec.len);
	npr_clear(&n.rec);
	// what went up in the frame it went down in: up at the next one's start
	for (const npHeldKey& k : n.later)
		npr_key(&n.rec, &k.ent, k.flags);
	n.later.clear();
	for (npHeldKey& k : n.keys)
		k.fresh = 0;
	for (int r = 0; r < 8; r++) {
		for (int c = 0; c < 8; c++)
			if (n.rowsLater[r] & (1 << c)) npr_nxrow(&n.rec, r, c, 0);
		n.rowsLater[r] = n.rowsFresh[r] = 0;
	}
	if (n.nmiLater) npr_nmi(&n.rec, 0);
	n.nmiLater = n.nmiFresh = 0;
	// a contact or a button down since the last frame end is down in this frame
	for (int j = 0; j < 2; j++) {
		int st = n.joy[j] | n.joyFresh[j];
		n.joyFresh[j] = 0;
		if (st == n.joySent[j]) continue;
		npr_joy(out, j, st);
		n.joySent[j] = st;
	}
	int mb = n.mbtn | n.mbtnFresh;
	n.mbtnFresh = 0;
	if (n.dx || n.dy || n.wheel || (mb != n.mbtnSent)) {
		npr_mouse(out, n.dx, n.dy, mb, n.wheel);
		n.dx = n.dy = n.wheel = 0;
		n.mbtnSent = mb;
	}
}

static void npb_boundary(Computer*);
static void npl_boundary(Computer*);
static int npl_active();

void np_frame_end(Computer* comp) {
	if (!np_active()) return;
	xhost_session_frame_end(comp);		// where a machine replaced next goes on from
	if (np_bench_cfg.nslots > 0) {
		npb_boundary(comp);
		return;
	}
	if (npl_active()) {
		npl_boundary(comp);
		return;
	}
	static npRec local = {NULL, 0, 0};
	if (np_frame_source) np_frame_source(comp, -1, -1);
	np_take(npLocal, &local);
	const unsigned char* rec[NP_SLOTS] = {NULL};
	int len[NP_SLOTS] = {0};
	rec[npLocal] = local.data;
	len[npLocal] = local.len;
	if (local.len)
		xlog(XLG_INPUT, XLL_DEBUG, "netplay: frame %i, slot %i: %i bytes", comp->frmCount, npLocal, local.len);
	np_apply(comp, &npM, npTable, rec, len);
}

// --- The session engine ---
//
// Every side runs the machine on every slot's records, guessing one not in yet (the last
// input held) and running the frames again from a wrong guess. A frame on a guess writes no
// medium (x_media_spec); a frame end with every record known is final, the same on all sides.
// Where the records come from is the feed's: the bench's schedule, or the link.

#define NPE_RING	64		// frame ends kept: more than the latest a record comes
#define NPE_SUM_STEP	50		// a session sums every so many frame ends, its sides compare them

typedef struct {
	int frame;			// the frame end it is of, 0: none
	xState* st;
	npHold* hold;
	unsigned long long sum;		// np_checksum
	unsigned long long pic;		// the picture of the frame that ended there
	int ldcReads;			// flash loading's last look at the tape port (tapetrap.cpp)
	int frmCount;			// the machine's frames run (npl_parts_tell)
	std::vector<unsigned char> holdRec;	// the hold as bytes (portable)
	std::vector<unsigned char> head;	// the next frame's first dots, drawn already
} npeKept;

enum {NPE_NONE = 0, NPE_GUESSED, NPE_KNOWN};	// how a record went in

typedef struct {
	std::vector<unsigned char> rec[NP_SLOTS];
	unsigned char known[NP_SLOTS];
	unsigned char used[NP_SLOTS];	// NPE_*
} npeFrame;

static struct {
	int nslots;
	int portable;			// a rollback puts the input back from the hold's bytes
	void (*wait)(int f);		// the bench's feed: until every record to frame end f is known (NULL: a
					// write on a guess runs again once its records are in, nothing waits)
	int frame;			// the frame end the machine stands at: 1 the first
	int base;			// in[0] is of this frame
	std::deque<npeFrame> in;
	int knownTo[NP_SLOTS];		// every record of the slot to this frame is known
	int wrong;			// the first frame a wrong guess went into since the last settle
	int logged;			// final frame ends logged up to this
	int writeAt;			// the first frame that ran on a guess and wanted a write: run again once final
	int liveSpec;			// the frame running now runs on a guess
	unsigned wantedAt;		// x_media_wanted as it started
	npeKept ring[NPE_RING];
	FILE* log;
	unsigned long long hFrm;
	long long rollbacks, replayed, stalls, barriers, sums, sumNs, broken, evCount;
	long long seenRollbacks;	// npe_went_back: the rollbacks the sound was seeded after
	long long replayNs;		// the time the frames run again took
	int deepest;
	int barrierAt;			// the last frame end every record was waited for at
	int sumEvery;			// a checksum every so many frame ends, 0: none
	std::deque<std::pair<int, unsigned long long>> finalSums;	// the last final frame ends summed
	int picHash;			// the picture hashed at each keep: 1 the whole raster, 2 what is drawn of it
} npE;

static npeFrame& npe_in(int f) {
	while (f >= npE.base + (int)npE.in.size()) {
		npE.in.push_back(npeFrame{});		// nothing known, nothing used (NPE_NONE)
	}
	return npE.in[f - npE.base];
}

static int npe_min_known() {
	int m = npE.knownTo[0];
	for (int s = 1; s < npE.nslots; s++)
		if (npE.knownTo[s] < m) m = npE.knownTo[s];
	return m;
}

// The frame from frame end f on runs on known records only
static int npe_final(int f) {
	return f <= npe_min_known();
}

// Slot s's record of frame f is known now; they come in order. A wrong guess marks
// where the machine has to go back to
static void npe_known(int s, int f, const unsigned char* data, int len) {
	if (f != npE.knownTo[s] + 1) {
		npE.broken++;
		return;
	}
	npeFrame& fr = npe_in(f);
	fr.rec[s].assign(data, data + len);
	fr.known[s] = 1;
	npE.knownTo[s] = f;
	if (len && !npe_skipped(f)) npt_feed(&npTr[s], data, len);
	if ((fr.used[s] == NPE_GUESSED) && (len > 0) && (f < npE.wrong)) npE.wrong = f;
}

static void npe_barrier(int f) {
	npE.barriers++;
	npE.barrierAt = f;
}

static void npe_apply(Computer* comp, int f) {
	npeFrame& fr = npe_in(f);
	const unsigned char* rec[NP_SLOTS] = {NULL};
	int len[NP_SLOTS] = {0};
	for (int s = 0; s < npE.nslots; s++) {
		if (fr.known[s]) {
			rec[s] = fr.rec[s].data();
			len[s] = (int)fr.rec[s].size();
			fr.used[s] = NPE_KNOWN;
		} else {
			fr.used[s] = NPE_GUESSED;	// nothing new: the last known input held
		}
	}
	np_apply(comp, &npM, npTable, rec, len);
}

static const char* npl_log = NULL;	// every final frame end's checksum and picture (tests)

static void npe_keep(Computer* comp, int f) {
	// BASIC by letters is off here, but the marks of its pages are in the state: a STATE comes in
	// before the emulation's next cycle takes them off, and a rollback would bring them back
	btype_set(comp, 0);
	npeKept& k = npE.ring[f % NPE_RING];
	if (!k.st) {
		k.st = xstate_create();
		k.hold = new npHold;
	}
	if (!xstate_save_as_is(k.st, comp)) {
		npE.broken++;
		k.frame = 0;
		return;
	}
	np_hold_get(k.hold, comp, &npM);
	if (npE.portable) {
		static npRec r = {NULL, 0, 0};
		npr_clear(&r);
		npr_hold(&r, comp, &npM);
		k.holdRec.assign(r.data, r.data + r.len);
	}
	k.ldcReads = ldcReads;
	k.frmCount = comp->frmCount;
	// The instruction that ended the frame has drawn the next one's first dots into
	// scrimg; a load puts the ray back by its offset into scrimg as it is then (it may be
	// the other buffer by then), and the dots before it come from here, as xreplay does
	ptrdiff_t head = comp->vid->ray.ptr - scrimg;
	if ((head < 0) || (head > bufSize)) head = 0;
	k.head.assign(scrimg, scrimg + head);
	k.frame = f;
	k.sum = 0;
	k.pic = 0;
	if (npE.sumEvery && !(f % npE.sumEvery)) {
		auto t0 = std::chrono::steady_clock::now();
		k.sum = np_checksum(comp, &npM);
		npE.sumNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
		npE.sums++;
	}
	if (npE.picHash) {
		Video* vid = comp->vid;
		unsigned long long h = 0xcbf29ce484222325ULL;
		if (npE.picHash == 2) {
			// the rest is what the buffer held before: a guest's was blacked by its machine switch
			const int x1 = std::min(vid->drb.x, vid->vend.x), y1 = std::min(vid->drb.y, vid->vend.y);
			for (int y = vid->dlt.y; (x1 > vid->dlt.x) && (y < y1); y++)
				h = x_mix64(h, bufimg + y * bytesPerLine + vid->dlt.x * 8, (x1 - vid->dlt.x) * 8);
		} else {
			for (int y = 0; y < vid->full.y; y++)
				h = x_mix64(h, bufimg + y * bytesPerLine, vid->full.x * 8);
		}
		k.pic = h;
	}
}

// a kept frame end's hold back on the machine just loaded from it
static void npe_hold_back(Computer* comp, const npeKept& k, int f) {
	np_hold_put(k.hold, comp, &npM);
	if (npE.portable) {
		// the input let go and off where it was, then the bytes: they alone put it back
		// (the tape stays as put: it travels in the snapshot)
		np_mach_clear(comp, &npM);
		comp->mouse->xpos ^= 0x55;
		comp->mouse->ypos ^= 0x33;
		comp->nmiKey = 0;
		comp->nmiUp = 0;
		if (!np_hold_read(comp, &npM, k.holdRec.data(), (int)k.holdRec.size())) {
			npE.broken++;
			xlog(XLG_INPUT, XLL_WARN, "netplay: the hold of frame %i does not read back", f);
		}
	}
}

static int npe_load(Computer* comp, int f) {
	npeKept& k = npE.ring[f % NPE_RING];
	if (k.frame != f) return 0;
	int seed = comp->sndSeed;		// the sound devices' copy never saw the frames thrown away
	int ok = xstate_load(k.st, comp);
	comp->sndSeed = seed;
	if (ok) {
		npe_hold_back(comp, k, f);
		ldcReads = k.ldcReads;

		if (!k.head.empty() && (comp->vid->ray.ptr - scrimg >= (ptrdiff_t)k.head.size()))
			memcpy(scrimg, k.head.data(), k.head.size());
	}
	return ok;
}

// Back to frame end g and on to the frame end `to`, the records as known now; the frames
// on known records only make their writes. 1: there; 0: a frame on a guess wanted a write
// (*wait: the frame end it ran from), the machine past it of no use; -1: no state kept
static long long npe_test_cost_ns = 0;
static int npe_test_cost_to = INT_MAX;		// ...up to this frame end

static long long npe_now() {
	return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void np_sync_test_cost(int us, int frames) {
	npe_test_cost_ns = 1000LL * us;
	npe_test_cost_to = (frames > 0) ? frames : INT_MAX;
}

static int npe_replay(Computer* comp, int g, int to, int* wait) {
	if (!npe_load(comp, g)) {
		npE.broken++;
		return -1;
	}
	npE.rollbacks++;
	if (to - g > npE.deepest) npE.deepest = to - g;
	for (int f = g; f < to; f++) {
		npe_apply(comp, f);
		x_media_spec = !npe_final(f);
		unsigned w = x_media_wanted;
		long long t0 = npe_now();
		np_replay_frame(comp);
		if (npe_test_cost_ns && (f < npe_test_cost_to))		// tests: a slower host
			while (npe_now() - t0 < npe_test_cost_ns) {}
		npE.replayNs += npe_now() - t0;
		x_media_spec = 0;
		npE.replayed++;
		if (x_media_wanted != w) {
			if (npE.wait) {
				*wait = f;
				return 0;
			}
			if (f < npE.writeAt) npE.writeAt = f;
		}
		npe_keep(comp, f + 1);
	}
	return 1;
}

// The frame ends that are final now, into the log and the frames hash
static void npe_log_final() {
	int upto = npe_min_known() + 1;
	if (upto > npE.frame) upto = npE.frame;
	for (int c = npE.logged + 1; c <= upto; c++) {
		npeKept& k = npE.ring[c % NPE_RING];
		npE.logged = c;
		if (k.frame != c) {
			npE.broken++;
			continue;
		}
		if (npE.log) fprintf(npE.log, "%i %016llx %016llx\n", c, k.sum, k.pic);
		npE.hFrm = x_mix64(npE.hFrm, (const unsigned char*)&k.pic, 8);
		if (npE.sumEvery && !(c % NPE_SUM_STEP)) {		// sumEvery is 1 or NPE_SUM_STEP
			npE.finalSums.push_back({c, k.sum});
			if (npE.finalSums.size() > 16) npE.finalSums.pop_front();
		}
	}
	while ((npE.base < npE.logged - NPE_RING) && !npE.in.empty()) {
		npE.in.pop_front();
		npE.base++;
	}
}

// Back to where a wrong guess or a write on a guess sends the machine, and on to frame
// end cur again. A write on a guess runs again once every record of its frame is in (the
// bench's feed brings them at once)
static void npe_settle(Computer* comp, int wait, int cur) {
	for (;;) {
		if (wait >= 0) {
			npE.stalls++;
			if (npE.wait) {
				if (npe_min_known() < wait) npE.wait(wait);
				if (wait < npE.wrong) npE.wrong = wait;
			} else if (wait < npE.writeAt) {
				npE.writeAt = wait;
			}
			wait = -1;
		}
		if ((npE.writeAt != INT_MAX) && (npe_min_known() >= npE.writeAt)) {
			if (npE.writeAt < npE.wrong) npE.wrong = npE.writeAt;
			npE.writeAt = INT_MAX;
		}
		int rb = npE.wrong;
		if (rb > cur) return;
		npE.wrong = INT_MAX;
		if (npe_replay(comp, rb, cur, &wait) != 0) return;
	}
}

static void npe_start(Computer* comp, int nslots, int local, const char* log, int portable, void (*wait)(int)) {
	np_table_all(nslots);
	npLocal = local;
	np_in_reset();
	for (npeKept& k : npE.ring)
		k.frame = 0;
	npE.nslots = nslots;
	npE.portable = portable;
	npE.wait = wait;
	npE.frame = 0;
	npE.base = 1;
	npE.in.clear();
	for (int s = 0; s < NP_SLOTS; s++)
		npE.knownTo[s] = 0;
	memset(npTr, 0, sizeof(npTr));
	memset(npTrLag, 0, sizeof(npTrLag));
	memset(npTrLagTo, 0, sizeof(npTrLagTo));
	npSkip.clear();
	npE.wrong = INT_MAX;
	npE.logged = 0;
	npE.writeAt = INT_MAX;
	npE.finalSums.clear();
	npE.liveSpec = 0;
	npE.hFrm = 0xcbf29ce484222325ULL;
	npE.rollbacks = npE.replayed = npE.stalls = npE.barriers = npE.sums = npE.sumNs = npE.broken = npE.evCount = npE.replayNs = 0;
	npE.seenRollbacks = 0;
	npE.barrierAt = -1;
	npE.deepest = 0;
	npE.sumEvery = 1;
	npE.picHash = 1;
	npE.log = log ? fopen(log, "w") : NULL;
	np_host_off(comp);
	x_keys_gone();
	np_mach_clear(comp, &npM);
	xhost_session_start(comp, xhost_local_secs(), xhost_seed());
	npOn.store(1);
}

// A frame end: its number; *wait: the frame that has just ended ran on a guess and
// wanted a write, it runs again (-1: none)
static int npe_test_writes = 0;		// tests: from this frame end every frame wants a write

void np_sync_test_writes(int frame) {
	npe_test_writes = frame;
}

static int npe_frame_begin(int* wait) {
	int cur = ++npE.frame;
	if (npe_test_writes && (cur > npe_test_writes)) x_media_wanted += x_media_spec;
	*wait = (npE.liveSpec && (x_media_wanted != npE.wantedAt)) ? cur - 1 : -1;
	x_media_spec = 0;
	npE.liveSpec = 0;
	return cur;
}

// ...and once the feed has put in what it knows: the machine put right, kept, the
// frame's records applied, the next frame on a guess or not. kept: called as the
// frame end is kept, before its records
static void npe_frame_end(Computer* comp, int cur, int wait, void (*kept)(Computer*, int) = NULL) {
	npe_settle(comp, wait, cur);
	npe_keep(comp, cur);
	if (kept) kept(comp, cur);
	npe_apply(comp, cur);
	npE.liveSpec = !npe_final(cur);
	x_media_spec = npE.liveSpec;
	npE.wantedAt = x_media_wanted;
	npe_log_final();
}

// after a rollback: the sound copy and run-ahead go on from the machine as it is now
static void npe_went_back(Computer* comp) {
	if (npE.rollbacks == npE.seenRollbacks) return;
	npE.seenRollbacks = npE.rollbacks;
	comp->sndSeed = 1;
	x_input_bump();
}

// Every record in: the machine put right at the last frame end, the rest logged
static void npe_catch_up(Computer* comp) {
	if (npE.frame <= 0) return;
	int rb = npE.wrong;
	npE.wrong = INT_MAX;
	if (rb <= npE.frame) {
		int wait = -1;
		if ((rb == npE.frame) ? npe_load(comp, rb) : (npe_replay(comp, rb, npE.frame, &wait) > 0)) {
			npe_keep(comp, npE.frame);
			npe_apply(comp, npE.frame);
		} else {
			npE.broken++;
		}
	}
	npe_log_final();
}

static void npe_end() {
	x_media_spec = 0;
	if (npE.log) fclose(npE.log);
	npE.log = NULL;
	npOn.store(0);
	press_drop(conf.zx);
	xhost_session_end();
	np_in_reset();
	for (npeKept& k : npE.ring) {
		if (k.st) xstate_destroy(k.st);
		delete k.hold;
		k.st = NULL;
		k.hold = NULL;
		k.frame = 0;
	}
	npE.in.clear();
}

static int npl_hosting();
static void npl_changed();
static void npl_check_settled(const char* what);

static void npl_settle_host(Computer* comp);

void np_settle_host() {
	emu_lock();
	if (conf.zx) npl_settle_host(conf.zx);
	emu_unlock();
}

void np_change(int kind, const std::function<void()>& fn) {
	emu_lock();
	np_settle_host();
	fn();
	if (kind >= 0) np_event(kind);
	emu_unlock();
}

void np_event(int kind) {
	if (!np_active()) return;
	static const char* name[] = {"", "the machine replaced", "a medium changed", "the clock changed", "memory poked"};
	xlog(XLG_INPUT, XLL_INFO, "netplay: session event, %s", name[(kind >= 0) && (kind <= NPV_POKE) ? kind : 0]);
	if (npl_active() && !npl_hosting()) return;	// a guest's machine changes by the host's STATE only
	if (kind == NPV_STATE) xhost_session_replaced();
	if (npl_hosting()) {
		npl_check_settled(name[(kind >= 0) && (kind <= NPV_POKE) ? kind : 0]);
		npl_changed();
		return;
	}
	if (np_bench_cfg.nslots <= 0) return;
	npE.evCount++;
	if (npE.barrierAt != npE.frame) {	// it came at a frame end the bench did not wait at
		npE.broken++;
		xlog(XLG_INPUT, XLL_WARN, "netplay: a session event at frame %i, not a barrier", npE.frame);
	}
}

// --- The bench's peer (--bench-np) ---
//
// One process plays one side: every slot's records from one script, its own known at
// once, the others late by the seed's schedule. Autostart and session events wait for
// every record. Every side and the reference (nothing late) must log alike.

typedef struct {
	int frame;
	int arrive;			// the tick it is known at
	std::vector<unsigned char> rec;
} npbMade;

static struct {
	int tick;			// the link's time: one a frame end, and on through a stall
	std::deque<npbMade> q[NP_SLOTS];	// made, not known yet, in order
	int lastArrive[NP_SLOTS];
	int busyPrev;			// the autostart was busy at the last frame end
	std::vector<int> events;	// frames a session event comes at
} npB;

// how late slot s's record of frame f comes, as this side sees it
static int npb_late(int s, int f) {
	const npBenchCfg& c = np_bench_cfg;
	if (c.lateMax <= 0) return 0;
	unsigned long long r = x_splitmix64(((unsigned long long)c.seed << 32) ^ ((unsigned long long)c.local << 24) ^ ((unsigned long long)s << 20) ^ (unsigned)f);
	return c.lateMin + (int)(r % (unsigned)(c.lateMax - c.lateMin + 1));
}

// what has come in by tick now, slot by slot in order
static void npb_deliver(int now) {
	for (int s = 0; s < np_bench_cfg.nslots; s++) {
		std::deque<npbMade>& q = npB.q[s];
		while (!q.empty() && (q.front().arrive <= now)) {
			npe_known(s, q.front().frame, q.front().rec.data(), (int)q.front().rec.size());
			q.pop_front();
		}
	}
}

// everything made so far is in by now
static void npb_all_in(int now) {
	for (int s = 0; s < np_bench_cfg.nslots; s++) {
		for (npbMade& m : npB.q[s])
			if (m.arrive > now) m.arrive = now;
		if (npB.lastArrive[s] > now) npB.lastArrive[s] = now;
	}
}

// the link's time goes on until every record to frame end f is in
static void npb_wait(int f) {
	while (npe_min_known() < f) {
		npB.tick++;
		npb_deliver(npB.tick);
	}
}

static void npb_boundary(Computer* comp) {
	const npBenchCfg& c = np_bench_cfg;
	int wait;
	int cur = npe_frame_begin(&wait);
	npB.tick++;
	// every slot's record of this frame end, made as its side would
	static npRec made = {NULL, 0, 0};
	for (int s = 0; s < c.nslots; s++) {
		np_in_slot(s);
		if (np_frame_source) np_frame_source(comp, s, cur);
		np_take(s, &made);
		int at = (s == c.local) ? npB.tick : cur + npb_late(s, cur);
		if (at < npB.lastArrive[s]) at = npB.lastArrive[s];	// in order, as a stream brings them
		npB.lastArrive[s] = at;
		npB.q[s].push_back({cur, at, std::vector<unsigned char>(made.data, made.data + made.len)});
	}
	np_in_slot(0);		// the host's: what autostart types between frame ends
	// a barrier: the autostart reads the machine, a session event changes it outside the records
	int busy = autostart_busy();
	int barrier = busy || npB.busyPrev;
	npB.busyPrev = busy;
	for (int e : npB.events)
		if (e == cur) barrier = 1;
	if (barrier) {
		npe_barrier(cur);
		npb_all_in(npB.tick);
	}
	npb_deliver(npB.tick);
	npe_frame_end(comp, cur, wait);
	npe_went_back(comp);		// as a session's frame end does (npl_boundary)
}

void np_bench_start(Computer* comp, const std::vector<int>& events) {
	npBenchCfg& c = np_bench_cfg;
	npB.tick = 0;
	for (int s = 0; s < NP_SLOTS; s++) {
		npB.q[s].clear();
		npB.lastArrive[s] = 0;
	}
	npB.busyPrev = 1;	// the first frame end waits as a busy one would
	npB.events = events;
	npe_start(comp, c.nslots, c.local, c.log, c.portable, npb_wait);
}

int np_bench_frame() {
	return npE.frame;
}

// The link catches up: every record in, the machine put right, the last frame ends
// logged. The machine stands at the last frame end as the reference's does.
unsigned long long np_bench_finish(Computer* comp) {
	const npBenchCfg& c = np_bench_cfg;
	if (npE.frame > 0) {
		npb_all_in(npB.tick);
		npb_deliver(npB.tick);
		npe_catch_up(comp);
	}
	unsigned long long last = (npE.logged > 0) ? npE.ring[npE.logged % NPE_RING].sum : 0;
	fprintf(stdout, "np: slot %i of %i, late %i-%i, seed %u: %i frames, %lld rollbacks (%lld frames run again, deepest %i), %lld stalls, %lld barriers, %lld events, %lld broken\n",
		c.local, c.nslots, c.lateMin, c.lateMax, c.seed, npE.logged, npE.rollbacks, npE.replayed, npE.deepest, npE.stalls, npE.barriers, npE.evCount, npE.broken);
	fprintf(stdout, "np: checksum %016llx, %lld sums at %.1f us each\n", last, npE.sums,
		npE.sums ? npE.sumNs / 1000.0 / npE.sums : 0.0);
	unsigned long long h = npE.hFrm;
	npe_end();
	np_bench_cfg.nslots = 0;
	return h;
}

// --- A session over the link ---
//
// The slots' records go as datagrams (npwire.h): at every frame end each side sends each
// peer its slot's records the peer has not acknowledged, and how far it knows the
// others'. A guest's slot is empty until the frame it plays from; before that the guest
// is a replica, running only on the host's records. The host changes the machine from
// outside the records alone: then (and to let a guest in) the machine goes as a STATE at
// a frame end, kept before that frame end's records, with them beside it. What a guest
// pressed up to there and the host had not heard is lost; nothing before it is run again.

#define NPL_GUESS	8		// frames run on a guess at most
#define NPL_CATCH_NS	10000000LL	// a frame end runs a replica's frames this long at most
#define NPL_RESEND_NS	15000000LL	// waiting, the records go again this often
#define NPL_ALIVE_NS	200000000LL	// nothing sent this long: the emulation's thread stands (np_sync_alive)
#define NPL_HOLD_WAIT_NS	1000000000LL	// a hold waits for its frame end's records this long at most
#define NPL_LEAD_AVG	32		// a peer's lead is smoothed over about this many datagrams
#define NPL_SLOW_PPM	5000		// time sync: the side ahead runs at most this much slower
#define NPL_WAIT_AHEAD	3.0		// ...and waits a whole frame this many frames ahead
#define NPL_DELAY_DOWN_NS	5000000000LL	// a smaller delay steady this long: down a frame
#define NPL_OBS_LAG	3		// a side with no slot stays this many frames behind the records it has...
#define NPL_OBS_FAR	10		// ...this many behind, it runs frames at once back to the lag...
#define NPL_OBS_PPM	10000		// ...and between, its clock runs at most this much faster or slower
#define NPL_FAR_REC	(4 * NPL_GUESS)	// host: a guest's record this far past its frame end is none it made...
#define NPL_FAR_DROP	50		// ...and a guest sending such in this many datagrams is let go
#define NPL_FAR_HOST	6000		// guest: the host's records past this are taken when it is nearer
#define NPL_SUM_DROP	3		// host: a guest's sums apart this many times running: let go
#define NPL_STATE_MAX	(64u << 20)	// a STATE opened: its bytes at most
#define NPL_ASKS_NS	2000000000LL	// host: a guest's ask for parts waits for the other guests' this long at most

typedef struct {
	int slot = -1;			// the slot it plays, -1 none yet
	int admitted = 0;		// it has had the machine
	bool lists = false;		// host: its NPHF_LIST
	uint32_t frame = 0;		// where it last said it stands
	double lead = 0;		// this side's frame less its, as its datagrams come in (smoothed)
	int leads = 0;			// datagrams that went into it
	int itsLead = 0;		// its own lead over this side, 1/16 frames
	int itsAfford = NPL_GUESS;	// the frames it can run again in a frame's time
	int stateAt = 0;		// host: the frame end of the last STATE it was sent
	int sumFrame = 0;		// host: its last final frame end summed, not compared yet...
	unsigned long long sum = 0;	// ...and the sum
	int sumSeen = 0;		// host: compared to this frame end
	long long heard = 0;		// ns: its last datagram
	int gone = 0;			// found silent: its link is being ended
	int far = 0;			// host: its datagrams with records far past this side's frame
	int apart = 0;			// host: its sums apart from this side's, running
	npwOut out;			// what it has not acknowledged
	std::map<uint32_t, npcHash> card;	// host: the SD card's parts it holds, as the last STATE left them
	unsigned cardGen = 0;		// host: that card (SDCard.gen, 0 none)
	uint32_t cardSerial = 0;	// host: that STATE's card serial: a CARDWANT of an older one is late
	bool cardWant = false;		// host: it asked for parts, answered once its stream is through
	bool cardAnswer = false;	// host: the next STATE to it answers that
	int cardWants = -1;		// host: its asks answered in a row (-1: the next answers a list alone, not counted)
	uint32_t bareSerial = 0;	// host: the last list alone it was sent and has not asked about (0 none); a later STATE leaves it
	int bareAt = 0;			// host: that list's frame end
} nplPeer;

static struct {
	std::atomic<int> state;		// NPS_* (atomic: the window reads these four)
	std::atomic<int> host;			// this side hosts
	int hostPeer;			// a guest's link to the host
	int from[NP_SLOTS];		// the slot plays from this frame: its records before it are empty
	int fwdTo[NP_SLOTS];		// host: each slot's records passed on to the peers to this frame
	int askedPlay;			// a guest has asked to play
	std::map<int, nplPeer> peers;
	std::vector<int> stateFor;	// host: the peers a STATE goes to at the next frame end
	std::vector<int> stateLater;	// host: let in, their STATE after the card is read ahead (npl_later)
	long long laterSince;		// ...since
	long long askedSince;		// host: the first ask for parts not answered yet (ns, 0 none)
	int stateAll;			// host: ...every peer, the machine changed (np_event)
	std::atomic<int> stateWant;	// host: np_event from any thread, into stateAll at a frame end
	int again;			// host: an AGAIN goes behind the next STATE to all
	int release[NP_SLOTS];		// host: the slot's player is gone, what it held goes up...
	int releaseAt[NP_SLOTS];	// ...in its first record no one made from this frame (INT_MAX: the next frame end)
	int releasedAt[NP_SLOTS];	// ...and the frame end that record went to (-1 none)
	long long lastSend;
	long long waitUntil;		// time sync: no frame before this (a whole frame's wait)
	long long stallSince;		// ns: np_sync_wait has held the machine since, 0 not
	int settled;			// host: np_settle_host ran since the last frame end
	int holdTo;			// host: its records to here went into its machine as a hold began
	long long holdAsked;		// host: a hold wanted since, its frame end's records awaited (0: none)
	int waits;
	long long starved;		// the machine stopped for the others' records (each stop once): a stutter
	int starving;			// ...it stands so now
	int obsRefill;			// no slot: the frames in hand ran out, none until the lag is back
	int obsCatch;			// no slot: running frames at once, down to the lag
	double obsBehind;		// no slot: the frames in hand at a frame end (smoothed)
	long long caught;		// frames a replica ran at once (catching up), for the log
	double ahead;			// the last time sync's finding, frames
	int delay;			// D: this side's record of a frame end goes to frame end + D
	long long delayLow;		// since when a smaller D would have done, 0: not
	int afford;			// the frames this side can run again within 80 % of a frame
	double replayAvg, busyAvg;	// ns: a frame run again, a frame's work as it is shown
	long long replayNsSeen, replayedSeen;
	int keptFast, keptFlash, keptEdge;	// a guest's own tape settings, back when it ends
	int keptTape;			// ...NPT_*
	int keptSpeed;			// ...and its speed
	double keptFrq;			// ...its overclock
	double keptTurbo;		// ...the turbo switch's step
	int keptFdc;			// ...and Fast Disk Access
	int keptLba[2], keptDma[2];	// ...and its IDE drives' LBA and DMA (master, slave): a STATE sets the host's (DMA: no setting puts it back)
	int keptGsReset;		// ...General Sound's reset with the machine
	int keptLock[3];		// ...its cards' lock switches: the SD card's, the divMMC's two
	int kept;			// the above are kept (np_sync_state_pre), until np_sync_end
	std::atomic<int> holding;			// host: a phase of its own (NPH_*): the session holds, its machine runs alone
	std::atomic<int> held;			// guest: held by the host (NPH_*) until a STATE past heldAt
	int heldAt;			// ...the host's frame end as it began
	int stateIn;			// guest: the frame end of the last STATE in
	std::atomic<int> over;		// guest: it left: no more frames
	std::atomic<int> switching;	// guest: its machine switches for a STATE in hand: no frame until it is in
	int resyncs;			// host: the machines found apart (npl_compare); guest: STATEs past its first
	// from the netplay thread
	std::mutex mx;
	npSlotRule tableSeen[NP_SLOTS];	// the table as the window shows it
	npSlotRule tableWant[NP_SLOTS];	// host: the window's, for the next frame end...
	int tableNew;			// ...when set
	std::condition_variable cv;
	std::vector<std::pair<int, npwInput>> inbox;
	std::vector<std::pair<int, std::vector<uint8_t>>> ctl;	// PLAY, PLAYING
	std::vector<int> admit;		// host: peers let in, with their slots
	std::vector<int> admitSlot;
	std::vector<bool> admitLists;
	std::vector<int> part;		// host: peers gone while others play: their slots end
	std::vector<std::pair<int, int>> roles;	// host: peers given another slot (-1 none)
	int roleJump;			// host: a slot ended by a role: the STATE goes past its last record
	uint32_t cardSerial;		// host: the last STATE's card parts went as this
	std::map<int, npCardSent> cardSent;	// host: each peer's last STATE that took the card's parts (mx)
	std::function<void(int, const std::vector<uint8_t>&)> window;
} npL;


void np_sync_log(const char* path) {
	npl_log = path;
}

static int npl_active() {
	return npL.state != NPS_OFF;
}

static int npl_hosting() {
	return npL.host;
}

// the host's machine changed outside the records: it goes to every guest at the next frame end
static void npl_changed() {
	npL.stateWant.store(1);
}

// the next frame would run past the guesses allowed: a replica runs on known records only
static bool npl_must_wait() {
	// the host's machine goes to everyone at the next frame end, its barrier making up what
	// is not in: nothing to wait for (a guest held waits for that STATE, not the other way)
	if (npL.host && (npL.stateAll || npL.stateWant || !npL.stateFor.empty())) return false;
	int allowed = ((npL.state == NPS_CATCHING) || (npL.state == NPS_OBSERVING)) ? 0 : NPL_GUESS;
	return npE.frame + 1 - npe_min_known() > allowed;
}

void np_sync_install(std::function<void(int, const std::vector<uint8_t>&)> window) {
	{
		std::lock_guard<std::mutex> lk(npL.mx);
		npL.window = window;
	}
	npc_install();
	np_on_receive([](int peer, int chan, const uint8_t* data, size_t size) {
		if ((chan != NPW_CHAN) || !size) return;
		if (data[0] == NPW_INPUT) {
			npwInput in;
			if (!npw_input_read(data, size, &in)) return;
			std::lock_guard<std::mutex> lk(npL.mx);
			npL.inbox.push_back({peer, std::move(in)});
			npL.cv.notify_all();
			return;
		}
		std::vector<uint8_t> msg(data, data + size);
		if ((data[0] == NPW_PLAY) || (data[0] == NPW_PLAYING) || (data[0] == NPW_HOLD) || (data[0] == NPW_CARDWANT)) {
			std::lock_guard<std::mutex> lk(npL.mx);
			npL.ctl.push_back({peer, msg});
			npL.cv.notify_all();
			if (data[0] != NPW_HOLD) return;	// the window says it too
		}
		std::function<void(int, const std::vector<uint8_t>&)> fn;
		{
			std::lock_guard<std::mutex> lk(npL.mx);
			fn = npL.window;
		}
		if (fn) fn(peer, msg);
	});
}

bool np_sync_on() {
	return npL.state != NPS_OFF;
}

npSyncStatus np_sync_status() {
	npSyncStatus st;
	st.state = npL.state;
	if (st.state == NPS_OFF) return st;
	st.slot = npLocal;
	st.frame = npE.frame;
	st.guessed = npE.frame - npe_min_known();
	st.rollbacks = npE.rollbacks;
	st.replayed = npE.replayed;
	st.stalls = npE.stalls;
	st.starved = npL.starved;
	st.delay = npL.delay;
	st.ahead = npL.ahead;
	st.resyncs = npL.resyncs;
	return st;
}

static bool npl_send(int peer, const std::vector<uint8_t>& msg, bool reliable) {
	return np_send(peer, NPW_CHAN, msg.data(), msg.size(), reliable);
}

// every peer: the records it has not acknowledged, where this side stands, what it knows
static void npl_send_input() {
	npwInput head;
	head.frame = npE.frame;
	if (!npL.host && !npE.finalSums.empty()) {
		head.sumFrame = (uint32_t)npE.finalSums.back().first;
		head.sum = npE.finalSums.back().second;
	}
	for (int s = 0; s < npE.nslots; s++)
		if (s != npLocal) head.acks.push_back({s, (uint32_t)npE.knownTo[s]});
	for (auto& it : npL.peers) {
		if (!it.second.admitted) continue;
		head.lead = (int16_t)std::max(-32000.0, std::min(32000.0, it.second.lead * 16));
		head.afford = (uint8_t)npL.afford;
		std::vector<uint8_t> d = it.second.out.datagram(head);
		npl_send(it.first, d, false);
	}
	npL.lastSend = npe_now();
}

// Host: every record it knows past what it passed on, to each peer that does not play
// that slot - empty ones too, so a guest never makes up another's
static void npl_forward() {
	if (!npL.host) return;
	for (int s = 0; s < npE.nslots; s++) {
		if (s == npLocal) continue;		// its own go as they are made (npl_record)
		for (int g = std::max(npL.fwdTo[s] + 1, npE.base); g <= npE.knownTo[s]; g++) {
			const std::vector<uint8_t>& r = npe_in(g).rec[s];
			for (auto& it : npL.peers)
				if (it.second.admitted && (it.second.slot != s)) it.second.out.add(s, g, r.data(), r.size());
		}
		npL.fwdTo[s] = std::max(npL.fwdTo[s], npE.knownTo[s]);
	}
}

// Slot s's next record, which no one made: empty, or, the host's, past a player gone (from
// releaseAt), once, what it held let go of
static void npl_absent(int s) {
	static const unsigned char none = 0;
	const int g = npE.knownTo[s] + 1;
	// (not in a frame jumped over: no side runs it)
	if (npL.host && npL.release[s] && (g >= npL.releaseAt[s]) && !npe_skipped(g)) {
		npL.release[s] = 0;
		npL.releasedAt[s] = g;
		static npRec r = {NULL, 0, 0};
		npr_clear(&r);
		npt_release(&npTr[s], &r);
		if (r.len) {
			xlog(XLG_INPUT, XLL_INFO, "netplay: slot %i lets go of what it held at frame %i (%i keys, pads %03x %03x)", s, g, npTr[s].keys, npTr[s].joy[0], npTr[s].joy[1]);
			npe_known(s, g, r.data, r.len);
			return;
		}
	}
	npe_known(s, g, &none, 0);
}

// a slot's player is gone: what it held goes up at the next frame end
static void npl_release(int s) {
	npL.release[s] = 1;
	npL.releaseAt[s] = INT_MAX;
}

// A slot's records to frame f, empty where it does not play: the host's for every slot, a
// guest's for its own (the host passes the others on)
static void npl_fill_absent(int f) {
	for (int s = 0; s < npE.nslots; s++) {
		if (!npL.host && (s != npLocal)) continue;
		int to = std::min(f, npL.from[s] - 1);
		while (npE.knownTo[s] < to)
			npl_absent(s);
	}
	npl_forward();
}

static void npl_say_hold(int peer) {
	npwPut o;
	o.u8(NPW_HOLD);
	o.u8(npL.holding);
	o.u32(npE.frame);
	npl_send(peer, o.b, true);
}

// what the netplay thread has handed over: records, acknowledgements, PLAY and PLAYING
static void npl_take_inbox() {
	std::vector<std::pair<int, npwInput>> in;
	std::vector<std::pair<int, std::vector<uint8_t>>> ctl;
	std::vector<int> admit, admitSlot, part;
	std::vector<bool> admitLists;
	std::vector<std::pair<int, int>> roles;
	{
		std::lock_guard<std::mutex> lk(npL.mx);
		in.swap(npL.inbox);
		ctl.swap(npL.ctl);
		admit.swap(npL.admit);
		admitSlot.swap(npL.admitSlot);
		admitLists.swap(npL.admitLists);
		part.swap(npL.part);
		roles.swap(npL.roles);
	}
	// let in, then gone: one let in and gone at once leaves nothing behind
	for (size_t i = 0; i < admit.size(); i++) {
		nplPeer& p = npL.peers[admit[i]];
		p.slot = admitSlot[i];
		p.lists = admitLists[i];
		p.admitted = 0;
		p.out.clear();
		p.cardWants = -1;
		p.bareSerial = 0;
		if (npL.stateLater.empty()) npL.laterSince = npe_now();
		npL.stateLater.push_back(admit[i]);
		if (npL.holding) npl_say_hold(admit[i]);	// its STATE comes only once the hold ends
	}
	for (int id : part) {
		auto it = npL.peers.find(id);
		if (it == npL.peers.end()) continue;
		const int s = it->second.slot;
		if ((s >= 0) && (npL.from[s] != INT_MAX)) {
			// empty from the first record not heard, on every side (npl_forward)
			npL.from[s] = INT_MAX;
			npl_release(s);
			xlog(XLG_INPUT, XLL_INFO, "netplay: slot %i ends after frame %i (peer %i gone)", s, npE.knownTo[s], id);
		}
		npL.stateFor.erase(std::remove(npL.stateFor.begin(), npL.stateFor.end(), id), npL.stateFor.end());
		npL.stateLater.erase(std::remove(npL.stateLater.begin(), npL.stateLater.end(), id), npL.stateLater.end());
		npL.peers.erase(it);
	}
	for (auto& m : in) {
		auto it = npL.peers.find(m.first);
		if (it == npL.peers.end()) continue;
		nplPeer& p = it->second;
		p.frame = m.second.frame;
		p.heard = npe_now();
		// where it stood as it sent, against where this side stands now: its lead and this
		// side's differ by the time the datagrams take both ways
		double l = (double)npE.frame - (double)m.second.frame;
		p.lead = p.leads ? p.lead + (l - p.lead) / NPL_LEAD_AVG : l;
		p.leads++;
		p.itsLead = m.second.lead;
		p.itsAfford = m.second.afford;
		int sf = (int)m.second.sumFrame;
		if (npL.host && (sf > p.sumSeen) && (sf > p.stateAt) && (sf > p.sumFrame)) {
			p.sumFrame = sf;
			p.sum = m.second.sum;
		}
		for (auto& a : m.second.acks) {
			p.out.ack(a.first, a.second);
			// it has this side's record of the list's frame end, which only a STATE brings: nothing to ask
			if (npL.host && p.bareSerial && (a.first == npLocal) && ((long long)a.second >= p.bareAt)) p.bareSerial = 0;
		}
		// a guest speaks for its own slot only; the host for every slot but the guest's own.
		// A record far past this side's frame end is none a peer makes now: a guest's go no
		// further than its guesses and both delays, the host's are taken when nearer
		const long long far = (long long)npE.frame + (npL.host ? NPL_FAR_REC : NPL_FAR_HOST);
		bool farIn = false;
		for (const npwRecord& r : m.second.recs) {
			const bool its = npL.host ? (r.slot == p.slot) : (m.first == npL.hostPeer);
			if (!its || (r.slot < 0) || (r.slot >= npE.nslots) || (r.slot == npLocal)) continue;
			if ((long long)r.frame > far) {
				farIn = true;
				continue;
			}
			if ((int)r.frame != npE.knownTo[r.slot] + 1) continue;
			if (npL.host && ((int)r.frame < npL.from[r.slot])) continue;
			npe_known(r.slot, r.frame, r.rec.data(), (int)r.rec.size());
		}
		if (farIn && npL.host && !p.gone && (++p.far >= NPL_FAR_DROP)) {
			p.gone = 1;
			xlog(XLG_INPUT, XLL_WARN, "netplay: peer %i sends records far ahead of the session: let go", m.first);
			np_drop(m.first, "Input ran far ahead of the game");
		}
	}
	npl_forward();
	for (auto& m : ctl) {
		auto it = npL.peers.find(m.first);
		if (it == npL.peers.end()) continue;
		nplPeer& p = it->second;
		if ((m.second[0] == NPW_PLAY) && npL.host && (p.slot >= 0) && (npL.from[p.slot] == INT_MAX)) {
			// it plays from the first frame end not settled empty yet; what the last player of
			// the slot held goes up the frame before
			int g = std::max(npE.frame, npE.knownTo[p.slot]) + 1;
			if (npL.release[p.slot]) npL.releaseAt[p.slot] = g++;
			npL.from[p.slot] = g;
			npwPut o;
			o.u8(NPW_PLAYING);
			o.u32(g);
			npl_send(m.first, o.b, true);
			xlog(XLG_INPUT, XLL_INFO, "netplay: slot %i plays from frame %i", p.slot, g);
		} else if ((m.second[0] == NPW_PLAYING) && !npL.host && (npLocal >= 0) && (m.second.size() >= 5)) {
			npwGet g(m.second.data() + 1, m.second.size() - 1);
			const uint32_t at = g.u32();
			// a frame end past what this side keeps, or one a session of hours has not reached
			if ((at < (uint32_t)std::max(1, npE.base)) || (at > (uint32_t)npE.frame + NPL_FAR_HOST)) continue;
			const int from = (int)at;
			npL.from[npLocal] = from;
			// the frames already run from there: empty, as they went in
			for (int f = from; f <= npE.knownTo[npLocal]; f++)
				p.out.add(npLocal, f, NULL, 0);
			npL.state = NPS_PLAYING;
			xlog(XLG_INPUT, XLL_INFO, "netplay: this side plays from frame %i", from);
		} else if ((m.second[0] == NPW_CARDWANT) && npL.host && p.admitted) {
			// the parts it found lacking go again, with the machine
			npwGet g(m.second.data() + 1, m.second.size() - 1);
			const uint32_t serial = g.u32();
			uint32_t n = g.var();
			if (g.bad || (n > NPC_PARTS_MAX)) continue;
			// late, or one in flight; the ask of a list alone is answered whatever came since
			if (((serial != p.cardSerial) && (serial != p.bareSerial)) || p.cardWant) continue;
			p.bareSerial = 0;
			if (++p.cardWants > NPC_WANT_MAX) {
				xlog(XLG_INPUT, XLL_WARN, "netplay: peer %i asks for the SD card's parts over and over: let go", m.first);
				p.gone = 1;
				np_drop(m.first, "Kept asking for the SD card");
				continue;
			}
			for (uint32_t i = 0; (i < n) && !g.bad; i++) p.card.erase(g.var());
			p.cardWant = true;
			xlog(XLG_INPUT, XLL_INFO, "netplay: peer %i lacks %u parts of the SD card: the machine again", m.first, n);
		} else if ((m.second[0] == NPW_HOLD) && !npL.host && (m.first == npL.hostPeer) && (m.second.size() >= 6)) {
			npwGet g(m.second.data() + 1, m.second.size() - 1);
			int why = g.u8();
			int at = (int)g.u32();
			// the STATE it ends with may have come in first (the window takes that)
			if (at >= npL.stateIn) {
				npL.held = why;
				npL.heldAt = at;
				xlog(XLG_INPUT, XLL_INFO, "netplay: held by the host at frame %i (%i)", at, why);
			}
		}
	}
	// Another slot for a peer, or none: everyone gets the machine at a frame end, each its
	// slot with it. The slot it leaves is empty past its last record heard, and the STATE
	// goes no earlier than that, so no side has a record of it the others lack
	for (auto& r : roles) {
		auto it = npL.peers.find(r.first);
		if ((it == npL.peers.end()) || (it->second.slot == r.second)) continue;
		const int old = it->second.slot;
		if ((old >= 0) && (npL.from[old] != INT_MAX)) {
			npL.from[old] = INT_MAX;
			npl_release(old);
			npL.roleJump = std::max(npL.roleJump, npE.knownTo[old] + 1);
		}
		it->second.slot = r.second;
		if (it->second.admitted) npL.stateAll = 1;
		xlog(XLG_INPUT, XLL_INFO, "netplay: peer %i from slot %i to %i", r.first, old, r.second);
	}
	// an ask for parts is answered once what went to that peer before is through: one card at a time.
	// An answer is a STATE to everyone, so the asks of the others with a list are waited for a little
	bool asked = false, toAsk = false;
	for (auto& it : npL.peers) {
		const nplPeer& p = it.second;
		asked |= p.cardWant;
		toAsk |= p.admitted && !p.gone && p.bareSerial;
	}
	if (!asked) npL.askedSince = 0;
	else if (!npL.askedSince) npL.askedSince = npe_now();
	if (npL.host && asked && (!toAsk || (npe_now() - npL.askedSince >= NPL_ASKS_NS))) {
		const npStatus st = np_status();
		for (auto& it : npL.peers) {
			nplPeer& p = it.second;
			if (!p.cardWant || p.gone) continue;
			bool busy = false;
			for (const npPeerInfo& pi : st.peers) busy |= (pi.id == it.first) && (pi.queued >= NP_BACKLOG);
			if (busy) continue;
			p.cardWant = false;
			p.cardAnswer = true;
			if (std::find(npL.stateFor.begin(), npL.stateFor.end(), it.first) == npL.stateFor.end()) npL.stateFor.push_back(it.first);
		}
	}
}

static uint64_t npl_bits(double d) {
	uint64_t u;
	memcpy(&u, &d, 8);
	return u;
}

static double npl_double(uint64_t u) {
	double d;
	memcpy(&d, &u, 8);
	return d;
}

static int npl_tape_get() {
	return (conf.tape.autostart ? NPT_AUTO : 0) | (conf.tape.rewind ? NPT_REWIND : 0) | (conf.tape.setNext ? NPT_NEXT : 0);
}

static void npl_tape_set(Computer* comp, int t, int speed) {
	tape_set_speed(comp->tape, speed);
	conf.tape.autostart = (t & NPT_AUTO) ? 1 : 0;
	conf.tape.rewind = (t & NPT_REWIND) ? 1 : 0;
	conf.tape.setNext = (t & NPT_NEXT) ? 1 : 0;
}

// the slots of the session's table, as bytes: [keys][joy 1][joy 2][mouse][nmi]
static void npl_put_table(npwPut& o) {
	for (int s = 0; s < npE.nslots; s++) {
		o.u8(npTable[s].keys);
		o.u8(npTable[s].joy[0]);
		o.u8(npTable[s].joy[1]);
		o.u8(npTable[s].mouse);
		o.u8(npTable[s].nmi);
	}
}

// STATE: [frame 4][your slot, 255 none][slots][table]{[record]}[hold][ldcReads 4][head]
// [clock: secs 8, ns 8, done 8, seed 4, power 4][flash][edge][tape: NPT_*][its speed][overclock 8]
// [turbo step 8][fast disk access][the machine][its ROMs' names][np_print 8][TR-DOS's boot: TDB_*]
// [its file][szx][drift: 1, sent for its sums gone apart][held: known to 4][record]
// [the Next's SD card: npc_put][extras: npw_extras_put], byte strings as
// [len varint][bytes], doubles as their bits. On the wire all after the type is deflated: [size varint][deflated]
// (np_sync_state_open) - the picture so far and the tape and disks go whole
struct nplCard {
	int kind = NPC_NONE;
	npcManifest m;
	uint32_t parts = 0;		// NPC_BIG: its non-empty parts
	std::map<uint32_t, npcPart> z;	// parts deflated for this frame end's STATEs
};

static bool npl_state_make(Computer* comp, int cur, int you, bool drift, const nplCard& card, uint32_t serial, std::vector<uint8_t>* msg) {
	std::vector<unsigned char> szx;
	if (!np_szx_take(comp, &szx)) return false;
	npwPut o;
	o.u8(NPW_STATE);
	o.u32(cur);
	o.u8(you < 0 ? 255 : you);
	o.u8(npE.nslots);
	npl_put_table(o);
	npeFrame& fr = npe_in(cur);
	for (int s = 0; s < npE.nslots; s++) {
		o.var((uint32_t)fr.rec[s].size());
		o.bytes(fr.rec[s].data(), fr.rec[s].size());
	}
	static npRec hold = {NULL, 0, 0};
	npr_clear(&hold);
	npr_hold(&hold, comp, &npM);
	o.var(hold.len);
	o.bytes(hold.data, hold.len);
	o.u32(ldcReads);
	npeKept& k = npE.ring[cur % NPE_RING];
	o.var((uint32_t)k.head.size());
	o.bytes(k.head.data(), k.head.size());
	xSessionClock c;
	xhost_session_get(comp, &c);
	o.u64(c.secs);
	o.u64(c.ns);
	o.u64(c.done);
	o.u32(c.seed);
	o.u32(c.power);
	// as the machine has them: each is nothing with fast loading off (tape_flash), and a
	// guest's own fast loading is not the host's
	o.u8(tape_flash());
	o.u8(tape_edge());
	o.u8(npl_tape_get());
	o.u8(comp->tape->speed);
	o.u64(npl_bits(comp->frqMul));
	o.u64(npl_bits(comp->turboStep));
	o.u8((fdcFlag & FDC_FAST) ? 1 : 0);
	o.str(xm_signature());
	o.str(xm_rom_hints());
	o.u64(np_print(comp));
	const unsigned char* boot;
	int bootLen;
	o.u8(tdb_session_get(&boot, &bootLen));
	o.var(bootLen);
	o.bytes(boot, bootLen);
	o.var((uint32_t)szx.size());
	o.bytes(szx.data(), szx.size());
	o.u8(drift ? 1 : 0);
	// what the slot holds on the records the machine took to here (made up ones in, those
	// of frames jumped over out): the guest puts its input right against this
	static npRec held = {NULL, 0, 0};
	npr_clear(&held);
	if (you >= 0) npt_hold(&npTr[you], &held);
	o.u32((you >= 0) ? (uint32_t)npE.knownTo[you] : 0);
	o.var(held.len);
	o.bytes(held.data, held.len);
	npc_put(o, card.kind, card.m, serial, card.parts);
	npwExtra cyls = {"cyls", false, {}};
	for (int i = 0; i < 4; i++) {
		Floppy* flp = comp->dif->flp[i];
		cyls.data.push_back(flp->insert ? (uint8_t)flp_save_cyls(flp) : 0);
	}
	npw_extras_put(o, {cyls});
	uLong raw = (uLong)(o.b.size() - 1);
	uLongf zlen = compressBound(raw);
	std::vector<uint8_t> z(zlen);
	if (compress2(z.data(), &zlen, o.b.data() + 1, raw, 1) != Z_OK) return false;
	npwPut w;
	w.u8(NPW_STATE);
	w.var((uint32_t)raw);
	w.bytes(z.data(), zlen);
	*msg = std::move(w.b);
	return true;
}

// a folder the user put in as the Next's card, its files written as the machine writes; one
// that takes no writes, or no more (made read-only, or kept for a session), goes as any card
static bool npl_folder_writes(Computer* comp) {
	if (!comp || !comp->hw || (comp->hw->id != HW_ZXNEXT) || !comp->sdc) return false;
	const vFat* vf = comp->sdc->vfat;
	return vf && comp->sdc->image && !vf->own && !xm_next_own_in() && vf->writable && !vf->frozen;
}

// the host let its folder card go in this session: one read again or put in later goes too,
// kept at its STATE (npl_card_take)
static std::atomic<bool> npFolderSent{false};

int np_sync_card_folder(Computer* comp) {
	EmuLock lk;
	if (!np_sync_on()) npFolderSent = false;	// a yes with no session after it
	if (npFolderSent || !npl_folder_writes(comp)) return NPC_NONE;
	// files past what a card sends: NPC_BIG at its STATE. The volume adds its tables and
	// cluster ends to them (npc_host_manifest counts its 1 MB parts), so near the limit it
	// may be NPC_BIG there still
	const vFat* vf = comp->sdc->vfat;
	unsigned long long bytes = 0;
	for (int i = 0; i < vf->nodes; i++)
		if (!vf->node[i].isdir && !vf->node[i].dead) bytes += vf->node[i].size;
	return (bytes > (unsigned long long)NPC_PARTS_MAX * NPC_PART_BYTES) ? NPC_BIG : NPC_FOLDER;
}

void np_sync_card_keep(Computer* comp) {
	npFolderSent = true;
	if (!npl_folder_writes(comp)) return;
	emu_lock();
	vfat_read_only(comp->sdc->vfat, vfatWhyNetplay);	// what was written before goes in first
	emu_unlock();
	xlog(XLG_INPUT, XLL_INFO, "netplay: the SD card folder %s takes no more writes, to go to guests", comp->sdc->image);
}

// what a STATE does with the Next's card: NPC_NONE, NPC_FOLDER and NPC_BIG send none; NPC_CARD
// reads it (and may find it NPC_BIG yet)
static int npl_card_kind(Computer* comp) {
	if (!comp || !comp->hw || (comp->hw->id != HW_ZXNEXT)) return NPC_NONE;
	SDCard* sdc = comp->sdc;
	if (!sdc || !sdc->image || sdc_unread(sdc)) return NPC_NONE;
	if (npl_folder_writes(comp) && !npFolderSent) return NPC_FOLDER;
	// nothing to read (an image that did not open), or past the largest: no card, as its manifest finds
	if (!npc_host_card(sdc)) return NPC_NONE;
	if (sdc->file) {
		x_fseek(sdc->file, 0, SEEK_END);
		if ((unsigned long long)x_ftell(sdc->file) > NPC_IMAGE_MAX) return NPC_BIG;
	}
	return NPC_CARD;
}

// The host's card read ahead, from the hosting's start to its end: a part under the lock at a
// time, hashed and deflated outside it, so a STATE finds the card read and nothing holds the
// machine for seconds. A folder's files are read through once first, outside the lock, so the
// reads under it find them in the system's cache
static struct {
	xStdThread th;
	std::mutex mx;
	std::condition_variable cv;
	bool stop = false;
	bool on = false;
	std::atomic<bool> running{false};	// th started and not joined (read at frame ends)
} npW;

#define NPL_LATER_NS 15000000000LL	// a STATE waits for the card read ahead this long at most (a guest asks after 20 s)

static void npl_ahead_files(const vfHost& host, const std::vector<std::pair<std::string, unsigned>>& files) {
	const auto stop = []() {
		std::lock_guard<std::mutex> lk(npW.mx);
		return npW.stop;
	};
	for (const auto& f : files) {
		if (stop()) return;
		npc_file_ahead(host, f.first.c_str(), stop);
	}
}

static void npl_ahead_run() {
	SDCard* filesOf = nullptr;
	unsigned filesGen = 0;
	int parts = 0;			// a card's first read through: its parts so far, 0 none going
	long long start = 0, longest = 0, filesNs = 0;
	npcWarm w;
	for (;;) {
		{
			std::lock_guard<std::mutex> lk(npW.mx);
			if (npW.stop) return;
		}
		bool took = false, files = false, whole = false;
		vfHost host{};
		std::vector<std::pair<std::string, unsigned>> list;
		const long long t0 = npe_now();
		emu_lock();
		Computer* comp = conf.zx;		// the machine now: another profile makes another
		SDCard* sdc = (comp && (npl_card_kind(comp) == NPC_CARD)) ? comp->sdc : nullptr;
		if (sdc) {
			const bool first = !npc_host_warm(sdc);
			if (first && !parts && !start) start = t0;
			if (first && sdc->vfat && ((sdc != filesOf) || (sdc->gen != filesGen))) {
				filesOf = sdc;
				filesGen = sdc->gen;
				host = sdc->vfat->host;
				vfat_files(sdc->vfat, [](void* ctx, const char* path, unsigned size) {
					((std::vector<std::pair<std::string, unsigned>>*)ctx)->push_back({path, size});
				}, &list);
				// files of more than a guest is sent fill more parts than that: not read through
				unsigned long long bytes = 0;
				for (const auto& f : list) bytes += f.second;
				files = (bytes <= (unsigned long long)NPC_PARTS_MAX * NPC_PART_BYTES);
			}
			if (!files) {
				took = npc_warm_take(sdc, &w);
				whole = !took && npc_host_warm(sdc);
			}
		}
		emu_unlock();
		const long long held = npe_now() - t0;
		if (files) {
			npl_ahead_files(host, list);
			filesNs += npe_now() - t0;
			continue;
		}
		if (took) {
			npc_warm_make(&w);
			emu_lock();
			npc_warm_put(&w);
			emu_unlock();
			if (start) {
				longest = std::max(longest, held);
				parts++;
			}
			continue;
		}
		if (whole && start) {
			if (npc_host_big(sdc)) {
				xlog(XLG_INPUT, XLL_INFO, "netplay: the SD card holds more than %i MB, no guest gets it: read ahead no further (%i parts in %.1f s)",
					NPC_PARTS_MAX, parts, (npe_now() - start) / 1e9);
			} else {
				xlog(XLG_INPUT, XLL_INFO, "netplay: the SD card read ahead, %i parts in %.1f s (its files %.1f s), the machine held %lld ms at most",
					parts, (npe_now() - start) / 1e9, filesNs / 1e9, longest / 1000000);
			}
			parts = 0;
			start = longest = filesNs = 0;
		}
		// nothing to read: the machine's writes are read again a while after
		std::unique_lock<std::mutex> lk(npW.mx);
		npW.cv.wait_for(lk, std::chrono::milliseconds(500), [] {return npW.stop;});
	}
}

void np_sync_card_ahead(bool on) {
	if (on == npW.on) return;
	npW.on = on;
	if (on) {
		npW.stop = false;
		npW.th = xStdThread(npl_ahead_run);
		npW.running = true;
		return;
	}
	{
		std::lock_guard<std::mutex> lk(npW.mx);
		npW.stop = true;
	}
	npW.cv.notify_all();
	npW.running = false;
	if (npW.th.joinable()) npW.th.join();
	emu_lock();
	npc_host_forget();
	emu_unlock();
}

// host, at a frame end: the guests let in get their STATE once the card is read ahead (or the
// wait is too long, or there is nothing to read)
static void npl_later(Computer* comp) {
	if (npL.stateLater.empty()) return;
	const long long waited = npe_now() - npL.laterSince;
	if (npW.running && (npl_card_kind(comp) == NPC_CARD) && !npc_host_warm(comp->sdc) && (waited < NPL_LATER_NS)) return;
	if (waited > 50000000LL) xlog(XLG_INPUT, XLL_INFO, "netplay: a STATE waited %lld ms for the SD card read ahead", waited / 1000000);
	for (int id : npL.stateLater)
		if (std::find(npL.stateFor.begin(), npL.stateFor.end(), id) == npL.stateFor.end()) npL.stateFor.push_back(id);
	npL.stateLater.clear();
}

// the Next's card at a STATE's frame end: a program's own card or a host's image within the limits
static void npl_card_take(Computer* comp, nplCard* c) {
	if (npFolderSent) np_sync_card_keep(comp);
	c->kind = npl_card_kind(comp);
	if (c->kind != NPC_CARD) return;
	SDCard* sdc = comp->sdc;
	c->kind = NPC_NONE;
	const long long t0 = npe_now();
	if (npc_host_manifest(sdc, &c->m, &c->parts)) {
		c->kind = NPC_CARD;
	} else if (c->parts) {
		c->kind = NPC_BIG;
	}
	const long long ns = npe_now() - t0;
	if (ns > 50000000LL) xlog(XLG_INPUT, XLL_INFO, "netplay: the SD card read for a STATE in %lld ms", ns / 1000000);
}

// the parts a peer lacks, before its STATE, a head first; deflated once per frame end. *bytes: sent;
// *bare: none, it is to ask
static bool npl_card_send(Computer* comp, int peer, nplPeer& p, nplCard& card, uint32_t serial, uint64_t* bytes, bool* bare) {
	*bytes = 0;
	*bare = false;
	if (card.kind != NPC_CARD) return true;
	std::vector<uint32_t> send;
	for (const auto& pp : card.m.parts) {
		auto it = p.card.find(pp.first);
		if ((it == p.card.end()) || (it->second != pp.second)) send.push_back(pp.first);
	}
	// one let in has its first STATE with the card's list alone: it asks for what its own
	// cache and card lack (none of the guest's own leaves it). So has one in the session when
	// another card is in since its last: it stands till a STATE goes in either way
	if (!p.admitted || (p.lists && (p.cardGen != comp->sdc->gen) && (send.size() >= NPC_LIST_MIN))) {
		xlog(XLG_INPUT, XLL_INFO, "netplay: the SD card's list to peer %i, %i parts, none sent before it asks", peer, (int)card.m.parts.size());
		*bare = true;
		return true;
	}
	if (send.empty()) return true;
	const long long t0 = npe_now();
	std::vector<uint32_t> fresh;
	for (uint32_t part : send)
		if (!card.z.count(part)) fresh.push_back(part);
	std::vector<npcPart> z;
	if (!npc_host_parts(comp->sdc, fresh, &z)) return false;
	for (size_t i = 0; i < fresh.size(); i++) card.z[fresh[i]] = std::move(z[i]);
	uint64_t total = 0;
	for (uint32_t part : send) total += card.z[part]->size();
	npwPut h;
	npc_head_put(h, serial, (uint32_t)send.size(), (uint32_t)std::min<uint64_t>(total, 0xffffffffu));
	if (!npl_send(peer, h.b, true)) return false;
	for (uint32_t part : send) {
		npwPut o;
		npc_part_put(o, serial, part, *card.z[part]);
		if (!npl_send(peer, o.b, true)) return false;
	}
	*bytes = total;
	xlog(XLG_INPUT, XLL_INFO, "netplay: the SD card to peer %i: %i parts, %i KB (deflated in %lld ms)", peer, (int)send.size(),
		(int)(total >> 10), (npe_now() - t0) / 1000000);
	return true;
}

// a STATE's card serial: random, so a peer cannot name the next one another gets
static uint32_t npl_card_serial() {
	static std::mt19937 gen{std::random_device{}()};
	uint32_t s;
	do s = gen(); while (!s || (s == npL.cardSerial));
	npL.cardSerial = s;
	return s;
}

static void npl_again_send() {
	npL.again = 0;
	npwPut o;
	o.u8(NPW_AGAIN);
	for (auto& it : npL.peers)
		if (it.second.admitted && !it.second.gone) npl_send(it.first, o.b, true);
}

// host: a game starts from here. Told behind the STATE that brings it: before it, a guest
// would start over on the old one
void np_sync_again() {
	emu_lock();
	if (npL.host && (npL.state != NPS_OFF)) {
		if (npL.stateWant || npL.stateAll || npL.holding) npL.again = 1;
		else npl_again_send();
	}
	emu_unlock();
}

// the host, as a frame end's machine is kept: a STATE to whoever wants one
static void npl_after_keep(Computer* comp, int cur) {
	if (npL.stateFor.empty() && !npL.stateAll) return;
	nplCard card;
	npl_card_take(comp, &card);
	for (auto& it : npL.peers) {
		nplPeer& p = it.second;
		bool fresh = std::find(npL.stateFor.begin(), npL.stateFor.end(), it.first) != npL.stateFor.end();
		if (!fresh && !(npL.stateAll && p.admitted)) continue;
		// the card's parts it lacks first, on the same stream: they are in when the STATE is
		const uint32_t serial = npl_card_serial();
		uint64_t bytes = 0;
		bool bare = false;
		if (!npl_card_send(comp, it.first, p, card, serial, &bytes, &bare)) {
			xlog(XLG_INPUT, XLL_WARN, "netplay: the SD card does not go to peer %i: let go", it.first);
			p.gone = 1;
			np_drop(it.first, "Could not send them the SD card");
			continue;
		}
		std::vector<uint8_t> msg;
		if (!npl_state_make(comp, cur, p.slot, p.apart > 0, card, serial, &msg)) {
			xlog(XLG_INPUT, XLL_WARN, "netplay: the machine does not go into a snapshot");
			continue;
		}
		if (!npl_send(it.first, msg, true)) {
			xlog(XLG_INPUT, XLL_WARN, "netplay: the machine (%i KB) is too big to send: peer %i let go", (int)(msg.size() >> 10), it.first);
			p.gone = 1;
			np_drop(it.first, "The machine is too big to send");
			continue;
		}
		p.stateAt = cur;
		// from here on it hears this side's records; its own before it are lost. Those made
		// for frames past this one (the delay) go to it again
		p.admitted = 1;
		p.heard = npe_now();
		p.out.clear();
		for (int s = 0; s < npE.nslots; s++) {
			if (s == p.slot) continue;
			for (int g = cur + 1; g <= npE.knownTo[s]; g++)
				if ((s != npLocal) || (g >= npL.from[npLocal])) p.out.add(s, g, npe_in(g).rec[s].data(), npe_in(g).rec[s].size());
		}
		xlog(XLG_INPUT, XLL_INFO, "netplay: the machine at frame %i to peer %i (%i bytes)", cur, it.first, (int)msg.size());
		// what it holds of the card from now on, as its machine takes the same writes
		p.card.clear();
		for (const auto& pp : card.m.parts) p.card[pp.first] = pp.second;
		p.cardGen = (card.kind == NPC_CARD) ? comp->sdc->gen : 0;
		p.cardSerial = serial;
		p.cardWant = false;		// this STATE brings what it lacked
		if (!p.cardAnswer && (p.cardWants > 0)) p.cardWants = 0;		// a STATE for another reason ends a row of asks
		if (bare) {
			p.bareSerial = serial;
			p.bareAt = cur;
			p.cardWants = -1;
		}
		p.cardAnswer = false;
		if (bytes) {
			std::lock_guard<std::mutex> lk(npL.mx);
			npL.cardSent[it.first] = {bytes, msg.size(), serial};
		}
	}
	if (npL.again && npL.stateAll) npl_again_send();
	npL.stateFor.clear();
	npL.stateAll = 0;
	npL.roleJump = 0;
}

// every record to frame end cur known: what was not heard is made up (empty, or a gone
// player's release) and goes to every guest
static void npl_make_up(int cur) {
	for (int s = 0; s < npE.nslots; s++)
		while (npE.knownTo[s] < cur)
			npl_absent(s);
	npl_forward();
}

// Before a STATE or a hold: every record to frame end cur known
static void npl_barrier(int cur) {
	npl_make_up(cur);
	// the frames before it ran on guesses the records just made up need not match: none
	// of them is final, none logged
	if (npE.logged < cur - 1) npE.logged = cur - 1;
	npe_barrier(cur);
}

// A guest catching up: the host's frames run at once, as long as more than leave are known
static void npl_catch_up(Computer* comp, int leave) {
	long long t0 = npe_now();
	while (npe_now() - t0 < NPL_CATCH_NS) {
		npl_fill_absent(npE.frame + 1);
		if (npe_min_known() - npE.frame <= leave) break;
		np_replay_frame(comp);
		npL.caught++;
		int wait;
		int cur = npe_frame_begin(&wait);
		npl_fill_absent(cur);
		npe_frame_end(comp, cur, -1);
		npl_take_inbox();
	}
}

// Time sync: ahead of the slowest peer that plays (half of its lead less the peer's own), this
// side runs up to 0.5 % slower, and NPL_WAIT_AHEAD frames ahead it waits a frame.
static void npl_time_sync(Computer* comp) {
	if (npL.state == NPS_OBSERVING) {
		// no slot: no one waits for it. It keeps NPL_OBS_LAG frames in hand, so a record
		// a little late still finds a frame to show at every one; its clock steers there
		npL.obsBehind += (npe_min_known() - npE.frame - npL.obsBehind) / NPL_LEAD_AVG;
		npL.ahead = 0;
		double k = std::min(1.0, std::max(-1.0, (npL.obsBehind - NPL_OBS_LAG) / 2));
		pacing_np_scale(1.0 + k * NPL_OBS_PPM / 1e6);
		return;
	}
	double ahead = 0;
	int any = 0;
	for (auto& it : npL.peers) {
		nplPeer& p = it.second;
		if (!p.admitted || (p.leads < NPL_LEAD_AVG)) continue;
		if (npL.host ? ((p.slot < 0) || (npL.from[p.slot] == INT_MAX)) : (npL.state != NPS_PLAYING)) continue;
		double a = (p.lead - p.itsLead / 16.0) / 2;
		if (!any || (a > ahead)) ahead = a;
		any = 1;
	}
	npL.ahead = ahead;
	double slow = any ? std::min(1.0, std::max(0.0, (ahead - 0.25) / 2)) : 0;
	pacing_np_scale(1.0 - slow * NPL_SLOW_PPM / 1e6);
	if (any && (ahead >= NPL_WAIT_AHEAD) && (npe_now() >= npL.waitUntil)) {
		npL.waitUntil = npe_now() + comp->vid->nsPerFrame;
		npL.waits++;
		xlog(XLG_INPUT, XLL_DEBUG, "netplay: %.1f frames ahead, a frame's wait", ahead);
	}
}

// The delay D: this side's records reach each peer no later than it can run again in 80 % of
// a frame. Up at once; down a frame at a time after 5 s, and only on an empty record, so no
// press is lost or moved.
static void npl_delay(Computer* comp, int empty) {
	long long dNs = npE.replayNs - npL.replayNsSeen;
	long long dFr = npE.replayed - npL.replayedSeen;
	npL.replayNsSeen = npE.replayNs;
	npL.replayedSeen = npE.replayed;
	if (dFr > 0) {
		double one = (double)dNs / dFr;
		npL.replayAvg = (npL.replayAvg > 0) ? npL.replayAvg + (one - npL.replayAvg) / 16 : one;
	}
	double busy = (double)std::max(0LL, flate_last_busy() - dNs);
	npL.busyAvg = (npL.busyAvg > 0) ? npL.busyAvg + (busy - npL.busyAvg) / 16 : busy;
	double room = 0.8 * comp->vid->nsPerFrame - npL.busyAvg;
	npL.afford = (npL.replayAvg <= 0) ? NPL_GUESS : (int)std::max(0.0, std::min((double)NPL_GUESS, room / npL.replayAvg));
	int want = 0;
	for (auto& it : npL.peers) {
		nplPeer& p = it.second;
		if (!p.admitted || (p.leads < NPL_LEAD_AVG)) continue;
		if (npL.host ? ((p.slot < 0) || (npL.from[p.slot] == INT_MAX)) : (npL.state != NPS_PLAYING)) continue;
		if (std::fabs(p.lead - p.itsLead / 16.0) > 2) continue;		// not in step yet (the start): its lead says nothing
		int w = (int)std::ceil(p.itsLead / 16.0 - p.itsAfford);
		want = std::max(want, std::min(NPL_GUESS, w));
	}
	if (want > npL.delay) {
		npL.delay = want;
		npL.delayLow = 0;
		xlog(XLG_INPUT, XLL_DEBUG, "netplay: delay %i", npL.delay);
	} else if (want < npL.delay) {
		long long now = npe_now();
		if (!npL.delayLow) npL.delayLow = now;
		if (empty && (now - npL.delayLow >= NPL_DELAY_DOWN_NS)) {
			npL.delay--;
			xlog(XLG_INPUT, XLL_DEBUG, "netplay: delay %i", npL.delay);
		}
	} else {
		npL.delayLow = 0;
	}
}

// host: the lagging tracks on to frame end to, as far as the records are known - and not
// past a wrong guess: a record from there is taken once its frame runs again (or never, npl_as_is)
static void npl_lag_to(int to) {
	if (npE.wrong != INT_MAX) to = std::min(to, npE.wrong - 1);
	for (int s = 0; s < npE.nslots; s++) {
		const int upto = std::min(to, npE.knownTo[s]);
		for (int g = npTrLagTo[s] + 1; g <= upto; g++) {
			if ((g >= npE.base) && !npe_skipped(g)) {
				const std::vector<unsigned char>& r = npe_in(g).rec[s];
				if (!r.empty()) npt_feed(&npTrLag[s], r.data(), (int)r.size());
			}
			npTrLagTo[s] = g;
		}
	}
}

// host: npTr[s] made again from the lagging track and the known records past it, frames jumped over left out
static void npl_track_again(int s) {
	npTrack t = npTrLag[s];
	for (int g = std::max(npTrLagTo[s] + 1, npE.base); g <= npE.knownTo[s]; g++) {
		if (npe_skipped(g)) continue;
		const std::vector<unsigned char>& r = npe_in(g).rec[s];
		if (!r.empty()) npt_feed(&t, r.data(), (int)r.size());
	}
	npTr[s] = t;
}

// host: the machine goes from frame end cur to to, the records of the frames between never
// applied. Each slot holds what the machine had to cur - 1 and its records from to on (the
// host's own hands are put right against that once its record is in, npl_jump_hands). A gone
// player with no records from to on whose letting go falls in those frames lets go in the
// machine now, for the STATE to carry: a new player of the slot may play from to, with no
// frame before it for the record
static void npl_jump_tracks(Computer* comp, int cur, int to) {
	npl_lag_to(cur - 1);
	npSkip.erase(std::remove_if(npSkip.begin(), npSkip.end(),
		[](const std::pair<int, int>& r) {return r.second < npE.base;}), npSkip.end());
	npSkip.push_back({cur, to - 1});
	for (int s = 0; s < npE.nslots; s++) {
		if (npTrLagTo[s] == cur - 1) npTrLagTo[s] = to - 1;
		// (one whose records go on past to lets go after them, at knownTo + 1, as with no jump)
		const bool pending = npL.release[s] && (npL.releaseAt[s] < to) && (npE.knownTo[s] < to);
		if (pending) npL.release[s] = 0;
		if (pending || ((npL.releasedAt[s] >= cur) && (npL.releasedAt[s] < to))) {
			static npRec r = {NULL, 0, 0};
			npr_clear(&r);
			npt_release(&npTrLag[s], &r);
			if (r.len) {
				const unsigned char* rec[NP_SLOTS] = {NULL};
				int len[NP_SLOTS] = {0};
				rec[s] = r.data;
				len[s] = r.len;
				np_apply(comp, &npM, npTable, rec, len);
				npt_feed(&npTrLag[s], r.data, r.len);
				xlog(XLG_INPUT, XLL_INFO, "netplay: slot %i lets go of what it held in the machine, before the jump to frame %i", s, to);
			}
		}
		npl_track_again(s);
	}
}

// host: its own hands put right after a jump, as a guest's are after a STATE
static void npl_jump_hands(int cur, int to) {
	if (npLocal < 0) return;
	const int fixed = np_in_put_right(npLocal, &npTr[npLocal]);
	if (fixed) xlog(XLG_INPUT, XLL_INFO, "netplay: %i of this side's input put right over frames %i to %i, not run", fixed, cur, to - 1);
}

// this side's record, made at frame end cur, for frame end cur + D; the frames a rise of D
// skips over are empty; one a fall makes twice is the empty one dropped
static void npl_record(int cur, const npRec* made) {
	static const unsigned char none = 0;
	int to = cur + npL.delay;
	if ((npLocal < 0) || (npL.from[npLocal] > to) || (to <= npE.knownTo[npLocal])) return;
	for (int g = npE.knownTo[npLocal] + 1; g <= to; g++) {
		const unsigned char* d = (g == to) ? made->data : &none;
		int len = (g == to) ? made->len : 0;
		npe_known(npLocal, g, d, len);
		if (g < npL.from[npLocal]) continue;
		for (auto& it : npL.peers)
			if (it.second.admitted) it.second.out.add(npLocal, g, d, len);
	}
}

// Host: a guest's sum of a final frame end against this side's of it. Another means the
// machines went apart - input that should not be there, or state the records do not carry:
// the machine goes to everyone again (a STATE), and the log says where
static void npl_compare() {
	for (auto& it : npL.peers) {
		nplPeer& p = it.second;
		if (!p.sumFrame || (p.sumFrame > npE.logged)) continue;	// not final here yet
		int f = p.sumFrame;
		p.sumSeen = f;
		p.sumFrame = 0;
		if (f <= p.stateAt) continue;
		for (auto& s : npE.finalSums) {
			if (s.first != f) continue;
			if (s.second == p.sum) {
				p.apart = 0;
			} else if (++p.apart >= NPL_SUM_DROP) {
				// the machine sent again did not bring it back: it cannot keep up, or its sums lie
				xlog(XLG_INPUT, XLL_WARN, "netplay: peer %i apart %i times running: let go", it.first, p.apart);
				p.gone = 1;
				np_drop(it.first, "Their machine kept drifting from the host's");
			} else {
				npL.resyncs++;
				npL.stateAll = 1;
				xlog(XLG_INPUT, XLL_WARN, "netplay: frame end %i differs on peer %i (%s): the machine goes again", f, it.first, conf.macId.c_str());
			}
			break;
		}
	}
}

// tests (np_sync_test_spoil): one byte of a guest's memory changed at a frame end, as a
// machine gone apart would have it
static int npl_spoilAt = 0;

void np_sync_test_spoil(int frame) {
	npl_spoilAt = frame;
}

// tests (np_sync_test_far): a guest sends records far past the session, a frame end at a time
static int npl_farLeft = 0;

void np_sync_test_far(int frames) {
	npl_farLeft = frames;
}

static void npl_test_far(int cur) {
	if ((npl_farLeft <= 0) || npL.host || (npLocal < 0)) return;
	npl_farLeft--;
	static const uint8_t none = 0;
	npwOut far;
	for (int i = 0; i < 4; i++)
		far.add(npLocal, (uint32_t)cur + 100000u + i, &none, 0);
	npwInput head;
	head.frame = npE.frame;
	npl_send(npL.hostPeer, far.datagram(head), false);
}

static bool npl_table_take();

// The host's machine changed outside the records (np_event): it is the session's as it is
// now. A frame run again would lose the change, so late records and writes on a guess give way
static void npl_as_is(int wait) {
	const int from = std::min(std::min(npE.wrong, npE.writeAt), (wait >= 0) ? wait : INT_MAX);
	if (from != INT_MAX) xlog(XLG_INPUT, XLL_INFO, "netplay: the host's change stands: frames on a guess from %i are not run again", from);
	// late records for those frames are dropped, so no slot holds what the machine never took
	int dropped = 0;
	for (int g = std::max(from, npE.base); (from != INT_MAX) && (g <= npE.frame); g++) {
		npeFrame& fr = npe_in(g);
		for (int s = 0; s < npE.nslots; s++) {
			if (!fr.known[s] || (fr.used[s] != NPE_GUESSED) || fr.rec[s].empty()) continue;
			fr.rec[s].clear();
			dropped++;
		}
	}
	npE.wrong = INT_MAX;
	npE.writeAt = INT_MAX;
	if (dropped && npL.host) {
		for (int s = 0; s < npE.nslots; s++) npl_track_again(s);
		xlog(XLG_INPUT, XLL_INFO, "netplay: %i late records for frames on a guess from %i are not taken", dropped, from);
	}
}

// Between two frame ends: the frames that ran on a guess run again now where the records
// known say (made up first to the frame end the machine stands at, where makeUp), the writes
// they wanted made; the frame under way starts again from its frame end if the machine went back
static void npl_final_now(Computer* comp, bool makeUp) {
	if (npE.frame <= 0) return;
	const int wait = (npE.liveSpec && (x_media_wanted != npE.wantedAt)) ? npE.frame : -1;
	const long long rb = npE.rollbacks;
	if (makeUp && (npe_min_known() < npE.frame)) npl_barrier(npE.frame);
	npe_settle(comp, wait, npE.frame);
	if (npE.rollbacks != rb) {
		npe_apply(comp, npE.frame);
		npE.wantedAt = x_media_wanted;
		npe_went_back(comp);
	}
	npE.liveSpec = !npe_final(npE.frame);
	x_media_spec = npE.liveSpec;
}

// the host's machine as it is now is the session's: the next frame end sends it. Records
// made up here are a guest's no more than at any barrier: they too go with a STATE
static void npl_settle_host(Computer* comp) {
	if (!npl_hosting() || (npL.state == NPS_OFF) || npL.holding) return;
	npL.settled = 1;
	if (npL.stateWant) {
		// a change since the last frame end that settled nothing first: it stands (nothing runs
		// again over it), what is on a guess unwritten (npl_as_is); the rest is final now
		const int wait = (npE.liveSpec && (x_media_wanted != npE.wantedAt)) ? npE.frame : -1;
		if (npe_min_known() < npE.frame) npl_barrier(npE.frame);
		npl_as_is(wait);
		npE.liveSpec = 0;
		x_media_spec = 0;
		npE.wantedAt = x_media_wanted;
		return;
	}
	if (npe_min_known() < npE.frame) npl_changed();
	npl_final_now(comp, true);
}

// Every change of the host's from outside the records settles first (np_settle_host), since
// the last frame end: a change that did not is a site missed - the tests' logs say so
static void npl_check_settled(const char* what) {
	if (npL.settled || npL.holding || (npL.state == NPS_OFF)) return;
	xlog(XLG_INPUT, XLL_ERROR, "netplay: the host's change (%s) at frame %i did not settle first", what, npE.frame);
	if (npE.log) fprintf(npE.log, "# unsettled change at frame %i (%s)\n", npE.frame, what);
}

static void npl_boundary(Computer* comp) {
	int wait;
	int cur = npe_frame_begin(&wait);
	npL.settled = 0;		// a change from here on settles again
	npl_take_inbox();
	if (npL.host) npl_later(comp);
	const bool changed = npL.stateWant.exchange(0);
	if (changed) npL.stateAll = 1;	// once a frame end, for its jump and its barrier
	if (npl_spoilAt && !npL.host && (npL.state == NPS_PLAYING) && (cur >= npl_spoilAt)) {
		npl_spoilAt = 0;
		memWr(comp->mem, 0x5800 + 31, memRd(comp->mem, 0x5800 + 31) ^ 0x3f);
		xlog(XLG_INPUT, XLL_WARN, "netplay test: memory spoiled at frame %i", cur);
	}
	// this side's record of the frame: from the frame its slot plays from
	static npRec made = {NULL, 0, 0};
	if (np_frame_source) np_frame_source(comp, -1, cur);
	np_take(np_in_own(), &made);
	if (np_in_own() != NP_SLOTS) {		// hands that reach no slot: what they did goes
		static npRec gone = {NULL, 0, 0};
		np_take(NP_SLOTS, &gone);
	}
	npl_delay(comp, !made.len);
	if (npL.host && npl_table_take()) {	// the players' table: everyone's from this frame end
		xlog(XLG_INPUT, XLL_INFO, "netplay: the players' table changed at frame %i", cur);
		npL.stateAll = 1;
	}
	// a guest let in while others play: the machine goes to them too, the barrier making up
	// their records the host has not heard
	if (npL.host && !npL.stateFor.empty())
		for (auto& it : npL.peers)
			if (it.second.admitted && !it.second.gone) npL.stateAll = 1;
	int sent = (npLocal >= 0) ? npE.knownTo[npLocal] : 0;	// this side's records the others may have
	const bool barrier = npL.host && (!npL.stateFor.empty() || npL.stateAll);
	int jumpFrom = -1;
	if (barrier) {
		if (changed) {
			npl_as_is(wait);
		} else {
			// what came late for frames run on a guess is put right before the STATE; then
			// the records not heard are made up to here, and a write on a guess runs again
			npe_settle(comp, wait, cur);
			npl_make_up(cur);
			npe_settle(comp, -1, cur);
		}
		wait = -1;
	}
	if (npL.host && npL.stateAll && (std::max(sent + 2, npL.roleJump) > cur)) {
		// A STATE to all goes at a frame end no guest can have made final: one past the
		// first that needs a record of this side's it has not had. The machine as it is
		// now is that frame's end; the frames between are never run, nor their records
		jumpFrom = cur;
		const int to = std::max(sent + 2, npL.roleJump);
		npl_jump_tracks(comp, cur, to);
		npE.frame = cur = to;
	}
	if (npL.host) npl_lag_to(cur - 1);
	for (int s = 0; s < npE.nslots; s++)
		if (npL.release[s] && (npL.releaseAt[s] == INT_MAX)) npL.releaseAt[s] = cur;
	npl_record(cur, &made);
	if (jumpFrom >= 0) npl_jump_hands(jumpFrom, cur);
	// the host: a slot no one plays is empty as far ahead as its own records go (a guest
	// starts past what is known), so a guest has it in time
	npl_fill_absent(npL.host ? std::max(cur, npE.knownTo[npLocal]) : cur);
	if (barrier) npl_barrier(cur);
	npe_frame_end(comp, cur, wait, npl_after_keep);
	if (npL.state == NPS_OBSERVING) {
		// far behind (the join, a long hiccup): frames at once, back to the lag
		if (npe_min_known() - npE.frame > NPL_OBS_FAR) npL.obsCatch = 1;
		if (npL.obsCatch) {
			npl_catch_up(comp, NPL_OBS_LAG);
			if (npe_min_known() - npE.frame <= NPL_OBS_LAG) npL.obsCatch = 0;
		}
	}
	if (npL.state == NPS_CATCHING) {
		npl_catch_up(comp, 0);
		// caught up: where the host said it stood, or past it
		auto it = npL.peers.find(npL.hostPeer);
		if (!npL.askedPlay && (npLocal >= 0) && (it != npL.peers.end()) && (it->second.frame > 0) && ((int)it->second.frame <= npE.frame + 2)) {
			npL.askedPlay = 1;
			npwPut o;
			o.u8(NPW_PLAY);
			npl_send(npL.hostPeer, o.b, true);
		}
	}
	if (npL.host) npl_compare();
	npl_test_far(cur);
	npl_send_input();
	npl_time_sync(comp);
	if (npE.log && !(cur % 500))		// tests: how the session went so far (np_cmp skips the line)
		fprintf(npE.log, "# frame %i: %lld rollbacks, %lld frames run again, deepest %i, %lld stalls, %lld broken; ahead %.2f, %i waits, %lld caught up; delay %i, affords %i (%.0f us a frame again, %.0f us shown)\n",
			cur, npE.rollbacks, npE.replayed, npE.deepest, npE.stalls, npE.broken, npL.ahead, npL.waits, npL.caught,
			npL.delay, npL.afford, npL.replayAvg / 1000, npL.busyAvg / 1000);
	npe_went_back(comp);
	// no more frames this cycle when the next would run past the guesses allowed
	if (npl_must_wait()) conf.snd.fill = 0;
}

// Held for a peer's records, and nothing at all from it for seconds (its datagrams come
// every frame, or every 15 ms while it waits): it is gone - a crash, a cable. Its link is
// ended now, not when the link's own timeout says so, and the session with it. One that is
// only busy is waited for longer (np_peer_gone)
static bool npl_silent(long long since) {
	long long now = npe_now();
	if (now - since < NP_SILENT_NS) return false;
	bool any = false;
	for (auto& it : npL.peers) {
		nplPeer& p = it.second;
		if (!p.admitted || p.gone || !np_peer_gone(now - p.heard, np_link_quiet_ms(it.first))) continue;
		p.gone = 1;
		any = true;
		xlog(XLG_INPUT, XLL_WARN, "netplay: peer %i silent for %lld ms: gone", it.first, (now - p.heard) / 1000000);
		if (npL.host) np_drop(it.first, NP_WHY_SILENT, true);
		else {
			np_leave(NP_WHY_SILENT);
			npL.over = 1;		// no frame more: the host's records are gone with it
		}
	}
	return any;
}

// this side stands (held, paused, a phase of the host's): the others hear it still, and its
// silence rule runs
static void npl_keep_alive() {
	if (npe_now() - npL.lastSend >= NPL_RESEND_NS) npl_send_input();
}

void np_sync_idle() {
	if (npL.state == NPS_OFF) return;
	npl_take_inbox();
	npl_keep_alive();
}

void np_sync_alive() {
	if (!np_sync_on() || !emu_try_lock()) return;
	if ((npL.state != NPS_OFF) && (npe_now() - npL.lastSend >= NPL_ALIVE_NS)) np_sync_idle();
	emu_unlock();
}

bool np_sync_wait(Computer* comp) {
	if (npL.state == NPS_OFF) return false;
	npl_take_inbox();
	if (npL.holding) {		// a host holding runs its machine alone
		npl_keep_alive();
		return false;
	}
	if (npL.holdAsked) {		// ...about to: no frame past the one the hold starts at
		npl_keep_alive();
		conf.snd.need = 0;
		return true;
	}
	if (!npL.stallSince) npL.stallSince = npe_now();
	if (npL.over) {		// a guest that left: no frame until the session ends here
		conf.snd.need = 0;
		return true;
	}
	if (npL.switching) {	// a guest's new machine waits for the host's STATE
		conf.snd.need = 0;
		npl_keep_alive();
		return true;
	}
	if (npL.held) {		// a guest held by the host: no frame until its STATE
		// ...but a write on a guess whose records are in now is made
		if ((npE.writeAt != INT_MAX) && (npe_min_known() >= npE.writeAt)) npl_final_now(comp, false);
		conf.snd.need = 0;
		npl_keep_alive();
		npl_silent(npL.stallSince);
		return true;
	}
	npl_fill_absent(npE.frame + 1);		// the slots not playing yet, for the frame to come
	if (npL.state == NPS_OBSERVING) {
		// no slot: the frames in hand ran out - none until the lag is back, so the
		// picture goes on a frame at a time again rather than stop and go at every one
		const int behind = npe_min_known() - npE.frame;
		if (behind < 1) {
			if (!npL.obsRefill) npL.starved++;
			npL.obsRefill = 1;
		} else if (behind >= NPL_OBS_LAG) {
			npL.obsRefill = 0;
		}
	}
	const bool must = npl_must_wait();
	if (!must && !((npL.state == NPS_OBSERVING) && npL.obsRefill) && (npe_now() >= npL.waitUntil)) {
		npL.stallSince = 0;
		npL.starving = 0;
		return false;
	}
	if (must && (npL.state != NPS_OBSERVING) && !npL.starving) {
		npL.starving = 1;
		npL.starved++;
	}
	npl_silent(npL.stallSince);
	npl_keep_alive();
	conf.snd.need = 0;		// no sprint after the wait: the sound runs dry instead
	return true;
}

static void npl_reset() {
	{
		std::lock_guard<std::mutex> lk(npInMx);
		npHandsOff = 0;
	}
	npL.state = NPS_OFF;
	npL.host = 0;
	npL.hostPeer = -1;
	for (int s = 0; s < NP_SLOTS; s++) {
		npL.from[s] = INT_MAX;
		npL.fwdTo[s] = 0;
		npL.release[s] = 0;
		npL.releaseAt[s] = INT_MAX;
		npL.releasedAt[s] = -1;
	}
	npL.askedPlay = 0;
	npL.peers.clear();
	npL.stateFor.clear();
	npL.stateLater.clear();
	npL.stateAll = 0;
	npL.stateWant.store(0);
	npL.again = 0;
	npL.lastSend = 0;
	npL.waitUntil = 0;
	npL.stallSince = 0;
	npL.holdAsked = 0;
	npL.holdTo = 0;
	npL.waits = 0;
	npL.starved = 0;
	npL.starving = 0;
	npL.obsRefill = 0;
	npL.obsCatch = 0;
	npL.obsBehind = NPL_OBS_LAG;
	npL.caught = 0;
	npL.holding = 0;
	npL.held = 0;
	npL.heldAt = 0;
	npL.stateIn = 0;
	npL.over.store(0);
	npL.switching.store(0);
	npL.resyncs = 0;
	npL.ahead = 0;
	npL.delay = 0;
	npL.delayLow = 0;
	npL.afford = NPL_GUESS;
	npL.replayAvg = 0;
	npL.busyAvg = 0;
	npL.replayNsSeen = 0;
	npL.replayedSeen = 0;
	std::lock_guard<std::mutex> lk(npL.mx);
	npL.inbox.clear();
	npL.ctl.clear();
	npL.admit.clear();
	npL.admitSlot.clear();
	npL.admitLists.clear();
	npL.part.clear();
	npL.roles.clear();
	npL.roleJump = 0;
}

// the table as it stands, for the window
static void npl_table_seen() {
	std::lock_guard<std::mutex> lk(npL.mx);
	memcpy(npL.tableSeen, npTable, sizeof(npTable));
	npL.tableNew = 0;
}

// host: the window's table, if it changed one: true
static bool npl_table_take() {
	std::lock_guard<std::mutex> lk(npL.mx);
	if (!npL.tableNew) return false;
	memcpy(npTable, npL.tableWant, sizeof(npTable));
	npL.tableNew = 0;
	return true;
}

void np_sync_table(npSlotRule* out) {
	std::lock_guard<std::mutex> lk(npL.mx);
	memcpy(out, npL.tableSeen, sizeof(npL.tableSeen));
}

bool np_sync_mouse_mine() {
	const npSyncStatus st = np_sync_status();
	if (st.state == NPS_OFF) return true;
	const int slot = st.slot;
	if ((slot < 0) || npHandsOff) return false;
	std::lock_guard<std::mutex> lk(npL.mx);
	return npL.tableSeen[slot].mouse != 0;
}

void np_sync_set_rule(int slot, const npSlotRule& rule) {
	if ((slot < 0) || (slot >= NP_SLOTS)) return;
	std::lock_guard<std::mutex> lk(npL.mx);
	if (!npL.host || (npL.state == NPS_OFF)) return;
	npL.tableSeen[slot] = rule;
	memcpy(npL.tableWant, npL.tableSeen, sizeof(npL.tableSeen));
	npL.tableNew = 1;
}

// the engine on the link: frames on a guess hash and log nothing (np_sync_log for tests).
// The table: everyone reaches the keys and both joysticks (a 48K has one Kempston, a
// guest's pad Sinclair keys as often as not); the mouse is the host's
static void npl_engine(Computer* comp, int nslots, int local) {
	npe_start(comp, nslots, local, npl_log, 0, NULL);
	// every frame is drawn on every side: undrawn, the Next's picture state differs. The frames
	// a join catches up on do not ask fast_picture_frame()
	vid_still_end(comp->vid);
	comp->vid->stillOk = 0;
	for (int s = 1; s < NP_SLOTS; s++)
		npTable[s].mouse = 0;
	npl_table_seen();
	pause_del(PR_MENU | PR_FOCUS | PR_SAVES);	// the window's own: they stop no one in a session
	npE.sumEvery = npl_log ? 1 : NPE_SUM_STEP;
	npE.picHash = npl_log ? 2 : 0;
}

void np_sync_host_start(Computer* comp) {
	if (npL.state != NPS_OFF) return;
	np_guards_on();
	emu_lock();
	npl_reset();
	npl_engine(comp, NP_SLOTS, 0);
	tdb_session_own();
	npL.host = 1;
	npL.from[0] = 0;
	npL.state = NPS_HOST;
	xm_ghost_set(comp, 1);		// before the first STATE: Off in Netplay goes with it
	xm_snow_keep(comp);		// snow switched off for now is on again
	emu_unlock();
	xlog(XLG_INPUT, XLL_INFO, "netplay: hosting, the input latched at frame ends");
}

uint64_t np_sync_print() {
	EmuLock lk;
	return conf.zx ? np_print(conf.zx) : 0;
}

void np_sync_boot() {
	EmuLock lk;
	if (!npL.host || (npL.state == NPS_OFF) || !tdb_session_stale()) return;
	np_change(NPV_MEDIA, tdb_session_own);
}

void np_sync_admit(int peer, int slot, bool lists) {
	std::lock_guard<std::mutex> lk(npL.mx);
	npL.admit.push_back(peer);
	npL.admitSlot.push_back(slot);
	npL.admitLists.push_back(lists);
}

void np_sync_role(int peer, int slot) {
	std::lock_guard<std::mutex> lk(npL.mx);
	npL.roles.push_back({peer, slot});
	npL.cv.notify_all();
}

void np_sync_part(int peer) {
	std::lock_guard<std::mutex> lk(npL.mx);
	npL.part.push_back(peer);
	npL.cv.notify_all();
}

bool np_sync_state_read(const std::vector<uint8_t>& msg, npSyncState* st) {
	npwGet g(msg.data(), msg.size());
	if (g.u8() != NPW_STATE) return false;
	const uint32_t f = g.u32();
	const int you = g.u8();
	const int n = g.u8();
	// a frame end of a session hours long at most
	if ((n < 1) || (n > NP_SLOTS) || (f < 1) || (f > (1u << 30)) || ((you != 255) && (you >= n))) return false;
	st->frame = (int)f;
	st->you = (you == 255) ? -1 : you;		// none: an observer
	st->nslots = n;
	memset(st->table, 0, sizeof(st->table));
	for (int s = 0; s < n; s++) {
		st->table[s].keys = g.u8();
		st->table[s].joy[0] = g.u8();
		st->table[s].joy[1] = g.u8();
		st->table[s].mouse = g.u8();
		st->table[s].nmi = g.u8();
	}
	for (int s = 0; s < n; s++) {
		st->recLen[s] = g.var();
		st->rec[s] = g.bytes(st->recLen[s]);
	}
	st->holdLen = g.var();
	st->hold = g.bytes(st->holdLen);
	st->ldc = g.u32();
	st->headLen = g.var();
	st->head = g.bytes(st->headLen);
	st->clock.secs = (long long)g.u64();
	st->clock.ns = (long long)g.u64();
	st->clock.done = (long long)g.u64();
	st->clock.seed = g.u32();
	st->clock.power = g.u32();
	st->flash = g.u8();
	st->edge = g.u8();
	st->tape = g.u8();
	st->speed = g.u8();
	st->frqMul = npl_double(g.u64());
	st->turboStep = npl_double(g.u64());
	st->fdcFast = g.u8();
	st->sig = g.str();
	st->hints = g.str();
	st->print = g.u64();
	st->boot = g.u8();
	st->bootLen = g.var();
	st->bootFile = g.bytes(st->bootLen);
	st->szxLen = g.var();
	st->szx = g.bytes(st->szxLen);
	st->drift = g.u8() != 0;
	st->heldTo = (int)g.u32();
	st->heldLen = g.var();
	st->held = g.bytes(st->heldLen);
	if (!npc_get(g, &st->card, &st->cardMap, &st->cardSerial, &st->cardParts)) return false;
	if (!npw_extras_get(g, &st->extras)) return false;
	st->size = msg.size();
	// a clock some hundred times the board's at most, as a turbo step goes
	auto clock = [](double d) {return std::isfinite(d) && (d > 0) && (d <= 256);};
	return !g.bad && st->hold && st->szx && !g.n && (st->speed >= 95) && (st->speed <= 105) && clock(st->frqMul) && clock(st->turboStep);
}

bool np_sync_state_open(const std::vector<uint8_t>& wire, std::vector<uint8_t>* msg) {
	npwGet g(wire.data(), wire.size());
	if (g.u8() != NPW_STATE) return false;
	uint32_t raw = g.var();
	if (g.bad || !raw || (raw > NPL_STATE_MAX)) return false;
	msg->assign(1 + (size_t)raw, 0);
	(*msg)[0] = NPW_STATE;
	uLongf out = raw;
	return (uncompress(msg->data() + 1, &out, wire.data() + (wire.size() - g.n), (uLong)g.n) == Z_OK) && (out == raw);
}

// A guest's log names the parts its own machine differs from a STATE's in, at the same frmCount
#define NPL_PARTS_SAID	24		// parts named, the rest counted
#define NPL_PARTS_MAX	16384		// parts taken at most: a machine has a few hundred, a STATE may lie

struct nplParts {
	std::vector<std::pair<std::string, unsigned long long>> v;
	const char* skip = NULL;	// a part left out
	bool over = false;		// more than NPL_PARTS_MAX: the rest dropped
};

static void npl_part(void* user, const char* name, unsigned long long h) {
	nplParts* p = (nplParts*)user;
	if (p->skip && !strcmp(name, p->skip)) return;
	if (p->v.size() >= NPL_PARTS_MAX) {
		p->over = true;
		return;
	}
	p->v.push_back({name, h});
}

// the parts two walks differ in, into list: NPL_PARTS_SAID named, the rest counted; how many
static int npl_parts_differ(const nplParts& host, const nplParts& own, std::string* list) {
	std::map<std::string, unsigned long long> mine(own.v.begin(), own.v.end());
	int n = 0;
	auto say = [&](const std::string& name) {
		if (n++ < NPL_PARTS_SAID) *list += (list->empty() ? "" : ", ") + name;
	};
	for (auto& p : host.v) {
		auto it = mine.find(p.first);
		if (it == mine.end()) {
			say(p.first + " (the host's only)");
			continue;
		}
		if (it->second != p.second) say(p.first);
		mine.erase(it);
	}
	for (auto& p : mine)
		say(p.first + " (this side's only)");
	if (n > NPL_PARTS_SAID) *list += ", " + std::to_string(n - NPL_PARTS_SAID) + " more";
	return n;
}

// the engine's marks, records and table before the STATE (its kept machines outlive it)
static struct {
	bool on;
	int frame[NPE_RING];
	int frm[NPE_RING];
	int base;
	int minKnown;
	std::deque<npeFrame> in;
	npSlotRule table[NP_SLOTS];
} npl_own;

static void npl_parts_forget() {
	npl_own.on = false;
	npl_own.in.clear();
}

static void npl_parts_mark() {
	npl_own.on = true;
	for (int i = 0; i < NPE_RING; i++) {
		npl_own.frame[i] = npE.ring[i].st ? npE.ring[i].frame : 0;
		npl_own.frm[i] = npE.ring[i].frmCount;
	}
	npl_own.base = npE.base;
	npl_own.minKnown = npe_min_known();
	npl_own.in = npE.in;
	memcpy(npl_own.table, npTable, sizeof(npTable));
}

// a frame's records as they were, into the machine; the engine's marks left alone
static void npl_apply_as_was(Computer* comp, int g) {
	const unsigned char* rec[NP_SLOTS] = {NULL};
	int len[NP_SLOTS] = {0};
	if ((g >= npl_own.base) && (g < npl_own.base + (int)npl_own.in.size())) {
		npeFrame& fr = npl_own.in[g - npl_own.base];
		for (int s = 0; s < npE.nslots; s++) {
			if (!fr.known[s]) continue;		// the last known input held, as a guess is
			rec[s] = fr.rec[s].data();
			len[s] = (int)fr.rec[s].size();
		}
	}
	np_apply(comp, &npM, npl_own.table, rec, len);
}

// The host's machine just in at frame end f: this side's own, kept or run on as a rollback
// runs, set against it; the host's machine, hold and picture put back after
static void npl_parts_tell(Computer* comp, int f) {
	if (!npl_own.on) return;
	npl_own.on = false;
	const int want = comp->frmCount;
	int best = -1;
	for (int i = 0; i < NPE_RING; i++)
		if (npl_own.frame[i] && (npl_own.frm[i] <= want) && ((best < 0) || (npl_own.frm[i] > npl_own.frm[best]))) best = i;
	const char* no = NULL;
	if ((best < 0) || (want - npl_own.frm[best] > NPE_RING / 2) || ((npl_own.frm[best] < want) && !np_replay_frame))
		no = "no machine of this side's";
	else if (!xstate_safe_tape_aside(comp))
		no = "a disk command runs";		// its track and sector list are not in xState
	static xState* now = NULL;
	static npHold* nowHold = NULL;
	static std::vector<unsigned char> pic;
	if (!no && !now) {
		now = xstate_create();
		nowHold = new npHold;
	}
	if (!no && (!now || !xstate_save_as_is(now, comp))) no = "no memory";
	if (no) {
		npl_parts_forget();
		xlog(XLG_INPUT, XLL_INFO, "netplay: the host's machine at frame %i not set against this side's: %s", f, no);
		return;
	}
	nplParts host;
	np_checksum_parts(comp, &npM, npl_part, &host);
	const int seed = comp->sndSeed;
	const int ldc = ldcReads;
	const int spec = x_media_spec;
	const unsigned wanted = x_media_wanted;
	np_hold_get(nowHold, comp, &npM);
	vBufState bufs;
	vid_buf_get(&bufs);
	const size_t picSize = (size_t)std::max(bufSize, vid_raster_bytes(comp->vid));	// as frame_publish has it
	pic.resize(2 * picSize);
	memcpy(pic.data(), bufs.scr, picSize);
	memcpy(pic.data() + picSize, bufs.buf, picSize);
	npeKept& k = npE.ring[best];
	nplParts own;
	int g = npl_own.frame[best];
	const bool ok = xstate_load(k.st, comp);
	if (ok) {
		npe_hold_back(comp, k, npl_own.frame[best]);
		ldcReads = k.ldcReads;
		x_media_spec = 1;		// a write wanted on the way is none: the machine goes back
		for (; comp->frmCount < want; g++) {
			npl_apply_as_was(comp, g);
			np_replay_frame(comp);
		}
		np_checksum_parts(comp, &npM, npl_part, &own);
	}
	vid_buf_set(&bufs);
	memcpy(bufs.scr, pic.data(), picSize);
	memcpy(bufs.buf, pic.data() + picSize, picSize);
	if (!xstate_load(now, comp)) {		// the ray by its offset into scrimg, as it now is
		npE.broken++;
		xlog(XLG_INPUT, XLL_WARN, "netplay: the host's machine at frame %i does not load back", f);
	}
	np_hold_put(nowHold, comp, &npM);
	comp->sndSeed = seed;
	ldcReads = ldc;
	x_media_spec = spec;
	x_media_wanted = wanted;
	npl_parts_forget();
	if (!ok) return;
	std::string list;
	const int n = npl_parts_differ(host, own, &list);
	// final as npe_log_final counts it
	const char* guess = (g - 1 > npl_own.minKnown) ? ", on a guess" : "";
	if (!n) {
		xlog(XLG_INPUT, XLL_INFO, "netplay: this side's machine (frame %i%s) is the host's at frame %i, part by part", g, guess, f);
	} else {
		xlog(XLG_INPUT, XLL_WARN, "netplay: this side's machine (frame %i%s) differs from the host's at frame %i in %s", g, guess, f, list.c_str());
	}
}

// A guest, the STATE just in: its records against the machine's, field by field as the sum
// takes them. A field that differs the load did not take; npl_parts_tell cannot see it, as
// both its sides are this machine
static void npl_untaken(Computer* comp, const npSyncState& st) {
	if (!st.szx || !st.szxLen) return;
	nplParts host, own;
	host.skip = own.skip = "ZIFI.clk";	// read, not kept: the load puts its offset back to a few ns (ext_zifi)
	np_ext_parts(comp, st.szx, st.szxLen, npl_part, &host);
	if (host.over) {
		xlog(XLG_INPUT, XLL_WARN, "netplay: the host's machine at frame %i has more parts than a machine", st.frame);
		return;
	}
	np_ext_parts(comp, NULL, 0, npl_part, &own);
	std::string list;
	if (!npl_parts_differ(host, own, &list)) return;
	xlog(XLG_INPUT, XLL_WARN, "netplay: the host's machine at frame %i not taken here in %s", st.frame, list.c_str());
}

// A guest, before a STATE's machine goes in: the session's settings in place of its own
// (kept for the session's end). The clock first: a change after the load would drop the
// debt the snapshot carries
void np_sync_state_settle(Computer* comp, int you) {
	if (npL.host || (npL.state == NPS_OFF)) return;
	// the records that came before the STATE - but for a STATE that moves this side to
	// another slot, after which the host's records are of the new one
	if (you == npLocal) npl_take_inbox();
	npl_final_now(comp, false);
}

void np_sync_switching() {
	if (!np_sync_guest()) return;
	npL.switching.store(1);
	press_drop(conf.zx);
}

bool np_sync_state_pre(Computer* comp, const npSyncState& st) {
	// what this side kept, while still in (not across a machine switch: those are the old one's)
	npl_parts_forget();
	if (st.drift && (npL.state != NPS_OFF) && !npL.switching.load() && (st.you == npLocal)) npl_parts_mark();
	if (npL.state != NPS_OFF) {
		// what is still on a guess goes with the machine the STATE replaces (its writes made
		// in np_sync_state_settle where the records allowed): nothing of it runs again
		npE.wrong = INT_MAX;
		npE.writeAt = INT_MAX;
		npE.liveSpec = 0;
		x_media_spec = 0;
	}
	if ((npL.state == NPS_OFF) && !npL.kept) {
		npL.keptTape = npl_tape_get();
		npL.keptSpeed = comp->tape->speed;
		npL.keptFrq = comp->frqMul;
		npL.keptTurbo = comp->turboStep;
		npL.keptFast = conf.tape.fast;
		npL.keptFlash = conf.tape.flash;
		npL.keptEdge = conf.tape.edge;
		npL.keptFdc = fdcFlag & FDC_FAST;
		npL.keptGsReset = comp->gs->reset;
		ATADev* ata[2] = {comp->ide->master, comp->ide->slave};
		for (int i = 0; i < 2; i++) {
			npL.keptLba[i] = ata[i]->hasLBA;
			npL.keptDma[i] = ata[i]->hasDMA;
		}
		for (int i = 0; i < 4; i++) flp_own_keep(comp->dif->flp[i]);
		npL.keptLock[0] = xm_next_user_lock();	// not that of a card in for the user's
		for (int i = 0; i < 2; i++) npL.keptLock[i + 1] = comp->div->card[i]->lock;
		// the host's lock comes with its STATE, the cards stay this side's
		comp->sdc->sealed = npL.keptLock[0];
		for (int i = 0; i < 2; i++) comp->div->card[i]->sealed = npL.keptLock[i + 1];
		npL.kept = 1;
	}
	npl_tape_set(comp, st.tape, st.speed);
	tdb_session_set(st.boot, st.bootFile, (int)std::min<uint32_t>(st.bootLen, INT_MAX));
	compSetTurbo(comp, st.frqMul);
	comp->turboStep = st.turboStep;
	setFlagBit(st.fdcFast, &fdcFlag, FDC_FAST);
	return true;
}

// A guest that plays, after a STATE: its slot's track is the host's to heldTo and its own
// records after; its hands are set against that
static void npl_put_right(const npSyncState& st) {
	npTrack t;
	memset(&t, 0, sizeof(t));
	npt_feed(&t, st.held, (int)st.heldLen);
	// heldTo from the wire: records before the STATE's frame end never count, and + 1 must not wrap
	const int heldTo = std::min(std::max(st.heldTo, st.frame - 1), npE.knownTo[npLocal]);
	for (int g = std::max(heldTo + 1, npE.base); g <= npE.knownTo[npLocal]; g++) {
		const std::vector<unsigned char>& r = npe_in(g).rec[npLocal];
		if (!r.empty()) npt_feed(&t, r.data(), (int)r.size());
	}
	npTr[npLocal] = t;
	const int fixed = np_in_put_right(npLocal, &t);
	if (fixed) xlog(XLG_INPUT, XLL_INFO, "netplay: %i of this side's input put right after the STATE at frame %i", fixed, st.frame);
}

bool np_sync_state_in(Computer* comp, int peer, const npSyncState& st) {
	const int f = st.frame, you = st.you, n = st.nslots;
	bool fresh = (npL.state == NPS_OFF);
	// a STATE past this side's frame end or behind it (a big one comes in slowly), but not
	// before the records this side still holds
	if (!fresh && (f < npE.base)) return false;
	// the host gave this side another slot, or none: its own records of the old one past
	// the STATE are dropped (the host has none there), it plays the new one as a join does
	const int dropped = (!fresh && (you != npLocal)) ? npLocal : -1;
	if (!fresh && (you != npLocal)) {
		press_drop(comp);
		npLocal = you;
		np_in_reset();
		if (you >= 0) npL.from[you] = INT_MAX;
		npL.askedPlay = 0;
		npL.state = (you < 0) ? NPS_OBSERVING : NPS_CATCHING;
		{
			// a PLAYING still waiting came before the STATE: it was for the old slot
			std::lock_guard<std::mutex> lk(npL.mx);
			npL.ctl.erase(std::remove_if(npL.ctl.begin(), npL.ctl.end(),
				[](const std::pair<int, std::vector<uint8_t>>& m) {return m.second[0] == NPW_PLAYING;}), npL.ctl.end());
		}
		auto hp = npL.peers.find(npL.hostPeer);
		if (hp != npL.peers.end()) hp->second.out.clear();
		xlog(XLG_INPUT, XLL_INFO, "netplay: the host gives this side slot %i at frame %i", you, f);
	}
	if (fresh) {
		npl_reset();
		npl_engine(comp, n, you);
		npL.hostPeer = peer;
		npL.peers[peer].slot = 0;
		npL.peers[peer].admitted = 1;
		npL.peers[peer].heard = npe_now();
		npL.from[0] = 0;
		npL.state = (you < 0) ? NPS_OBSERVING : NPS_CATCHING;
		xm_snow_keep(comp);		// switched off for now here: the machine snows as the host's
	}
	memcpy(npTable, st.table, sizeof(npTable));
	npl_table_seen();
	conf.tape.flash = st.flash;
	conf.tape.edge = st.edge;
	if (st.flash || st.edge) conf.tape.fast = 1;		// the speed-up itself is off in a session (fastload.cpp)
	tape_apply_options(comp->tape);		// the tape's own copies, which the machine reads
	// the disks came with the empty cylinders past them (flp_live_cyls): a file saved here has
	// the host's own
	for (const npwExtra& e : st.extras) {
		for (size_t i = 0; (e.name == "cyls") && (i < 4) && (i < e.data.size()); i++) {
			Floppy* flp = comp->dif->flp[i];
			if (flp->insert && e.data[i] && (e.data[i] <= 128)) flp->cyls = e.data[i];
		}
	}
	np_host_off(comp);
	if (!np_hold_read(comp, &npM, st.hold, (int)st.holdLen)) return false;
	ldcReads = st.ldc;
	if (st.head && (comp->vid->ray.ptr - scrimg >= (ptrdiff_t)st.headLen))
		memcpy(scrimg, st.head, st.headLen);
	xSessionClock c = st.clock;
	xhost_session_set(comp, &c);
	npl_untaken(comp, st);		// after the tape and the clock are set as the host's
	// the machine stands at frame end f before its records: as the ring keeps one
	int cur = npE.frame;
	for (npeKept& k : npE.ring)
		k.frame = 0;
	if (fresh || (cur <= f)) {
		// a join, or the host is ahead: the session goes on from f. The records past it
		// this side knows (its own, made D frames ahead) stay: knownTo says they are in
		std::vector<std::pair<int, npeFrame>> past;
		if (!fresh)
			for (int e = std::max(f + 1, npE.base); e < npE.base + (int)npE.in.size(); e++)
				past.push_back({e, npE.in[e - npE.base]});
		npE.frame = f;
		npE.base = f;
		npE.in.clear();
		for (auto& pf : past) {
			npeFrame& fr = npe_in(pf.first);
			for (int s = 0; s < NP_SLOTS; s++) {
				if (!pf.second.known[s] || (s == dropped)) continue;
				fr.rec[s] = pf.second.rec[s];
				fr.known[s] = 1;
			}
		}
		cur = f;
	}
	// f's picture is this side's, drawn before the machine came in; the frames before it
	// are another machine's
	if (npE.logged < f) npE.logged = f;
	npE.writeAt = INT_MAX;		// the host's machine: its writes are in it
	for (int s = 0; s < n; s++) {
		npeFrame& fr = npe_in(f);
		fr.rec[s].assign(st.rec[s], st.rec[s] + st.recLen[s]);
		fr.known[s] = 1;
		fr.used[s] = NPE_NONE;
		if ((npE.knownTo[s] < f) || (s == dropped)) npE.knownTo[s] = f;
	}
	npE.wrong = INT_MAX;
	npE.liveSpec = 0;
	x_media_spec = 0;
	if (!fresh) npL.resyncs++;
	npL.stateIn = f;
	npE.finalSums.clear();			// another machine's
	if (f > npL.heldAt) npL.held = 0;	// a STATE sent before the hold began does not end it
	npe_barrier(f);
	if (!fresh) npl_parts_tell(comp, f);
	npe_keep(comp, f);
	if (cur > f) {
		// this side has run past it: on again from there, its own records kept
		int wait = -1;
		if (npe_replay(comp, f, cur, &wait) <= 0) npE.broken++;
	}
	npe_apply(comp, cur);
	npE.liveSpec = !npe_final(cur);
	x_media_spec = npE.liveSpec;
	npE.wantedAt = x_media_wanted;
	npe_log_final();
	// what the frame end does after the records, before the next frame
	comp->tape->portReads = 0;
	comp->tape->loaderReads = 0;
	comp->snowHits = 0;
	comp->sndSeed = 1;
	x_input_bump();
	if (!fresh && (dropped < 0) && (npLocal >= 0) && (npL.state == NPS_PLAYING)) npl_put_right(st);
	npOn.store(1);
	npL.switching.store(0);
	xlog(XLG_INPUT, XLL_INFO, "netplay: the host's machine at frame %i is in (%i bytes)", f, (int)st.size);
	return true;
}

// this side's record into the machine now, its track told
static void npl_hold_put(Computer* comp, const unsigned char* data, int size) {
	const unsigned char* rec[NP_SLOTS] = {NULL};
	int len[NP_SLOTS] = {0};
	rec[npLocal] = data;
	len[npLocal] = size;
	np_apply(comp, &npM, npTable, rec, len);
	npt_feed(&npTrLag[npLocal], data, size);
}

// The host's machine begins to run alone: what its hands did and the machine has not had goes
// in now, as all they do from here on, and no later press of the same key is one too many
static void npl_hold_input(Computer* comp) {
	if (npLocal < 0) return;
	// the records made for frame ends to come, by the input delay: the jump after the hold
	// leaves those frames out. Once, when a hold comes right after another
	npl_lag_to(npE.frame);
	for (int g = std::max(npE.frame, npL.holdTo) + 1; g <= npE.knownTo[npLocal]; g++) {
		const std::vector<unsigned char>& r = npe_in(g).rec[npLocal];
		if (!r.empty() && !npe_skipped(g)) npl_hold_put(comp, r.data(), (int)r.size());
	}
	npL.holdTo = npE.knownTo[npLocal];
	// ...and the one not made yet. Twice: what went up in the frame it went down in comes second
	static npRec left = {NULL, 0, 0};
	for (int i = 0; i < 2; i++) {
		np_take(npLocal, &left);
		if (!left.len) continue;
		npl_hold_put(comp, left.data, left.len);
		npt_feed(&npTr[npLocal], left.data, left.len);
	}
}

// Host, each turn of the emulation's loop (under the lock): a pause, autostart, fast loading
// or Fast mode holds the session while the host's machine runs alone; then a STATE to all.
void np_sync_phase(Computer* comp) {
	if (!npL.host || (npL.state == NPS_OFF)) return;
	int want = conf.emu.pause ? (pause_has(PR_NETLOST) ? NPH_LOST : pause_has(PR_PAUSE) ? NPH_PAUSE : NPH_OTHER)
		: (autostart_busy() || (conf.tape.fast && comp->tape->on && !comp->tape->rec)) ? NPH_LOADING
		: conf.emu.fast ? NPH_FAST : 0;
	if (want == npL.holding) {
		if (!want) npL.holdAsked = 0;
		return;
	}
	const int was = npL.holding;
	if (want && !was && !npL.stateWant && (npe_min_known() < npE.frame)) {
		// the session's last frame end before the host's machine runs alone is to be final
		// on the records its players made (they may have made it final already): those are
		// waited for, NPL_HOLD_WAIT_NS at most, the session going on meanwhile
		if (!npL.holdAsked) npL.holdAsked = npe_now();
		if (npe_now() - npL.holdAsked < NPL_HOLD_WAIT_NS) return;
	}
	npL.holdAsked = 0;
	npL.holding = want;
	if (want) {
		if (!was) {
			npOn.store(0);
			// that frame end final (what was still not heard made up), any frame on a guess
			// run again on it, a write it wanted made: nothing before the hold runs again
			// after it, and what runs in it writes
			if (npL.stateWant) {		// a change of the host's not sent yet stands
				const int wait = (npE.liveSpec && (x_media_wanted != npE.wantedAt)) ? npE.frame : -1;
				if (npe_min_known() < npE.frame) npl_barrier(npE.frame);
				npl_as_is(wait);
			} else {
				npl_final_now(comp, true);
			}
			npE.liveSpec = 0;
			x_media_spec = 0;
			npE.wantedAt = x_media_wanted;
			npl_hold_input(comp);
		}
		for (auto& it : npL.peers)
			npl_say_hold(it.first);
		xlog(XLG_INPUT, XLL_INFO, "netplay: the session holds (%i)", want);
	} else {
		// what was pressed meanwhile went in as it was; the host's slot holds what its hands
		// and its commands hold now, with no record: it is down in the machine already
		if (npHandsOff) press_drop(comp);	// its hands reach no slot: up while they reach the machine
		np_in_reset();
		if (npLocal >= 0) {
			npM.joy[npLocal][0] = npM.joy[npLocal][1] = 0;
			npM.mbtn[npLocal] = 0;
		}
		npL.stateAll = 1;
		npOn.store(1);
		if (!npHandsOff) x_hands_keep();
		press_keep(comp);
		xlog(XLG_INPUT, XLL_INFO, "netplay: the session goes on");
	}
}

bool np_sync_own(npOwnConf* own) {
	if (!npL.kept) return false;
	own->autostart = (npL.keptTape & NPT_AUTO) ? 1 : 0;
	own->rewind = (npL.keptTape & NPT_REWIND) ? 1 : 0;
	own->setNext = (npL.keptTape & NPT_NEXT) ? 1 : 0;
	own->speed = npL.keptSpeed;
	own->fast = npL.keptFast;
	own->flash = npL.keptFlash;
	own->edge = npL.keptEdge;
	own->fdcFast = npL.keptFdc ? 1 : 0;
	own->gsReset = npL.keptGsReset;
	own->lba[0] = npL.keptLba[0];
	own->lba[1] = npL.keptLba[1];
	for (int i = 0; i < 3; i++) own->lock[i] = npL.keptLock[i];
	return true;
}

int np_sync_held() {
	return npL.host ? npL.holding : npL.held;
}

bool np_sync_guest() {
	return !npL.host && (npL.state != NPS_OFF);
}

std::function<void()> np_refused;

bool np_sync_refuse() {
	if (!np_sync_guest()) return false;
	if (np_refused) np_refused();
	return true;
}

void np_sync_hands(int on) {
	if (!on == !!npHandsOff) return;
	press_drop(conf.zx);
	std::lock_guard<std::mutex> lk(npInMx);
	if (!on) {
		// what the hands hold goes up in the slot it went down in: keys, pads, the mouse's
		// buttons; the autostart's keys stay down
		npInSlot& n = npIn[npInTo];
		np_in_release(n, true);
		n.joy[0] = n.joy[1] = 0;
		n.mbtn = 0;
	} else {
		np_in_clear(npIn[NP_SLOTS]);	// what they held meanwhile is no one's: held again, it goes down afresh
	}
	npHandsOff = !on;
	npInTo = np_in_hands();
	xlog(XLG_INPUT, XLL_INFO, "netplay: this side's hands %s its slot at frame %i", on ? "back on" : "off", npE.frame);
}

void np_sync_guest_pause(int on) {
	if (!np_sync_guest()) return;
	if (on < 0) on = (npL.held != NPH_PAUSE);	// held by a pause: go on; else pause
	npwPut o;
	o.u8(NPW_PAUSE);
	o.u8(on ? 1 : 0);
	npl_send(npL.hostPeer, o.b, true);
}

void np_sync_card_want(int peer, uint32_t serial, const std::vector<uint32_t>& parts) {
	npwPut o;
	o.u8(NPW_CARDWANT);
	o.u32(serial);
	o.var((uint32_t)parts.size());
	for (uint32_t part : parts) o.var(part);
	npl_send(peer, o.b, true);
}

std::map<int, npCardSent> np_sync_card_sent() {
	std::lock_guard<std::mutex> lk(npL.mx);
	return npL.cardSent;
}

void np_sync_end(Computer* comp) {
	npFolderSent = false;
	npl_parts_forget();
	npc_guest_drop();
	{
		std::lock_guard<std::mutex> lk(npL.mx);
		npL.cardSent.clear();
	}
	emu_lock();
	if (comp->sdc->vfat) comp->sdc->vfat->guestsHold = 0;
	emu_unlock();
	// a first STATE that did not go in leaves the session off, its settings in
	if ((npL.state == NPS_OFF) && !npL.kept) return;
	emu_lock();
	if ((npL.state != NPS_OFF) && !npE.wait) {
		// the machine goes on alone: the frames on a guess run again first, with the session's
		// settings still in, the records not heard taken as nothing new, the writes made
		static const unsigned char none = 0;
		for (int s = 0; s < npE.nslots; s++)
			while (npE.knownTo[s] < npE.frame)
				npe_known(s, npE.knownTo[s] + 1, &none, 0);
		npl_final_now(comp, false);
	}
	if (npL.kept) {
		conf.tape.fast = npL.keptFast;
		conf.tape.flash = npL.keptFlash;
		conf.tape.edge = npL.keptEdge;
		npl_tape_set(comp, npL.keptTape, npL.keptSpeed);
		tape_apply_options(comp->tape);
		if (comp->frqMul != npL.keptFrq) {
			compSetTurbo(comp, npL.keptFrq);
			ts_bus_anew(comp);
		}
		comp->turboStep = npL.keptTurbo;
		setFlagBit(npL.keptFdc, &fdcFlag, FDC_FAST);
		comp->gs->reset = npL.keptGsReset;
		ATADev* ata[2] = {comp->ide->master, comp->ide->slave};
		for (int i = 0; i < 2; i++) {
			ata[i]->hasLBA = npL.keptLba[i];
			ata[i]->hasDMA = npL.keptDma[i];
		}
		for (int i = 0; i < 4; i++) flp_own_end(comp->dif->flp[i]);
		xm_next_user_lock_set(npL.keptLock[0]);
		comp->sdc->sealed = 0;
		for (int i = 0; i < 2; i++) comp->div->card[i]->sealed = 0;
		for (int i = 0; i < 2; i++)
			if (!comp->div->card[i]->mem) sdcSetLock(comp->div->card[i], npL.keptLock[i + 1]);
		rewind_clear();		// its states are the session's machine, the host's drives' LBA too
		npL.kept = 0;
	}
	if (npL.state != NPS_OFF) {
		np_mach_clear(comp, &npM);
		npe_end();
		x_keys_gone();
		npl_reset();
		pacing_np_scale(1.0);
	}
	if (!npW.on) npc_host_forget();		// hosting on: the card read ahead stays for the next guest
	xm_ghost_set(comp, 0);		// a guest's own back, Off in Netplay on again
	xm_snow_keep(comp);		// switched off for now: off in the machine again
	emu_unlock();
	xlog(XLG_INPUT, XLL_INFO, "netplay: the session is over on this side");
}
