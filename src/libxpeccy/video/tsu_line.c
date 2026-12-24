#include "tsu_line.h"
#include "ts_gfx.h"

#include <string.h>

// Time is counted in 28 MHz clocks from the line's start, 4 a dot, c0..c3; the DRAM cycle
// of a dot is given away at its c3. The start of the next line, at the last clock,
// resets everything.
#define TSU_RESET	(TSU_DOTS * 4 - 1)
#define TSU_NEXT_LN	(TSU_RESET - 1)	// the tile map entries are the next line's from here on
#define TSU_NEVER	0x100000

// bandwidth by mode, video_mode.v: dots in a block, cycles the bitmap needs of it, dots
// the fetch goes ahead of the picture
static const unsigned char bmpBlk[4] = {8, 4, 2, 8};
static const unsigned char bmpNeed[4] = {1, 1, 1, 4};
static const unsigned char bmpAhead[4] = {18, 6, 4, 10};

// over the window and 4 dots past it (video_go, video_sync.v)
int tsu_bmp_words(const tsuBmp* b) {
	if (!b->on) return 0;
	int m = b->mode & 3;
	return (b->end - b->beg + 4 + bmpBlk[m] - 1) / bmpBlk[m] * bmpNeed[m];
}

static void bmp_window(const tsuBmp* b, int* from, int* to) {
	int d = bmpAhead[b->mode & 3] + b->xoff;
	*from = b->on ? (b->beg - d) : TSU_NEVER;
	*to = b->end - d + 4;
}

// The dots whose DRAM cycle neither the bitmap nor the CPU takes, in order (arbiter.v).
// What the TSU asks for changes nothing in it.
static int tsu_free_dots(const tsuLine* l, const tsuBmp* next, const uint64_t* cpu, short* dots) {
	int n = 0;
	int blk = 0, vid = 0, ask = 0;
	const tsuBmp* b = &l->bmp;
	int from, to;
	bmp_window(b, &from, &to);
	int h = l->beg - TSU_PRE;
	for (int i = 0; i < TSU_PRE + TSU_DOTS; i++, h++) {
		if (h == TSU_DOTS) {
			h = 0;
			b = next;
			bmp_window(b, &from, &to);
		}
		ask |= (cpu[i >> 6] >> (i & 63)) & 1;
		if (!blk) {
			if ((h >= from) && (h < to)) {
				blk = bmpBlk[b->mode & 3] - 1;
				vid = bmpNeed[b->mode & 3];
				if (ask) ask = 0; else vid--;
			} else if (ask) {
				ask = 0;
			} else if (i >= TSU_PRE) {
				dots[n++] = i - TSU_PRE;
			}
		} else {
			if (vid && ((vid == blk) || !ask)) vid--;
			else if (ask) ask = 0;
			else if (i >= TSU_PRE) dots[n++] = i - TSU_PRE;
			blk--;
		}
	}
	return n;
}

typedef struct {
	const tsuLine* l;
	unsigned short (*tmb)[4][64];
	tsuRun* run;
	int nfree, pos;			// free dots, the first not taken yet
	short dots[TSU_DOTS + 1];
	int ready;			// clock the renderer is done at
	int layAt[7];			// clock the layer chain comes to a layer, TM S0 T0 S1 T1 S2
	int layEnd[6];			// clock a layer is skipped from
	tsuTail out;			// what goes into the next line
} tsuState;

// the chain moves on to the layers whose predecessors are over
static void lay_chain(tsuState* s) {
	for (int i = 0; i < 6; i++) {
		int t = (s->layAt[i] > s->layEnd[i]) ? s->layAt[i] : s->layEnd[i];
		s->layAt[i + 1] = (t >= TSU_NEVER) ? TSU_NEVER : t + 1;
	}
}

static void lay_over(tsuState* s, int i, int clk) {
	if (s->layEnd[i] > clk + 1) s->layEnd[i] = clk + 1;
	lay_chain(s);
}

// the clock a layer's objects may go from
static inline int lay_active(const tsuState* s, int i) {
	return (s->layEnd[i] <= s->layAt[i]) ? TSU_NEVER : s->layAt[i] + 1;
}

typedef struct {
	int adr;
	short x;
	signed char step;
	unsigned char pal, words, lay;
} tsuObj;

static inline int dot_from(const tsuState* s, int pos, int dot) {
	while ((pos < s->nfree) && (s->dots[pos] < dot)) pos++;
	return pos;
}

static tsuOp* tsu_op(tsuState* s, int adr, int x, int step, int pal, int lay, int dots) {
	tsuOp* o = &s->run->ops[s->run->nops++];
	o->adr = adr;
	o->x = x;
	o->step = step;
	o->pal = pal;
	o->lay = lay;
	o->dots = dots;
	return o;
}

// The renderer gets an object at clock clk: its words take the free dots from there on. A word
// is drawn a dot after its own: one given 3 dots before the end is half in the next line's
// buffer, one given later is lost.
static void tsu_go(tsuState* s, const tsuObj* o, int clk) {
	int p = dot_from(s, s->pos, clk >> 2);
	int left = s->nfree - p;
	while (left && (s->dots[p + left - 1] > TSU_DOTS - 2)) left--;	// the last dot's is the reset's
	int n = (left < o->words) ? left : o->words;
	s->pos = p + n;
	int whole = n;
	while (whole && (s->dots[p + whole - 1] > TSU_DOTS - 4)) whole--;
	int half = (whole < n) && (s->dots[p + whole] == TSU_DOTS - 3);
	if (whole + half) tsu_op(s, o->adr, o->x, o->step, o->pal, o->lay, whole * 4 + half * 2);
	if (half) {
		s->out.spill = 2;
		s->out.sadr = ts_gfx_next(o->adr, whole * 2 + 1);
		s->out.sx = o->x + (whole * 4 + 2) * o->step;
		s->out.sstep = o->step;
		s->out.spal = o->pal;
	}
	if (n) {
		s->out.x = o->x + (whole + half) * 4 * o->step;
		s->out.step = o->step;
		s->out.pal = o->pal;
	}
	if ((n < o->words) || (whole + half < n) || half) s->run->cut = 1;
	s->ready = (n < o->words) ? TSU_NEVER : 4 * (s->dots[p + n - 1] + 1) + 2;
}

// An object waiting at the reset (asynchronous since 2023-07-06) is forgotten, but 17 words of
// its graphics still come: the next line begins with them, drawn on from where the object
// before stopped, in that one's palette.
static void tsu_caught(tsuState* s, const tsuObj* o) {
	s->run->cut = 1;
	if (!s->nfree || (s->dots[s->nfree - 1] != TSU_DOTS - 1)) return;
	s->out.words = 17;
	s->out.adr = o->adr;
}

typedef struct {
	int k;				// record
	int clk;			// clock its first word is looked at
	int lay;			// 0 1 2, 3: past S2
} tsuSpr;

// a sprite layer: its records up to the LEAP or the end of the file
static int spr_layer(tsuState* s, tsuSpr* r) {
	const tsuLine* l = s->l;
	while (r->clk <= TSU_RESET) {
		int i = 1 + 2 * r->lay;		// the layer in the chain
		if (r->k >= TSU_SPRITES) {
			for (int n = 1; n < 6; n += 2) lay_over(s, n, r->clk);
			r->lay = 3;
			return 1;
		}
		const unsigned char* p = l->sfile + r->k * TS_SPR_SIZE;
		int leap = p[1] & TS_SPR_LEAP;
		int row = (p[1] & TS_SPR_ACT) ? ts_spr_row(p, l->ln) : -1;
		if (row < 0) {
			r->k++;
			if (leap) {
				lay_over(s, i, r->clk++);
				r->lay++;
				return 1;
			}
			r->clk++;
			continue;
		}
		tsuObj o;
		int xf = p[3] & TS_SPR_XF;
		int w = ts_spr_w(p);
		int act = lay_active(s, i);
		int clk = r->clk + 3;
		o.words = w >> 2;
		o.step = xf ? -1 : 1;
		o.x = ts_spr_x(p) + (xf ? w - 1 : 0);
		o.pal = ts_spr_pal(p);
		o.lay = r->lay * 2;
		o.adr = ts_spr_line_adr(l->spage & 0xf8, p, row);
		if (clk < act) clk = act;
		if ((clk <= TSU_RESET) && ((s->ready >= TSU_RESET) || (clk == TSU_RESET))) {
			tsu_caught(s, &o);
			return 0;
		}
		if (clk < s->ready) clk = s->ready;
		if (clk >= TSU_RESET) break;
		tsu_go(s, &o, clk);
		r->k++;
		r->clk = clk + 2;
		if (leap) {
			lay_over(s, i, clk);
			r->lay++;
			return 1;
		}
	}
	s->run->cut = 1;
	return 0;
}

typedef struct {
	int lay;			// 0 1, 2: past T1
	int n;				// tile of the layer
	int clk;			// clock it is looked at
} tsuTile;

// the entry of a tile seen at clock clk
static int tile_entry(const tsuState* s, int lay, int n, int clk) {
	int ln = s->l->ln + (clk >= TSU_NEXT_LN);
	int y = (ln & 31) + (s->l->yo[lay] & 7);
	return s->tmb[lay][(y >> 3) & 3][((s->l->xo[lay] >> 3) + n) & 63];
}

static inline int tile_solid(const tsuState* s, int lay, int entry) {
	return !ts_cell_hole(s->l->tconfig, lay, entry);
}

static void tile_obj(const tsuState* s, int lay, int n, int ln, int entry, tsuObj* o) {
	const tsuLine* l = s->l;
	o->words = 2;
	o->step = (entry & 0x4000) ? -1 : 1;
	o->x = n * 8 - (l->xo[lay] & 7) + ((entry & 0x4000) ? 7 : 0);
	o->pal = ts_cell_pal(entry, l->pal[lay]);
	o->lay = lay * 2 + 1;
	o->adr = ts_cell_line_adr(l->gpage[lay] & 0xf8, entry, ln + l->yo[lay]);
}

// The empty tiles of a layer are passed over while the layers under it are still drawn;
// stops at the first one there is something to draw of
static void tile_scan(tsuState* s, tsuTile* t) {
	while ((t->lay < 2) && (t->clk <= TSU_RESET)) {
		if (t->n >= s->l->ntiles - 1) return;
		if (tile_solid(s, t->lay, tile_entry(s, t->lay, t->n, t->clk))) return;
		t->n++;
		t->clk++;
	}
}

// a tile seen in the reset's clock
static void tile_caught(tsuState* s, const tsuTile* t) {
	int entry = tile_entry(s, t->lay, t->n, TSU_RESET);
	tsuObj o;
	if ((lay_active(s, 2 + 2 * t->lay) > TSU_RESET) || !tile_solid(s, t->lay, entry)) return;
	tile_obj(s, t->lay, t->n, s->l->ln + 1, entry, &o);
	tsu_caught(s, &o);
}

// the layer's last tile is seen in the clock the layer ends in: drawn only if it can go at once
static void tile_end(tsuState* s, tsuTile* t) {
	int i = 2 + 2 * t->lay;
	int act = lay_active(s, i);
	int entry = tile_entry(s, t->lay, t->n, t->clk);
	tsuObj o;
	if ((t->clk >= act) && (t->clk >= s->ready) && tile_solid(s, t->lay, entry)) {
		tile_obj(s, t->lay, t->n, s->l->ln, entry, &o);
		tsu_go(s, &o, t->clk);
	}
	lay_over(s, i, t->clk);
	t->lay++;
	t->n = 0;
	t->clk += 2;
}

static int tile_layer(tsuState* s, tsuTile* t) {
	const tsuLine* l = s->l;
	int lay = t->lay;
	while (t->clk <= TSU_RESET) {
		tile_scan(s, t);
		if (t->clk > TSU_RESET) break;
		if (t->n >= l->ntiles - 1) {
			if (t->clk == TSU_RESET) {
				tile_caught(s, t);
				break;
			}
			tile_end(s, t);
			return 1;
		}
		int act = lay_active(s, 2 + 2 * lay);
		int clk = (act > s->ready) ? act : s->ready;
		if (clk < t->clk) clk = t->clk;
		clk += (clk - t->clk) & 1;		// a tile that waits is looked at every other clock
		tsuObj o;
		if (clk >= TSU_RESET) {
			// a hole of the next line's map is passed over in the last clock but one
			if (!((TSU_NEXT_LN - t->clk) & 1) && !tile_solid(s, lay, tile_entry(s, lay, t->n, TSU_NEXT_LN))) {
				t->n++;
				t->clk = TSU_RESET;
			}
			if (!((TSU_RESET - t->clk) & 1)) tile_caught(s, t);
			break;
		}
		tile_obj(s, lay, t->n, l->ln, tile_entry(s, lay, t->n, clk), &o);
		tsu_go(s, &o, clk);
		t->n++;
		t->clk = clk + 1;
	}
	s->run->cut = 1;
	return 0;
}

// the tile map read ahead: a word a free dot, and one more while its layer goes off
static void tsu_map_read(tsuState* s, int words) {
	if (s->nfree <= words) {
		s->pos = s->nfree;
		s->layEnd[0] = TSU_NEVER;
		lay_chain(s);
		return;
	}
	int dot = s->dots[words - 1];
	s->pos = words;
	if (s->dots[words] == dot + 1) s->pos++;
	lay_over(s, 0, 4 * (dot + 1) + 3);
}

void tsu_line_run(const tsuLine* l, const tsuBmp* next, const uint64_t* cpu,
		unsigned short tmb[2][4][64], const tsuTail* tail, tsuRun* run) {
	tsuState s;
	int tc = l->tconfig;
	s.l = l;
	s.tmb = tmb;
	s.run = run;
	s.pos = 0;
	s.ready = 0;
	s.nfree = tsu_free_dots(l, next, cpu, s.dots);
	run->nops = 0;
	run->cut = 0;
	s.out = *tail;
	s.out.words = 0;
	s.out.spill = 0;
	int map = ((tc & 0x20) ? 8 : 0) + ((tc & 0x40) ? 8 : 0);
	s.layAt[0] = 0;
	s.layEnd[0] = (map && l->prefetch) ? TSU_NEVER : 0;
	s.layEnd[1] = s.layEnd[3] = s.layEnd[5] = (tc & 0x80) ? TSU_NEVER : 0;
	s.layEnd[2] = (tc & 0x20) ? TSU_NEVER : 0;
	s.layEnd[4] = (tc & 0x40) ? TSU_NEVER : 0;
	lay_chain(&s);
	if (s.layEnd[0]) tsu_map_read(&s, map);
	if (tail->spill) tsu_op(&s, tail->sadr, tail->sx, tail->sstep, tail->spal, 0, tail->spill);
	if (tail->words) {
		// the first word was given before this line began
		int n = tail->words - 1;
		int left = s.nfree - s.pos;
		if (n > left) n = left;
		tsu_op(&s, tail->adr, tail->x, tail->step, tail->pal, 0, (n + 1) * 4);
		s.out.x = tail->x + (n + 1) * 4 * tail->step;
		s.pos += n;
		s.ready = n ? 4 * (s.dots[s.pos - 1] + 1) + 2 : 0;
	}
	tsuSpr r = {0, 1, 0};
	tsuTile t = {(tc & 0x20) ? 0 : 1, 0, 1};
	int ok = 1;
	for (int i = 1; ok && (i < 6); i++) {
		if (i & 1) {
			if ((tc & 0x80) && (r.lay == (i >> 1))) ok = spr_layer(&s, &r);
		} else if (tc & ((i == 2) ? 0x20 : 0x40)) {
			ok = tile_layer(&s, &t);
		}
	}
	run->tail = s.out;
}
