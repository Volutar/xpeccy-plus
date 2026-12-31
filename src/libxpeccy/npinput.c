#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "npinput.h"
#include "xlog.h"
#include "filetypes/szx.h"
#include "hardware/zxnext.h"
#include "xhash.h"

// A record is a list of events: a kind byte, then its fields. Numbers are varints,
// signed ones zigzagged, so a frame of nothing is no bytes at all and a key is a
// handful. Nothing in it is a pointer or depends on the host's byte order.

enum {
	NPE_KEY = 1,	// flags, field mask, the fields present
	NPE_NXROW,	// row, column, down
	NPE_JOY,	// which, the Next's Y Z X MODE in its bits 1-4; the other eight contacts
	NPE_MOUSE,	// dx, dy, buttons, wheel
	NPE_NMI		// down
};

// the keyEntry fields a key carries, when they are not empty
enum {
	NPF_KEY = 1, NPF_ZX = 2, NPF_EXT = 4, NPF_EXTSH = 8, NPF_CH = 16, NPF_CHHELD = 32,
	NPF_ATM = 64, NPF_PS = 128, NPF_AT = 256, NPF_XT = 512, NPF_STICK = 1024
};

void npr_clear(npRec* r) {
	r->len = 0;
}

void npr_free(npRec* r) {
	free(r->data);
	r->data = NULL;
	r->len = 0;
	r->cap = 0;
}

static void put_byte(npRec* r, int b) {
	if (r->len >= r->cap) {
		int cap = r->cap ? r->cap * 2 : 64;
		unsigned char* p = (unsigned char*)realloc(r->data, cap);
		if (!p) abort();	// a record short of a byte would part the sides unseen
		r->data = p;
		r->cap = cap;
	}
	r->data[r->len++] = (unsigned char)b;
}

void npr_append(npRec* r, const unsigned char* p, int len) {
	for (int i = 0; i < len; i++) put_byte(r, p[i]);
}

static void put_uint(npRec* r, unsigned int v) {
	while (v >= 0x80) {
		put_byte(r, (v & 0x7f) | 0x80);
		v >>= 7;
	}
	put_byte(r, v);
}

static void put_int(npRec* r, int v) {
	put_uint(r, ((unsigned int)v << 1) ^ (unsigned int)(v >> 31));
}

static void put_seq(npRec* r, const unsigned char* s) {
	int n = (int)strnlen((const char*)s, KEYSEQ_MAXLEN);
	put_uint(r, n);
	for (int i = 0; i < n; i++) put_byte(r, s[i]);
}

static void put_entry(npRec* r, const keyEntry* e) {
	int mask = 0;
	if (e->key) mask |= NPF_KEY;
	if (e->zxKey[0]) mask |= NPF_ZX;
	if (e->extKey[0]) mask |= NPF_EXT;
	if (e->extShKey[0]) mask |= NPF_EXTSH;
	if (e->chKey[0]) mask |= NPF_CH;
	if (e->chHeld) mask |= NPF_CHHELD;
	if (e->atmCode.cpmCode || e->atmCode.rowScan) mask |= NPF_ATM;
	if (e->psCode) mask |= NPF_PS;
	if (e->atCode) mask |= NPF_AT;
	if (e->xtCode) mask |= NPF_XT;
	if (e->stick) mask |= NPF_STICK;
	put_uint(r, mask);
	if (mask & NPF_KEY) put_int(r, e->key);
	if (mask & NPF_ZX) put_seq(r, e->zxKey);
	if (mask & NPF_EXT) put_seq(r, e->extKey);
	if (mask & NPF_EXTSH) put_seq(r, e->extShKey);
	if (mask & NPF_CH) put_seq(r, e->chKey);
	if (mask & NPF_CHHELD) put_int(r, e->chHeld);
	if (mask & NPF_ATM) {
		put_byte(r, e->atmCode.cpmCode);
		put_byte(r, e->atmCode.rowScan);
	}
	if (mask & NPF_PS) put_int(r, e->psCode);
	if (mask & NPF_AT) put_int(r, e->atCode);
	if (mask & NPF_XT) put_int(r, e->xtCode);
	if (mask & NPF_STICK) put_byte(r, e->stick);
}

void npr_key(npRec* r, const keyEntry* e, int flags) {
	put_byte(r, NPE_KEY);
	put_uint(r, flags);
	put_entry(r, e);
}

void npr_nxrow(npRec* r, int row, int col, int down) {
	put_byte(r, NPE_NXROW);
	put_byte(r, row & 7);
	put_byte(r, col & 7);
	put_byte(r, down ? 1 : 0);
}

void npr_joy(npRec* r, int which, int state) {
	put_byte(r, NPE_JOY);
	put_byte(r, which & 1);
	put_uint(r, state & XJ_ALL);
}

void npr_mouse(npRec* r, int dx, int dy, int buttons, int wheel) {
	put_byte(r, NPE_MOUSE);
	put_int(r, dx);
	put_int(r, dy);
	put_byte(r, buttons & 7);
	put_int(r, wheel);
}

void npr_nmi(npRec* r, int down) {
	put_byte(r, NPE_NMI);
	put_byte(r, down ? 1 : 0);
}

// reading: pos past the end means the record was broken
typedef struct {
	const unsigned char* p;
	int len;
	int pos;
} npRd;

static int get_byte(npRd* d) {
	if (d->pos >= d->len) {
		d->pos = d->len + 1;
		return 0;
	}
	return d->p[d->pos++];
}

static unsigned int get_uint(npRd* d) {
	unsigned int v = 0;
	for (int sh = 0; sh < 35; sh += 7) {
		int b = get_byte(d);
		v |= (unsigned int)(b & 0x7f) << sh;
		if (!(b & 0x80)) return v;
	}
	d->pos = d->len + 1;		// more than 5 bytes: no number of ours
	return 0;
}

static int get_int(npRd* d) {
	unsigned int v = get_uint(d);
	return (int)(v >> 1) ^ -(int)(v & 1);
}

static void get_seq(npRd* d, unsigned char* dst) {
	unsigned int n = get_uint(d);
	if (n >= KEYSEQ_MAXLEN) {	// one byte is the terminator
		d->pos = d->len + 1;
		return;
	}
	for (unsigned int i = 0; i < n; i++) dst[i] = get_byte(d);
}

static int rd_broken(npRd* d) {
	return d->pos > d->len;
}

// a joystick as npr_joy() wrote it: which, its contacts into st
static int get_joy(npRd* d, int* st) {
	int which = get_byte(d) & 1;
	*st = get_uint(d) & XJ_ALL;
	return which;
}

// a key as put_entry() wrote it; the name is no one's
static void get_entry(npRd* d, keyEntry* e) {
	memset(e, 0, sizeof(keyEntry));
	e->name = "";
	int mask = get_uint(d);
	if (mask & NPF_KEY) e->key = get_int(d);
	if (mask & NPF_ZX) get_seq(d, e->zxKey);
	if (mask & NPF_EXT) get_seq(d, e->extKey);
	if (mask & NPF_EXTSH) get_seq(d, e->extShKey);
	if (mask & NPF_CH) get_seq(d, e->chKey);
	if (mask & NPF_CHHELD) e->chHeld = get_int(d);
	if (mask & NPF_ATM) {
		e->atmCode.cpmCode = get_byte(d);
		e->atmCode.rowScan = get_byte(d);
	}
	if (mask & NPF_PS) e->psCode = get_int(d);
	if (mask & NPF_AT) e->atCode = get_int(d);
	if (mask & NPF_XT) e->xtCode = get_int(d);
	if (mask & NPF_STICK) e->stick = get_byte(d) & 3;
}

// the joysticks and the mouse buttons as the slots on them hold them
static void np_mach_out(Computer* comp, npMach* m, const npSlotRule* table) {
	int j1 = 0, j2 = 0, mb = 0;
	for (int s = 0; s < NP_SLOTS; s++) {
		for (int j = 0; j < 2; j++) {
			if (table[s].joy[j] == NPJ_J1) j1 |= m->joy[s][j];
			else if (table[s].joy[j] == NPJ_J2) j2 |= m->joy[s][j];
		}
		if (table[s].mouse) mb |= m->mbtn[s];
	}
	if ((comp->joy->state != j1) || (comp->joyb->state != j2)) x_input_bump();
	comp->joy->state = j1;
	comp->joyb->state = j2;
	Mouse* mou = comp->mouse;
	int was = (mou->lmb ? 1 : 0) | (mou->rmb ? 2 : 0) | (mou->mmb ? 4 : 0);
	if (was != mb) x_input_bump();
	mou->lmb = (mb & 1) ? 1 : 0;
	mou->rmb = (mb & 2) ? 1 : 0;
	mou->mmb = (mb & 4) ? 1 : 0;
}

static int np_apply_slot(Computer* comp, npMach* m, const npSlotRule* rule, int s, npRd* d) {
	while ((d->pos < d->len) && !rd_broken(d)) {
		int kind = get_byte(d);
		switch (kind) {
			case NPE_KEY: {
				keyEntry e;
				int flags = get_uint(d);
				get_entry(d, &e);
				if (rd_broken(d) || !rule->keys) break;
				// a raw key (the virtual keyboard's) leaves the grab as it is, as x_kbd_raw does
				if (flags & NPK_RAW) {
					if (flags & NPK_DOWN) kbd_press(comp->keyb, &e);
					else kbd_release(comp->keyb, &e);
				} else {
					comp->keyb->grab = (flags & NPK_GRAB) ? 1 : 0;
					cbHwKey cb = (flags & NPK_DOWN) ? comp->hw->keyp : comp->hw->keyr;
					if (cb) {
						x_input_bump();
						cb(comp, &e);
					}
				}
				break;
			}
			case NPE_NXROW: {
				int row = get_byte(d) & 7;
				int col = get_byte(d) & 7;
				int down = get_byte(d);
				if (rd_broken(d) || !rule->keys) break;
				x_input_bump();
				if (down) comp->keyb->nxKeys[row] |= (1 << col);
				else comp->keyb->nxKeys[row] &= ~(1 << col);
				break;
			}
			case NPE_JOY: {
				int state;
				int which = get_joy(d, &state);
				if (rd_broken(d)) break;
				m->joy[s][which] = state;
				break;
			}
			case NPE_MOUSE: {
				int dx = get_int(d);
				int dy = get_int(d);
				int btn = get_byte(d) & 7;
				int wheel = get_int(d);
				if (rd_broken(d) || !rule->mouse) break;
				if (dx || dy || wheel) x_input_bump();
				comp->mouse->xpos += dx;
				comp->mouse->ypos += dy;
				comp->mouse->wheel += wheel;
				m->mbtn[s] = btn;
				break;
			}
			case NPE_NMI: {
				int down = get_byte(d);
				if (rd_broken(d) || !rule->nmi) break;
				comp_irq(down ? IRQ_NMI : IRQ_NMI_UP, comp);
				break;
			}
			default:
				d->pos = d->len + 1;
				break;
		}
	}
	return !rd_broken(d);
}

int np_apply(Computer* comp, npMach* m, const npSlotRule* table, const unsigned char* const* rec, const int* len) {
	int ok = 1;
	for (int s = 0; s < NP_SLOTS; s++) {
		if (!rec[s] || (len[s] <= 0)) continue;
		npRd d = {rec[s], len[s], 0};
		if (!np_apply_slot(comp, m, &table[s], s, &d)) {
			xlog(XLG_CORE, XLL_WARN, "netplay: slot %i's input of %i bytes is broken", s, len[s]);
			ok = 0;
		}
	}
	np_mach_out(comp, m, table);
	return ok;
}

void np_mach_clear(Computer* comp, npMach* m) {
	memset(m, 0, sizeof(npMach));
	kbdReleaseAll(comp->keyb);
	comp->joy->state = 0;
	comp->joyb->state = 0;
	mouseReleaseAll(comp->mouse);
}

// the same key, as the side that pressed it tells: by its host key, else by what it presses
static int npt_same(const keyEntry* a, const keyEntry* b) {
	if (a->key != b->key) return 0;
	if (a->key) return 1;
	return !memcmp(a->zxKey, b->zxKey, sizeof(a->zxKey));
}

void npt_feed(npTrack* t, const unsigned char* rec, int len) {
	npRd d = {rec, len, 0};
	while ((d.pos < d.len) && !rd_broken(&d)) {
		switch (get_byte(&d)) {
			case NPE_KEY: {
				keyEntry e;
				int flags = get_uint(&d);
				get_entry(&d, &e);
				if (rd_broken(&d)) return;
				if (flags & NPK_DOWN) {
					if (t->keys < NPT_KEYS) {
						t->key[t->keys] = e;
						t->flags[t->keys++] = flags & ~NPK_DOWN;
					}
					break;
				}
				for (int i = 0; i < t->keys; i++) {
					if (((t->flags[i] & NPK_RAW) != (flags & NPK_RAW)) || !npt_same(&t->key[i], &e)) continue;
					t->keys--;
					t->key[i] = t->key[t->keys];
					t->flags[i] = t->flags[t->keys];
					break;
				}
				break;
			}
			case NPE_NXROW: {
				int row = get_byte(&d) & 7;
				int col = get_byte(&d) & 7;
				if (get_byte(&d)) t->rows[row] |= (1 << col);
				else t->rows[row] &= ~(1 << col);
				break;
			}
			case NPE_JOY: {
				int state;
				int which = get_joy(&d, &state);
				t->joy[which] = state;
				break;
			}
			case NPE_MOUSE:
				get_int(&d);
				get_int(&d);
				t->mbtn = get_byte(&d) & 7;
				get_int(&d);
				break;
			case NPE_NMI:
				t->nmi = get_byte(&d) ? 1 : 0;
				break;
			default:
				return;
		}
	}
}

void npt_release(const npTrack* t, npRec* out) {
	for (int i = 0; i < t->keys; i++)
		npr_key(out, &t->key[i], t->flags[i]);
	for (int r = 0; r < 8; r++)
		for (int c = 0; c < 8; c++)
			if (t->rows[r] & (1 << c)) npr_nxrow(out, r, c, 0);
	for (int j = 0; j < 2; j++)
		if (t->joy[j]) npr_joy(out, j, 0);
	if (t->mbtn) npr_mouse(out, 0, 0, 0, 0);
	if (t->nmi) npr_nmi(out, 0);
}

void npt_hold(const npTrack* t, npRec* out) {
	for (int i = 0; i < t->keys; i++)
		npr_key(out, &t->key[i], t->flags[i] | NPK_DOWN);
	for (int r = 0; r < 8; r++)
		for (int c = 0; c < 8; c++)
			if (t->rows[r] & (1 << c)) npr_nxrow(out, r, c, 1);
	for (int j = 0; j < 2; j++)
		if (t->joy[j]) npr_joy(out, j, t->joy[j]);
	if (t->mbtn) npr_mouse(out, 0, 0, t->mbtn, 0);
	if (t->nmi) npr_nmi(out, 1);
}

// The hold

void np_hold_get(npHold* h, Computer* comp, const npMach* m) {
	h->kbd = *comp->keyb;
	h->joy[0] = comp->joy->state;
	h->joy[1] = comp->joyb->state;
	h->mx = comp->mouse->xpos;
	h->my = comp->mouse->ypos;
	h->mwheel = comp->mouse->wheel;
	h->mbtn = (comp->mouse->lmb ? 1 : 0) | (comp->mouse->rmb ? 2 : 0) | (comp->mouse->mmb ? 4 : 0);
	h->nmiKey = comp->flgNMIRQ && !comp->nmiUp;	// the button, not a key held over a power-on
	h->nmiUp = comp->nmiUp;
	h->nmiLeft = (comp->flgNMIRQ && (comp->nmiUntil > comp->tickTotal)) ? comp->nmiUntil - comp->tickTotal : 0;
	h->nmiLine = comp->nmiLine;
	h->mach = *m;
	h->tape = *comp->tape;
}

void np_hold_put(const npHold* h, Computer* comp, npMach* m) {
	Keyboard* kbd = comp->keyb;
	xKbdCore* core = kbd->core;		// the live keyboard's own; a copy in this process has the same
	cbirq xirq = kbd->xirq;
	void* xptr = kbd->xptr;
	*kbd = h->kbd;
	kbd->core = core;
	kbd->xirq = xirq;
	kbd->xptr = xptr;
	kbd->gAt = kbd->gGen - 1;		// the ghosted rows read again from the matrix put back
	comp->joy->state = h->joy[0];
	comp->joyb->state = h->joy[1];
	comp->mouse->xpos = h->mx;
	comp->mouse->ypos = h->my;
	comp->mouse->wheel = h->mwheel;
	comp->mouse->lmb = (h->mbtn & 1) ? 1 : 0;
	comp->mouse->rmb = (h->mbtn & 2) ? 1 : 0;
	comp->mouse->mmb = (h->mbtn & 4) ? 1 : 0;
	comp->nmiKey = h->nmiKey;
	comp->nmiUp = h->nmiUp;
	comp->flgNMIRQ = (h->nmiKey || h->nmiUp) ? 1 : 0;	// a snapshot has none of it
	comp->nmiUntil = comp->tickTotal + h->nmiLeft;
	comp->nmiLine = h->nmiLine;
	*m = h->mach;
	if (tap_same_image(comp->tape, &h->tape)) szx_tape_copy(comp->tape, &h->tape);	// all a snapshot has of it
	x_input_bump();
}

// One walk over the fields for both ways, so the two cannot drift apart: writing
// (w set) or reading (d set) the same list.
typedef struct {
	npRec* w;
	npRd* d;
	npSumPart part;		// writing: each marked stretch's bytes summed alone (np_checksum_parts)
	void* user;
	const char* name;
	int from;
} npIO;

// the bytes written since the last mark as a part of the hold, named; NULL: the last one
static void io_mark(npIO* io, const char* name) {
	if (!io->part || !io->w) return;
	if (io->name) {
		char full[64];
		snprintf(full, sizeof(full), "hold.%s", io->name);
		io->part(io->user, full, x_mix64(X_MIX_SEED, io->w->data + io->from, (size_t)(io->w->len - io->from)));
	}
	io->name = name;
	io->from = io->w->len;
}

static void io_int(npIO* io, int* v) {
	if (io->w) put_int(io->w, *v);
	else *v = get_int(io->d);
}

static void io_ll(npIO* io, long long* v) {
	if (io->w) {
		unsigned long long z = ((unsigned long long)*v << 1) ^ (unsigned long long)(*v >> 63);
		while (z >= 0x80) {
			put_byte(io->w, (int)(z & 0x7f) | 0x80);
			z >>= 7;
		}
		put_byte(io->w, (int)z);
	} else {
		unsigned long long z = 0;
		int sh;
		for (sh = 0; sh < 70; sh += 7) {
			int b = get_byte(io->d);
			z |= (unsigned long long)(b & 0x7f) << sh;
			if (!(b & 0x80)) break;
		}
		if (sh >= 70) io->d->pos = io->d->len + 1;
		*v = (long long)(z >> 1) ^ -(long long)(z & 1);
	}
}

static void io_bytes(npIO* io, unsigned char* p, int n) {
	for (int i = 0; i < n; i++) {
		if (io->w) put_byte(io->w, p[i]);
		else p[i] = get_byte(io->d);
	}
}

static void io_u8(npIO* io, unsigned char* v) {
	io_bytes(io, v, 1);
}

static void io_u16(npIO* io, unsigned short* v) {
	int x = *v;
	io_int(io, &x);
	*v = (unsigned short)x;
}

static void io_ints(npIO* io, int* v, int n) {
	for (int i = 0; i < n; i++) io_int(io, &v[i]);
}

static void io_entry(npIO* io, keyEntry* e) {
	if (io->w) put_entry(io->w, e);
	else get_entry(io->d, e);
}

// what the machine keeps of its keyboard: every field but the pointers
static void io_kbd(npIO* io, Keyboard* k) {
	int bits[4] = {k->wcom, k->warg, k->grab, k->lock};
	int i;
	io_mark(io, "kbd.bits");
	io_ints(io, bits, 4);
	k->wcom = bits[0] ? 1 : 0;
	k->warg = bits[1] ? 1 : 0;
	k->grab = bits[2] ? 1 : 0;
	k->lock = bits[3] ? 1 : 0;
	// not port: the rows read for the window's light, put back by the window as it paints
	io_mark(io, "kbd.scanmask");
	io_u8(io, &k->scanmask);
	io_mark(io, "kbd.com");
	io_int(io, &k->com);
	io_int(io, &k->arg);
	io_mark(io, "kbd.keycode");
	io_u8(io, &k->keycode);
	io_u8(io, &k->lastkey);
	io_u8(io, &k->flag1);
	io_u8(io, &k->flag2);
	io_mark(io, "kbd.matrix");
	io_ints(io, &k->matrix[0][0], 16 * 16);
	io_mark(io, "kbd.map");
	io_ints(io, k->map, 8);
	io_mark(io, "kbd.extkey");
	io_int(io, &k->extkey);
	io_int(io, &k->prfshift);
	io_ints(io, k->prfsh, 8);
	io_mark(io, "kbd.next");
	io_bytes(io, k->nxKeys, 8);
	io_u8(io, &k->nxCaps);
	io_u8(io, &k->nxSym);
	io_u16(io, &k->nxLast);
	io_bytes(io, k->nxDown, 64);
	for (i = 0; i < 4; i++) io_u16(io, &k->nxW[i]);
	io_int(io, &k->nxScan);
	io_int(io, &k->nxNmiDown);
	io_ll(io, &k->nxNmiAt);
	io_int(io, &k->nxNmiCut);
	io_mark(io, "kbd.combo");
	io_int(io, &k->cbLead);
	io_int(io, &k->cbLag);
	io_int(io, &k->cbWait);
	io_int(io, &k->cbRel);
	io_bytes(io, k->cbKeys, KEYSEQ_MAXLEN);
	io_bytes(io, k->cbThen, KEYSEQ_MAXLEN);
	io_mark(io, "kbd.typing");
	for (i = 0; i < KBD_TY_MODS; i++) {
		io_int(io, &k->tyMod[i].key);
		io_int(io, &k->tyMod[i].hid);
		io_bytes(io, k->tyMod[i].zx, KEYSEQ_MAXLEN);
	}
	for (i = 0; i < KBD_TY_KEYS; i++) {
		io_int(io, &k->tyKey[i].key);
		io_int(io, &k->tyKey[i].held);
		io_bytes(io, k->tyKey[i].zx, KEYSEQ_MAXLEN);
	}
	io_mark(io, "kbd.ghost");
	io_int(io, &k->gWiring);
	io_int(io, &k->joyMatrix);
	io_int(io, &k->ghost);		// the host's says: a guest's own setting waits for the session's end
	io_bytes(io, &k->jc[0][0][0], sizeof(k->jc));
	io_bytes(io, k->p3Down, 16);
	if (!io->w) k->gGen++;		// gMap is the host's no longer
	io_mark(io, "kbd.pcmode");
	io_int(io, &k->pcmode);
	io_int(io, &k->pcmodeovr);
	io_mark(io, "kbd.log");
	io_bytes(io, k->log, 16);
	io_u8(io, &k->logStart);
	io_u8(io, &k->logEnd);
	// a host's indexes: each one of the 16 bytes, or FF (logStart cleared, logEnd overflowed)
	if (((k->logStart > 15) && (k->logStart != 0xff)) || ((k->logEnd > 15) && (k->logEnd != 0xff))) {
		k->logStart = 0xff;	// cleared, and the end too: xt_log_clear leaves it
		k->logEnd = 0;
	}
	io_mark(io, "kbd.kent");
	io_entry(io, &k->kent);
	io_mark(io, "kbd.per");
	io_int(io, &k->per);
	io_mark(io, "kbd.kdel");
	io_int(io, &k->kdel);
	io_int(io, &k->kper);
}

// raised with any change to the fields below: builds of two versions refuse each other (np_print)
#define NP_HOLD_VER	6
#define NP_NMI_LEFT_MOST	(1LL << 32)	// ticks: far past the frames a click holds the button

static void io_hold(npIO* io, npHold* h) {
	int ver = NP_HOLD_VER;
	io_int(io, &ver);
	if (!io->w && (ver != NP_HOLD_VER)) {
		io->d->pos = io->d->len + 1;
		return;
	}
	io_kbd(io, &h->kbd);
	io_mark(io, "joy");
	io_ints(io, h->joy, 2);
	for (int j = 0; j < 2; j++) h->joy[j] &= XJ_ALL;	// from the wire: any value
	io_mark(io, "mouse");
	io_int(io, &h->mx);
	io_int(io, &h->my);
	io_u8(io, &h->mwheel);
	io_u8(io, &h->mbtn);
	io_mark(io, "nmi");
	io_int(io, &h->nmiKey);
	io_int(io, &h->nmiUp);
	io_ll(io, &h->nmiLeft);
	io_int(io, &h->nmiLine);
	if (!io->w) {		// from the wire: any value
		if ((h->nmiLeft < 0) || (h->nmiLeft > NP_NMI_LEFT_MOST)) h->nmiLeft = 0;
		h->nmiLine = !!h->nmiLine;
	}
	io_mark(io, "slots");
	for (int s = 0; s < NP_SLOTS; s++) {
		for (int j = 0; j < 2; j++) {
			io_u16(io, &h->mach.joy[s][j]);
			h->mach.joy[s][j] &= XJ_ALL;
		}
		io_u8(io, &h->mach.mbtn[s]);
	}
	io_mark(io, NULL);
}

// with part, each of its fields' own sum besides (np_sum_walk)
static void npr_hold_parts(npRec* r, Computer* comp, const npMach* m, npSumPart part, void* user) {
	npHold* h = (npHold*)malloc(sizeof(npHold));
	if (!h) return;
	np_hold_get(h, comp, m);
	npIO io = {r, NULL, part, user, NULL, 0};
	io_hold(&io, h);
	free(h);
}

void npr_hold(npRec* r, Computer* comp, const npMach* m) {
	npr_hold_parts(r, comp, m, NULL, NULL);
}

int np_hold_read(Computer* comp, npMach* m, const unsigned char* p, int len) {
	npHold* h = (npHold*)malloc(sizeof(npHold));
	if (!h) return 0;
	np_hold_get(h, comp, m);		// the pointers and the tape as they stand here
	npRd d = {p, len, 0};
	npIO io = {NULL, &d};
	io_hold(&io, h);
	int ok = !rd_broken(&d) && (d.pos == len);
	if (ok) {
		h->kbd.kent.name = "";
		np_hold_put(h, comp, m);
	}
	free(h);
	return ok;
}

#define NP_MIX_P	0x100000001b3ULL
#define NP_MIX_LANE(a, v)	do {(a) = ((a) ^ (v)) * NP_MIX_P; (a) ^= (a) >> 29;} while (0)

// The bytes into the hash, 8 at a time; a long run in four lanes of its own (a few MB
// of RAM a frame: the lanes do not wait on each other), folded into one at its end
static unsigned long long np_mix(unsigned long long h, const unsigned char* p, size_t n) {
	if (n >= 256) {
		unsigned long long a = h, b = h ^ 0x9e3779b97f4a7c15ULL, c = h ^ 0xc2b2ae3d27d4eb4fULL, d = h ^ 0x165667b19e3779f9ULL;
		while (n >= 32) {
			unsigned long long v[4];
			memcpy(v, p, 32);
			NP_MIX_LANE(a, v[0]);
			NP_MIX_LANE(b, v[1]);
			NP_MIX_LANE(c, v[2]);
			NP_MIX_LANE(d, v[3]);
			p += 32;
			n -= 32;
		}
		h = a;
		NP_MIX_LANE(h, b);
		NP_MIX_LANE(h, c);
		NP_MIX_LANE(h, d);
	}
	return x_mix64(h, p, n);
}

// The time the chips and the tape only counted, made into their ticks: when that is
// done is no part of the state - one count over a stretch comes out as the counts
// over its parts (ay_flush, tape_settle, the Next's UARTs and the GS's CPU run up to
// now: a frame run live leaves the GS at its last sample); and what the mixing works out
// from the state before it reads it, worked out (saa_settle)
static void np_sum_settle(Computer* comp) {
	aymChip* chip[4] = {comp->ts->chipA, comp->ts->chipB, comp->ts->chipC, comp->ts->chipD};
	for (int i = 0; i < 4; i++)
		if (chip[i] && (chip[i]->type != SND_NONE)) ay_flush(chip[i]);
	tape_settle(comp->tape);
	if ((comp->hw->id == HW_ZXNEXT) && comp->next) nx_uart_run(comp, nx_now(comp));
	if (comp->saa) saa_settle(comp->saa);
	if (comp->gs) gsFlush(comp->gs);
}

// memory into the sum; with part, also by 16K pages, each a part: "RAM 5"
static unsigned long long np_sum_mem(unsigned long long h, const char* what, const unsigned char* data, size_t size, npSumPart part, void* user) {
	char name[64];
	for (size_t at = 0; part && (at < size); at += 0x4000) {
		size_t n = (size - at < 0x4000) ? (size - at) : 0x4000;
		if (size > 0x4000) snprintf(name, sizeof(name), "%s %i", what, (int)(at / 0x4000));
		else snprintf(name, sizeof(name), "%s", what);
		part(user, name, x_mix64(X_MIX_SEED, data + at, n));
	}
	return np_mix(h, data, size);
}

#define NP_SUM_IDS	64		// the records' ids told apart by their how-manyth

typedef struct {
	npSumPart part;
	void* user;
	int at;				// the record being named, -1 none yet
	int nth;			// ...its how-manyth of its id
	char id[NP_SUM_IDS][5];		// the ids met so far
	int count[NP_SUM_IDS];
	int ids;
} npPartTo;

static void np_sum_field(void* user, int at, const char* rec, const char* key, unsigned long long h) {
	npPartTo* to = (npPartTo*)user;
	if (at != to->at) {
		int i = 0;
		to->at = at;
		while ((i < to->ids) && strcmp(to->id[i], rec)) i++;
		if (i < to->ids) {
			to->nth = ++to->count[i];
		} else if (i < NP_SUM_IDS) {
			snprintf(to->id[i], sizeof(to->id[i]), "%s", rec);
			to->count[i] = 0;
			to->ids++;
			to->nth = 0;
		} else {
			to->nth = NP_SUM_IDS + at;	// past the table: unique by place
		}
	}
	const int nth = to->nth;
	char name[300];
	if (nth) snprintf(name, sizeof(name), "%s#%i%s%s", rec, nth, *key ? "." : "", key);
	else snprintf(name, sizeof(name), "%s%s%s", rec, *key ? "." : "", key);
	to->part(to->user, name, h);
}

static npPartTo* np_part_to(npSumPart part, void* user) {
	npPartTo* to = part ? (npPartTo*)calloc(1, sizeof(npPartTo)) : NULL;
	if (to) {
		to->part = part;
		to->user = user;
		to->at = -1;
	}
	return to;
}

// one walk: the sum, and with part each part's own sum besides ("RAM 5", "CPU.regs", "hold.mouse")
static unsigned long long np_sum_walk(Computer* comp, const npMach* m, npSumPart part, void* user) {
	static npRec hold = {NULL, 0, 0};
	unsigned long long h = X_MIX_SEED;
	np_sum_settle(comp);
	h = np_sum_mem(h, "RAM", comp->mem->ramData, mem_ram_extent(comp->mem), part, user);
	if (comp->gs && comp->gs->enable && comp->gs->mem)
		h = np_sum_mem(h, "GS RAM", comp->gs->mem->ramData, mem_ram_extent(comp->gs->mem), part, user);
	if (comp->div && comp->div->model && comp->div->data)
		h = np_sum_mem(h, "divMMC RAM", comp->div->data, DIV_EE_SIZE + (size_t)comp->div->pages * 0x2000, part, user);
	npPartTo* to = np_part_to(part, user);
	h = szx_ext_sum(comp, h, to ? np_sum_field : NULL, to);
	free(to);
	npr_clear(&hold);
	npr_hold_parts(&hold, comp, m, part, user);
	return np_mix(h, hold.data, hold.len);
}

unsigned long long np_checksum(Computer* comp, const npMach* m) {
	return np_sum_walk(comp, m, NULL, NULL);
}

void np_checksum_parts(Computer* comp, const npMach* m, npSumPart part, void* user) {
	np_sum_walk(comp, m, part, user);
}

void np_ext_parts(Computer* comp, const unsigned char* file, size_t len, npSumPart part, void* user) {
	npPartTo* to = np_part_to(part, user);
	if (!to) return;
	if (file) szx_ext_sum_file(comp, file, len, np_sum_field, to);
	else szx_ext_sum_own(comp, np_sum_field, to);
	free(to);
}

// raised with a change to what np_sum_walk() sums besides the records' fields, or how
#define NP_SUM_VER	1

unsigned long long np_print(Computer* comp) {
	const int ver[2] = {NP_HOLD_VER, NP_SUM_VER};
	return x_mix64(szx_ext_print(comp), (const unsigned char*)ver, sizeof(ver));
}
