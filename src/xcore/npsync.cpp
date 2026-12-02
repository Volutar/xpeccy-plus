#include <mutex>
#include <string.h>
#include <vector>

#include "npsync.h"
#include "xcore.h"
#include "../libxpeccy/xlog.h"

std::atomic<int> npOn(0);
std::function<void(Computer*)> np_frame_source;

// the session: who drives what, and what the slots hold in the machine
static npSlotRule npTable[NP_SLOTS];
static npMach npM;
static int npLocal = 0;			// the slot this side owns

// The local slot's input since the last frame end. Keys go into the record as they
// come; the joysticks, the mouse buttons and the moves are states and sums, put in
// once at the frame end when they changed.
typedef struct {
	keyEntry ent;
	int raw;
} npHeldKey;

static struct {
	std::mutex mx;
	npRec rec;			// keys, rows, NMI, in their order
	std::vector<npHeldKey> keys;	// down now: a release goes as its press went
	unsigned char rows[8];		// the Next's extended keys down now
	int joy[2], joySent[2];
	int mbtn, mbtnSent;
	int dx, dy, wheel;
} npIn;

static void np_in_reset() {
	std::lock_guard<std::mutex> lk(npIn.mx);
	npr_clear(&npIn.rec);
	npIn.keys.clear();
	memset(npIn.rows, 0, sizeof(npIn.rows));
	npIn.joy[0] = npIn.joy[1] = npIn.joySent[0] = npIn.joySent[1] = 0;
	npIn.mbtn = npIn.mbtnSent = 0;
	npIn.dx = npIn.dy = npIn.wheel = 0;
}

void np_local_start(Computer* comp) {
	memset(npTable, 0, sizeof(npTable));
	npTable[0].keys = 1;
	npTable[0].joy[0] = NPJ_J1;
	npTable[0].joy[1] = NPJ_J2;
	npTable[0].mouse = 1;
	npTable[0].nmi = 1;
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
	std::lock_guard<std::mutex> lk(npIn.mx);
	int flags = (raw ? NPK_RAW : 0) | (grab ? NPK_GRAB : 0);
	if (down) {
		npIn.keys.push_back({*ent, raw});
		npr_key(&npIn.rec, ent, flags | NPK_DOWN);
		return;
	}
	// typed by its symbol, or pressed under another layout since: let go of as it went down
	for (size_t i = 0; i < npIn.keys.size(); i++) {
		if ((npIn.keys[i].raw != raw) || !np_same_key(&npIn.keys[i].ent, ent)) continue;
		npr_key(&npIn.rec, &npIn.keys[i].ent, flags);
		npIn.keys.erase(npIn.keys.begin() + i);
		return;
	}
	npr_key(&npIn.rec, ent, flags);
}

void np_in_key(const keyEntry* ent, int down, int grab) {
	np_key_event(ent, down, 0, grab);
}

void np_in_key_raw(const keyEntry* ent, int down) {
	np_key_event(ent, down, 1, 0);
}

void np_in_nxrow(int row, int col, int down) {
	std::lock_guard<std::mutex> lk(npIn.mx);
	row &= 7;
	if (down) npIn.rows[row] |= (1 << col);
	else npIn.rows[row] &= ~(1 << col);
	npr_nxrow(&npIn.rec, row, col, down);
}

void np_in_joy(int which, int mask, int down) {
	std::lock_guard<std::mutex> lk(npIn.mx);
	which &= 1;
	if (down) npIn.joy[which] |= mask & 0xff;
	else npIn.joy[which] &= ~mask;
}

void np_in_mouse_move(int dx, int dy) {
	std::lock_guard<std::mutex> lk(npIn.mx);
	npIn.dx += dx;
	npIn.dy += dy;
}

void np_in_mouse_btn(int bit, int down) {
	std::lock_guard<std::mutex> lk(npIn.mx);
	if (down) npIn.mbtn |= bit;
	else npIn.mbtn &= ~bit;
}

void np_in_mouse_wheel(int steps) {
	std::lock_guard<std::mutex> lk(npIn.mx);
	npIn.wheel += steps;
}

void np_in_nmi(int down) {
	std::lock_guard<std::mutex> lk(npIn.mx);
	npr_nmi(&npIn.rec, down);
}

void np_in_release_all() {
	std::lock_guard<std::mutex> lk(npIn.mx);
	for (const npHeldKey& k : npIn.keys)
		npr_key(&npIn.rec, &k.ent, k.raw ? NPK_RAW : 0);
	npIn.keys.clear();
	for (int r = 0; r < 8; r++) {
		for (int c = 0; c < 8; c++)
			if (npIn.rows[r] & (1 << c)) npr_nxrow(&npIn.rec, r, c, 0);
		npIn.rows[r] = 0;
	}
	npIn.joy[0] = npIn.joy[1] = 0;
	npIn.mbtn = 0;
}

// the local slot's record of the frame that has just ended, the states put in last
static void np_take_local(npRec* out) {
	std::lock_guard<std::mutex> lk(npIn.mx);
	npr_clear(out);
	npr_append(out, npIn.rec.data, npIn.rec.len);
	npr_clear(&npIn.rec);
	for (int j = 0; j < 2; j++) {
		if (npIn.joy[j] == npIn.joySent[j]) continue;
		npr_joy(out, j, npIn.joy[j]);
		npIn.joySent[j] = npIn.joy[j];
	}
	if (npIn.dx || npIn.dy || npIn.wheel || (npIn.mbtn != npIn.mbtnSent)) {
		npr_mouse(out, npIn.dx, npIn.dy, npIn.mbtn, npIn.wheel);
		npIn.dx = npIn.dy = npIn.wheel = 0;
		npIn.mbtnSent = npIn.mbtn;
	}
}

void np_frame_end(Computer* comp) {
	if (!np_active()) return;
	static npRec local = {NULL, 0, 0};
	xhost_session_machine(comp);		// a machine built anew goes on with the session's clock
	xhost_session_secs();
	if (np_frame_source) np_frame_source(comp);
	np_take_local(&local);
	const unsigned char* rec[NP_SLOTS] = {NULL};
	int len[NP_SLOTS] = {0};
	rec[npLocal] = local.data;
	len[npLocal] = local.len;
	if (local.len)
		xlog(XLG_INPUT, XLL_DEBUG, "netplay: frame %i, slot %i: %i bytes", comp->frmCount, npLocal, local.len);
	np_apply(comp, &npM, npTable, rec, len);
}
