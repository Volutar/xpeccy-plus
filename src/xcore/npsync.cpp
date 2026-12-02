#include <chrono>
#include <climits>
#include <deque>
#include <mutex>
#include <string.h>
#include <vector>
#include <string>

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
		npInSlot& n = npIn[i];
		npr_clear(&n.rec);
		n.keys.clear();
		n.later.clear();
		memset(n.rows, 0, sizeof(n.rows));
		memset(n.rowsFresh, 0, sizeof(n.rowsFresh));
		memset(n.rowsLater, 0, sizeof(n.rowsLater));
		n.nmi = n.nmiFresh = n.nmiLater = 0;
		for (int j = 0; j < 2; j++)
			n.joy[j] = n.joySent[j] = n.joyFresh[j] = 0;
		n.mbtn = n.mbtnSent = n.mbtnFresh = 0;
		n.dx = n.dy = n.wheel = 0;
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

void np_local_start(Computer* comp) {
	// every side at one pace from the start: the guards only refuse to switch these on
	xspeed_modes_off();
	rewind_want(0);
	// the bench's loop skipping (--bench-loops) as fastload_frame's: by what this side
	// has seen, which a frame run again has not (benchNp turns it off the same way)
	if (fastload_on) fprintf(stdout, "np: --bench-loops is off in a session\n");
	fastload_bench(0);
	np_table_all(1);
	npLocal = 0;
	np_in_reset();
	emu_lock();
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

// --- The bench's peer (--bench-np) ---
//
// Every side of a session makes the records of its own slot and gets the others' a few
// frames late. Here one process plays one side: it makes every slot's records from the
// same script, its own slot's known at once, the others' known only when the schedule
// says they would have come in (from the seed: in order, 1-8 frames late), and runs on
// meanwhile as a side would:
//
// - a record not known yet is guessed: nothing new from that slot, every key and contact
//   held as it was (the last known input, repeated);
// - at each frame end the machine is kept (xstate, the hold) before the frame's records
//   go in; a record that comes in and differs from its guess sends the machine back to
//   that frame's end, and the frames since are run again with what is known now;
// - a frame run on a guess makes no write to a medium (x_media_spec): one that wanted
//   to is run again once every record it depends on is in - the side stalls meanwhile;
// - while the host's autostart types, and at a frame a session event (a reset, the
//   power, the turbo) comes at, every record is waited for: those read or change the
//   machine from outside the records, so no frame before them may be run again.
//
// A frame end all of whose records are known is final: its checksum (np_checksum) goes
// into the log and its picture into the frames hash. Every side and the reference (no
// lateness) have to log the same, and end on the same machine.


#define NPB_RING	64		// frame ends kept: more than the latest a record comes

typedef struct {
	int frame;			// the frame end it is of, 0: none
	xState* st;
	npHold* hold;
	unsigned long long sum;		// np_checksum
	unsigned long long pic;		// the picture of the frame that ended there
	int ldcReads;			// flash loading's last look at the tape port (tapetrap.cpp)
	std::vector<unsigned char> holdRec;	// the hold as bytes (np_bench_cfg.portable)
	std::vector<unsigned char> head;	// the next frame's first dots, drawn already
} npbKept;

enum {NPB_NONE = 0, NPB_GUESSED, NPB_KNOWN};	// how a record went in

typedef struct {
	std::vector<unsigned char> rec[NP_SLOTS];
	int arrive[NP_SLOTS];		// the tick it is known at
	unsigned char known[NP_SLOTS];
	unsigned char used[NP_SLOTS];	// NPB_*
} npbFrame;

static struct {
	int frame;			// the frame end the machine stands at: 1 the first
	int tick;			// the link's time: one a frame end, and on through a stall
	int base;			// in[0] is of this frame
	std::deque<npbFrame> in;
	int knownTo[NP_SLOTS];		// every record of the slot to this frame is known
	int lastArrive[NP_SLOTS];
	int logged;			// final frame ends logged up to this
	int busyPrev;			// the autostart was busy at the last frame end
	std::vector<int> events;	// frames a session event comes at
	int liveSpec;			// the frame running now runs on a guess
	unsigned wantedAt;		// x_media_wanted as it started
	npbKept ring[NPB_RING];
	FILE* log;
	unsigned long long hFrm;
	long long rollbacks, replayed, stalls, barriers, sums, sumNs, broken, evCount;
	int deepest;
	int barrierAt;			// the last frame end every record was waited for at
} npB;

static unsigned long long npb_rand(unsigned long long x) {
	x += 0x9e3779b97f4a7c15ULL;
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
	x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
	return x ^ (x >> 31);
}

// how late slot s's record of frame f comes, as this side sees it
static int npb_late(int s, int f) {
	const npBenchCfg& c = np_bench_cfg;
	if (c.lateMax <= 0) return 0;
	unsigned long long r = npb_rand(((unsigned long long)c.seed << 32) ^ ((unsigned long long)c.local << 24) ^ ((unsigned long long)s << 20) ^ (unsigned)f);
	return c.lateMin + (int)(r % (unsigned)(c.lateMax - c.lateMin + 1));
}

static npbFrame& npb_in(int f) {
	while (f >= npB.base + (int)npB.in.size()) {
		npbFrame fr;
		for (int s = 0; s < NP_SLOTS; s++) {
			fr.arrive[s] = 0;
			fr.known[s] = 0;
			fr.used[s] = NPB_NONE;
		}
		npB.in.push_back(fr);
	}
	return npB.in[f - npB.base];
}

static int npb_min_known() {
	int m = npB.knownTo[0];
	for (int s = 1; s < np_bench_cfg.nslots; s++)
		if (npB.knownTo[s] < m) m = npB.knownTo[s];
	return m;
}

// The frame from frame end f on runs on known records only
static int npb_final(int f) {
	return f <= npb_min_known();
}

// What has come in by tick now, slot by slot in order; the first frame whose record went
// in as a guess that was wrong, or INT_MAX
static int npb_deliver(int now) {
	int rb = INT_MAX;
	for (int s = 0; s < np_bench_cfg.nslots; s++) {
		for (int f = npB.knownTo[s] + 1; f <= npB.frame; f++) {
			npbFrame& fr = npb_in(f);
			if (fr.arrive[s] > now) break;
			fr.known[s] = 1;
			npB.knownTo[s] = f;
			if ((fr.used[s] == NPB_GUESSED) && !fr.rec[s].empty() && (f < rb)) rb = f;
		}
	}
	return rb;
}

// everything made so far is in by now
static void npb_all_in(int now) {
	for (int s = 0; s < np_bench_cfg.nslots; s++) {
		for (int f = npB.knownTo[s] + 1; f <= npB.frame; f++) {
			npbFrame& fr = npb_in(f);
			if (fr.arrive[s] > now) fr.arrive[s] = now;
		}
		if (npB.lastArrive[s] > now) npB.lastArrive[s] = now;
	}
}

static void npb_apply(Computer* comp, int f) {
	npbFrame& fr = npb_in(f);
	const unsigned char* rec[NP_SLOTS] = {NULL};
	int len[NP_SLOTS] = {0};
	for (int s = 0; s < np_bench_cfg.nslots; s++) {
		if (fr.known[s]) {
			rec[s] = fr.rec[s].data();
			len[s] = (int)fr.rec[s].size();
			fr.used[s] = NPB_KNOWN;
		} else {
			fr.used[s] = NPB_GUESSED;	// nothing new: the last known input held
		}
	}
	np_apply(comp, &npM, npTable, rec, len);
}

static unsigned long long npb_mix(unsigned long long h, const unsigned char* p, size_t n) {
	while (n >= 8) {
		unsigned long long v;
		memcpy(&v, p, 8);
		h = (h ^ v) * 0x100000001b3ULL;
		h ^= h >> 29;
		p += 8;
		n -= 8;
	}
	while (n-- > 0)
		h = (h ^ *p++) * 0x100000001b3ULL;
	return h;
}

static void npb_keep(Computer* comp, int f) {
	npbKept& k = npB.ring[f % NPB_RING];
	if (!k.st) {
		k.st = xstate_create();
		k.hold = new npHold;
	}
	if (!xstate_save_as_is(k.st, comp)) {
		npB.broken++;
		k.frame = 0;
		return;
	}
	np_hold_get(k.hold, comp, &npM);
	if (np_bench_cfg.portable) {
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
	npB.sumNs += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
	npB.sums++;
	Video* vid = comp->vid;
	unsigned long long h = 0xcbf29ce484222325ULL;
	for (int y = 0; y < vid->full.y; y++)
		h = npb_mix(h, bufimg + y * bytesPerLine, vid->full.x * 8);
	k.pic = h;
}

static int npb_load(Computer* comp, int f) {
	npbKept& k = npB.ring[f % NPB_RING];
	if (k.frame != f) return 0;
	int seed = comp->sndSeed;		// the sound devices' copy never saw the frames thrown away
	int ok = xstate_load(k.st, comp);
	comp->sndSeed = seed;
	if (ok) {
		np_hold_put(k.hold, comp, &npM);
		if (np_bench_cfg.portable) {
			// the input let go and off where it was, then the bytes: they alone put it back
			// (the tape stays as put: it travels in the snapshot)
			np_mach_clear(comp, &npM);
			comp->mouse->xpos ^= 0x55;
			comp->mouse->ypos ^= 0x33;
			comp->nmiKey = 0;
			comp->nmiUp = 0;
			if (!np_hold_read(comp, &npM, k.holdRec.data(), (int)k.holdRec.size())) {
				npB.broken++;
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
static int npb_replay(Computer* comp, int g, int to, int* wait) {
	if (!npb_load(comp, g)) {
		npB.broken++;
		return -1;
	}
	npB.rollbacks++;
	if (to - g > npB.deepest) npB.deepest = to - g;
	for (int f = g; f < to; f++) {
		npb_apply(comp, f);
		x_media_spec = !npb_final(f);
		unsigned w = x_media_wanted;
		np_replay_frame(comp);
		x_media_spec = 0;
		npB.replayed++;
		if (x_media_wanted != w) {
			*wait = f;
			return 0;
		}
		npb_keep(comp, f + 1);
	}
	return 1;
}

// The frame ends that are final now, into the log and the frames hash
static void npb_log_final() {
	int upto = npb_min_known() + 1;
	if (upto > npB.frame) upto = npB.frame;
	for (int c = npB.logged + 1; c <= upto; c++) {
		npbKept& k = npB.ring[c % NPB_RING];
		npB.logged = c;
		if (k.frame != c) {
			npB.broken++;
			continue;
		}
		if (npB.log) fprintf(npB.log, "%i %016llx %016llx\n", c, k.sum, k.pic);
		npB.hFrm = npb_mix(npB.hFrm, (const unsigned char*)&k.pic, 8);
	}
	while ((npB.base < npB.logged - NPB_RING) && !npB.in.empty()) {
		npB.in.pop_front();
		npB.base++;
	}
}

// Back to where a wrong guess or a write on a guess sends the machine, and on to frame
// end cur again; waits (the link's time going on) where a write has to
static void npb_settle(Computer* comp, int rb, int wait, int cur) {
	for (;;) {
		if (wait >= 0) {
			npB.stalls++;
			while (npb_min_known() < wait) {
				npB.tick++;
				int r = npb_deliver(npB.tick);
				if (r < rb) rb = r;
			}
			if (wait < rb) rb = wait;
			wait = -1;
		}
		if (rb > cur) return;
		int done = npb_replay(comp, rb, cur, &wait);
		rb = INT_MAX;
		if (done != 0) return;
	}
}

static void npb_boundary(Computer* comp) {
	const npBenchCfg& c = np_bench_cfg;
	int cur = ++npB.frame;
	npB.tick++;
	// the frame that has just ended ran on a guess and wanted a write: it runs again
	int wait = (npB.liveSpec && (x_media_wanted != npB.wantedAt)) ? cur - 1 : -1;
	x_media_spec = 0;
	npB.liveSpec = 0;
	// every slot's record of this frame end, made as its side would
	static npRec made = {NULL, 0, 0};
	for (int s = 0; s < c.nslots; s++) {
		np_in_slot(s);
		if (np_frame_source) np_frame_source(comp, s, cur);
		np_take(s, &made);
		npbFrame& fr = npb_in(cur);
		fr.rec[s].assign(made.data, made.data + made.len);
		int at = (s == c.local) ? npB.tick : cur + npb_late(s, cur);
		if (at < npB.lastArrive[s]) at = npB.lastArrive[s];	// in order, as a stream brings them
		fr.arrive[s] = at;
		npB.lastArrive[s] = at;
	}
	np_in_slot(0);		// the host's: what autostart types between frame ends
	// a barrier: the autostart reads the machine, a session event changes it outside the records
	int busy = autostart_busy();
	int barrier = busy || npB.busyPrev;
	npB.busyPrev = busy;
	for (int e : npB.events)
		if (e == cur) barrier = 1;
	if (barrier) {
		npB.barriers++;
		npB.barrierAt = cur;
		npb_all_in(npB.tick);
	}
	int rb = npb_deliver(npB.tick);
	if ((rb <= cur) || (wait >= 0)) npb_settle(comp, rb, wait, cur);
	npb_keep(comp, cur);
	npb_apply(comp, cur);
	npB.liveSpec = !npb_final(cur);
	x_media_spec = npB.liveSpec;
	npB.wantedAt = x_media_wanted;
	npb_log_final();
}

void np_event(int kind) {
	if (!np_active()) return;
	static const char* name[] = {"", "the machine replaced", "a medium changed", "the clock changed"};
	xlog(XLG_INPUT, XLL_INFO, "netplay: session event, %s", name[(kind >= 0) && (kind <= NPV_SPEED) ? kind : 0]);
	if (kind == NPV_STATE) xhost_session_replaced();
	if (np_bench_cfg.nslots <= 0) return;
	npB.evCount++;
	if (npB.barrierAt != npB.frame) {	// it came at a frame end the bench did not wait at
		npB.broken++;
		xlog(XLG_INPUT, XLL_WARN, "netplay: a session event at frame %i, not a barrier", npB.frame);
	}
}

void np_bench_start(Computer* comp, const std::vector<int>& events) {
	npBenchCfg& c = np_bench_cfg;
	np_table_all(c.nslots);
	npLocal = c.local;
	np_in_reset();
	for (npbKept& k : npB.ring)
		k.frame = 0;
	npB.frame = 0;
	npB.tick = 0;
	npB.base = 1;
	npB.in.clear();
	for (int s = 0; s < NP_SLOTS; s++) {
		npB.knownTo[s] = 0;
		npB.lastArrive[s] = 0;
	}
	npB.logged = 0;
	npB.busyPrev = 1;	// the first frame end waits as a busy one would
	npB.events = events;
	npB.liveSpec = 0;
	npB.hFrm = 0xcbf29ce484222325ULL;
	npB.rollbacks = npB.replayed = npB.stalls = npB.barriers = npB.sums = npB.sumNs = npB.broken = npB.evCount = 0;
	npB.barrierAt = -1;
	npB.deepest = 0;
	npB.log = c.log ? fopen(c.log, "w") : NULL;
	np_mach_clear(comp, &npM);
	xhost_session_start(comp, xhost_local_secs(), xhost_seed());
	npOn.store(1);
}

int np_bench_frame() {
	return npB.frame;
}

// The link catches up: every record in, the machine put right, the last frame ends
// logged. The machine stands at the last frame end as the reference's does.
unsigned long long np_bench_finish(Computer* comp) {
	const npBenchCfg& c = np_bench_cfg;
	if (npB.frame > 0) {
		npb_all_in(npB.tick);
		int rb = npb_deliver(npB.tick);
		if (rb <= npB.frame) {
			int wait = -1;
			if ((rb == npB.frame) ? npb_load(comp, rb) : (npb_replay(comp, rb, npB.frame, &wait) > 0)) {
				npb_keep(comp, npB.frame);
				npb_apply(comp, npB.frame);
			} else {
				npB.broken++;
			}
		}
		npb_log_final();
	}
	x_media_spec = 0;
	if (npB.log) fclose(npB.log);
	npB.log = NULL;
	unsigned long long last = (npB.logged > 0) ? npB.ring[npB.logged % NPB_RING].sum : 0;
	fprintf(stdout, "np: slot %i of %i, late %i-%i, seed %u: %i frames, %lld rollbacks (%lld frames run again, deepest %i), %lld stalls, %lld barriers, %lld events, %lld broken\n",
		c.local, c.nslots, c.lateMin, c.lateMax, c.seed, npB.logged, npB.rollbacks, npB.replayed, npB.deepest, npB.stalls, npB.barriers, npB.evCount, npB.broken);
	fprintf(stdout, "np: checksum %016llx, %lld sums at %.1f us each\n", last, npB.sums,
		npB.sums ? npB.sumNs / 1000.0 / npB.sums : 0.0);
	npOn.store(0);
	xhost_session_end();
	np_in_reset();
	np_bench_cfg.nslots = 0;
	return npB.hFrm;
}
