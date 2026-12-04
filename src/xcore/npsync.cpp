#include <chrono>
#include <climits>
#include <deque>
#include <mutex>
#include <string.h>
#include <vector>

#include "npsync.h"
#include "xcore.h"
#include "autostart.h"
#include "tapetrap.h"
#include "rewind.h"
#include "fastload.h"
#include "../libxpeccy/filetypes/szx.h"
#include "../libxpeccy/xlog.h"
#include "../libxpeccy/xstate.h"
#include "../libxpeccy/video/video.h"
#include "../libxpeccy/xhash.h"

std::atomic<int> npOn(0);
std::function<void(Computer*, int, int)> np_frame_source;
int (*np_replay_frame)(Computer*) = NULL;
npBenchCfg np_bench_cfg = {0, 0, 0, 0, 1, 0, NULL, 0};

// the session: who drives what, and what the slots hold in the machine
static npSlotRule npTable[NP_SLOTS];
static npMach npM;
static int npLocal = 0;			// the slot this side owns

// Each slot's input since the last frame end as this side makes it: the local slot's
// from the window, every slot's from the bench's script. Keys go into the record as
// they come; the joysticks, the mouse buttons and the moves are states and sums, put in
// once at the frame end when they changed. What went down and up between two frame
// ends is down for one frame: the release goes into the next frame's record (a state:
// down in this one), else the machine would see it at no T at all.
typedef struct {
	keyEntry ent;
	int flags;			// NPK_RAW, NPK_GRAB as it went down: its release goes so
	int fresh;			// its press is in the record not taken yet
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
static npInSlot npIn[NP_SLOTS];
static int npInTo = 0;			// the slot np_in_* write to, under npInMx

static void np_in_reset() {
	std::lock_guard<std::mutex> lk(npInMx);
	for (int i = 0; i < NP_SLOTS; i++) {
		npRec rec = npIn[i].rec;	// its buffer kept
		npr_clear(&rec);
		npIn[i] = npInSlot{};
		npIn[i].rec = rec;
	}
	npInTo = npLocal;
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
	np_mach_clear(comp, &npM);
	// the session's clock and seed: this host's, as the host of a session gives them
	xhost_session_start(comp, xhost_local_secs(), xhost_seed());
	emu_unlock();
	npOn.store(1);
	xlog(XLG_INPUT, XLL_INFO, "netplay: a session of one, the input latched at the frame end");
}

void np_stop(Computer* comp) {
	npOn.store(0);
	np_in_reset();
	emu_lock();
	np_mach_clear(comp, &npM);
	xhost_session_end();
	emu_unlock();
}

// the same key: by its host key, or by what it presses when it stands for none (a
// pad's Spectrum key, the virtual keyboard's: ENDKEY, the blank one)
static bool np_same_key(const keyEntry* a, const keyEntry* b) {
	if (a->key != b->key) return false;
	if (a->key && (a->key != ENDKEY)) return true;
	return !memcmp(a->zxKey, b->zxKey, sizeof(a->zxKey));
}

static void np_key_event(const keyEntry* ent, int down, int raw, int grab) {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[npInTo];
	int flags = (raw ? NPK_RAW : 0) | (grab ? NPK_GRAB : 0);
	if (down) {
		// up and down again before the frame end: it stays down
		for (size_t i = 0; i < n.later.size(); i++) {
			if (((n.later[i].flags & NPK_RAW) != (flags & NPK_RAW)) || !np_same_key(&n.later[i].ent, ent)) continue;
			n.keys.push_back(n.later[i]);
			n.later.erase(n.later.begin() + i);
			return;
		}
		n.keys.push_back({*ent, flags, 1});
		npr_key(&n.rec, ent, flags | NPK_DOWN);
		return;
	}
	// typed by its symbol, pressed under another layout or with the grab other since:
	// let go of as it went down
	for (size_t i = 0; i < n.keys.size(); i++) {
		npHeldKey& k = n.keys[i];
		if (((k.flags & NPK_RAW) != (flags & NPK_RAW)) || !np_same_key(&k.ent, ent)) continue;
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
	if (down) {
		n.joy[which] |= mask & 0xff;
		n.joyFresh[which] |= mask & 0xff;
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
void np_in_release_all() {
	std::lock_guard<std::mutex> lk(npInMx);
	npInSlot& n = npIn[npInTo];
	for (const npHeldKey& k : n.keys) {
		if (k.fresh) n.later.push_back(k);
		else npr_key(&n.rec, &k.ent, k.flags);
	}
	n.keys.clear();
	for (int r = 0; r < 8; r++) {
		for (int c = 0; c < 8; c++) {
			if (!(n.rows[r] & (1 << c))) continue;
			if (n.rowsFresh[r] & (1 << c)) n.rowsLater[r] |= (1 << c);
			else npr_nxrow(&n.rec, r, c, 0);
		}
		n.rows[r] = 0;
	}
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

void np_frame_end(Computer* comp) {
	if (!np_active()) return;
	xhost_session_frame_end(comp);		// where a machine replaced next goes on from
	if (np_bench_cfg.nslots > 0) {
		npb_boundary(comp);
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
// Every side runs the machine on every slot's records. A record not in yet is guessed
// (the last input held); the machine is kept at each frame end, and a guess found wrong
// sends it back there to run the frames again. A frame on a guess writes no medium
// (x_media_spec): it waits for its records. A frame end with every record known is
// final: its checksum and picture go into the log, which every side must share.
// Where the records come from is the feed's: the bench's schedule, or the link.

#define NPE_RING	64		// frame ends kept: more than the latest a record comes

typedef struct {
	int frame;			// the frame end it is of, 0: none
	xState* st;
	npHold* hold;
	unsigned long long sum;		// np_checksum
	unsigned long long pic;		// the picture of the frame that ended there
	int ldcReads;			// flash loading's last look at the tape port (tapetrap.cpp)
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
	void (*wait)(int f);		// the feed: until every record to frame end f is known
	int frame;			// the frame end the machine stands at: 1 the first
	int base;			// in[0] is of this frame
	std::deque<npeFrame> in;
	int knownTo[NP_SLOTS];		// every record of the slot to this frame is known
	int wrong;			// the first frame a wrong guess went into since the last settle
	int logged;			// final frame ends logged up to this
	int liveSpec;			// the frame running now runs on a guess
	unsigned wantedAt;		// x_media_wanted as it started
	npeKept ring[NPE_RING];
	FILE* log;
	unsigned long long hFrm;
	long long rollbacks, replayed, stalls, barriers, sums, sumNs, broken, evCount;
	int deepest;
	int barrierAt;			// the last frame end every record was waited for at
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

static void npe_keep(Computer* comp, int f) {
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
	// The instruction that ended the frame has drawn the next one's first dots into
	// scrimg; a load puts the ray back by its offset into scrimg as it is then (it may be
	// the other buffer by then), and the dots before it come from here, as xreplay does
	ptrdiff_t head = comp->vid->ray.ptr - scrimg;
	if ((head < 0) || (head > bufSize)) head = 0;
	k.head.assign(scrimg, scrimg + head);
	k.frame = f;
	auto t0 = std::chrono::steady_clock::now();
	k.sum = np_checksum(comp, &npM);
	npE.sumNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
	npE.sums++;
	Video* vid = comp->vid;
	unsigned long long h = 0xcbf29ce484222325ULL;
	for (int y = 0; y < vid->full.y; y++)
		h = x_mix64(h, bufimg + y * bytesPerLine, vid->full.x * 8);
	k.pic = h;
}

static int npe_load(Computer* comp, int f) {
	npeKept& k = npE.ring[f % NPE_RING];
	if (k.frame != f) return 0;
	int seed = comp->sndSeed;		// the sound devices' copy never saw the frames thrown away
	int ok = xstate_load(k.st, comp);
	comp->sndSeed = seed;
	if (ok) {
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
		ldcReads = k.ldcReads;

		if (!k.head.empty() && (comp->vid->ray.ptr - scrimg >= (ptrdiff_t)k.head.size()))
			memcpy(scrimg, k.head.data(), k.head.size());
	}
	return ok;
}

// Back to frame end g and on to the frame end `to`, the records as known now; the frames
// on known records only make their writes. 1: there; 0: a frame on a guess wanted a write
// (*wait: the frame end it ran from), the machine past it of no use; -1: no state kept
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
		np_replay_frame(comp);
		x_media_spec = 0;
		npE.replayed++;
		if (x_media_wanted != w) {
			*wait = f;
			return 0;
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
	}
	while ((npE.base < npE.logged - NPE_RING) && !npE.in.empty()) {
		npE.in.pop_front();
		npE.base++;
	}
}

// Back to where a wrong guess or a write on a guess sends the machine, and on to frame
// end cur again; waits (the feed's time going on) where a write has to
static void npe_settle(Computer* comp, int wait, int cur) {
	for (;;) {
		if (wait >= 0) {
			npE.stalls++;
			if (npe_min_known() < wait) npE.wait(wait);
			if (wait < npE.wrong) npE.wrong = wait;
			wait = -1;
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
	npE.wrong = INT_MAX;
	npE.logged = 0;
	npE.liveSpec = 0;
	npE.hFrm = 0xcbf29ce484222325ULL;
	npE.rollbacks = npE.replayed = npE.stalls = npE.barriers = npE.sums = npE.sumNs = npE.broken = npE.evCount = 0;
	npE.barrierAt = -1;
	npE.deepest = 0;
	npE.log = log ? fopen(log, "w") : NULL;
	np_host_off(comp);
	np_mach_clear(comp, &npM);
	xhost_session_start(comp, xhost_local_secs(), xhost_seed());
	npOn.store(1);
}

// A frame end: its number; *wait: the frame that has just ended ran on a guess and
// wanted a write, it runs again (-1: none)
static int npe_frame_begin(int* wait) {
	int cur = ++npE.frame;
	*wait = (npE.liveSpec && (x_media_wanted != npE.wantedAt)) ? cur - 1 : -1;
	x_media_spec = 0;
	npE.liveSpec = 0;
	return cur;
}

// ...and once the feed has put in what it knows: the machine put right, kept, the
// frame's records applied, the next frame on a guess or not
static void npe_frame_end(Computer* comp, int cur, int wait) {
	npe_settle(comp, wait, cur);
	npe_keep(comp, cur);
	npe_apply(comp, cur);
	npE.liveSpec = !npe_final(cur);
	x_media_spec = npE.liveSpec;
	npE.wantedAt = x_media_wanted;
	npe_log_final();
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

void np_event(int kind) {
	if (!np_active()) return;
	static const char* name[] = {"", "the machine replaced", "a medium changed", "the clock changed"};
	xlog(XLG_INPUT, XLL_INFO, "netplay: session event, %s", name[(kind >= 0) && (kind <= NPV_SPEED) ? kind : 0]);
	if (kind == NPV_STATE) xhost_session_replaced();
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
