#include "bootmenu.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

#include "xcore.h"
#include "autostart.h"
#include "gamepad.h"
#include "log.h"
#include "pacing.h"
#include "rewind.h"
#include "sound.h"
#include "../ethread.h"
#include "../libxpeccy/filetypes/filetypes.h"
#include "../libxpeccy/trdosboot.h"

// a letter's columns, bit 0 the top, for codes 32 to 127: the usual 5x7 of LCD modules
static const unsigned char bmFont[96][5] = {
	{0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5f,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7f,0x14,0x7f,0x14},
	{0x24,0x2a,0x7f,0x2a,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
	{0x00,0x1c,0x22,0x41,0x00},{0x00,0x41,0x22,0x1c,0x00},{0x14,0x08,0x3e,0x08,0x14},{0x08,0x08,0x3e,0x08,0x08},
	{0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
	{0x3e,0x51,0x49,0x45,0x3e},{0x00,0x42,0x7f,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4b,0x31},
	{0x18,0x14,0x12,0x7f,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3c,0x4a,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
	{0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1e},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
	{0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
	{0x32,0x49,0x79,0x41,0x3e},{0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},
	{0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,0x09,0x09,0x09,0x01},{0x3e,0x41,0x49,0x49,0x7a},
	{0x7f,0x08,0x08,0x08,0x7f},{0x00,0x41,0x7f,0x41,0x00},{0x20,0x40,0x41,0x3f,0x01},{0x7f,0x08,0x14,0x22,0x41},
	{0x7f,0x40,0x40,0x40,0x40},{0x7f,0x02,0x0c,0x02,0x7f},{0x7f,0x04,0x08,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
	{0x7f,0x09,0x09,0x09,0x06},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
	{0x01,0x01,0x7f,0x01,0x01},{0x3f,0x40,0x40,0x40,0x3f},{0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},
	{0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7f,0x41,0x41,0x00},
	{0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7f,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
	{0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7f,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
	{0x38,0x44,0x44,0x48,0x7f},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7e,0x09,0x01,0x02},{0x18,0xa4,0xa4,0xa4,0x7c},
	{0x7f,0x08,0x04,0x04,0x78},{0x00,0x44,0x7d,0x40,0x00},{0x40,0x80,0x84,0x7d,0x00},{0x7f,0x10,0x28,0x44,0x00},
	{0x00,0x41,0x7f,0x40,0x00},{0x7c,0x04,0x18,0x04,0x78},{0x7c,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
	{0xfc,0x24,0x24,0x24,0x18},{0x18,0x24,0x24,0x24,0xfc},{0x7c,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
	{0x04,0x3f,0x44,0x40,0x20},{0x3c,0x40,0x40,0x20,0x7c},{0x1c,0x20,0x40,0x20,0x1c},{0x3c,0x40,0x30,0x40,0x3c},
	{0x44,0x28,0x10,0x28,0x44},{0x1c,0xa0,0xa0,0xa0,0x7c},{0x44,0x64,0x54,0x4c,0x44},{0x00,0x08,0x36,0x41,0x00},
	{0x00,0x00,0x7f,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x10,0x08,0x08,0x10,0x08},{0x00,0x18,0x18,0x00,0x00},
};

// whose menu it is, in its corner: 3x5 letters, a digit a row, 4 the left dot
#define BM_SIGN_W	27
static const char* const bmSign[] = {"55255", "65644", "74647", "34443", "34443", "55222", "02720"};	// XPECCY+

// dots
#define BM_LETTER	6
#define BM_ROW		10
#define BM_COL		(8 * BM_LETTER + 12)
#define BM_ROWS		14		// at most
#define BM_COLS		4		// seen at once
#define BM_LINE		14		// the line under the title
#define BM_TOP		19		// the list
#define BM_PREV		22		// the signs of more columns, from the right side
#define BM_NEXT		14
#define BM_SLIDE	7		// frames the cursor takes to the next file
#define BM_HOLD		16		// frames before a key held repeats, and between
#define BM_REPEAT	4
#define BM_MOUSE_Y	12		// mouse counts to the next file, and to the next column
#define BM_MOUSE_X	40

enum {BM_UP = 1, BM_DOWN = 2, BM_LEFT = 4, BM_RIGHT = 8, BM_PICK = 16, BM_LEAVE = 32, BM_ALL = 64};

struct bmRgb {
	int r, g, b;
};

// what the picture is made of besides the list and the machine's own
struct bmLook {
	int x, y, w, h, k;	// the panel, dots; lines a dot takes
	int sl, st;		// ...in the screen
	int cx, cy, sx;		// the cursor and the scroll
	int first, grey;
	unsigned color;
};

static struct {
	std::atomic<Computer*> comp {nullptr};	// null: closed
	unsigned gen = 0;		// the disk, and what has been written to it
	unsigned writes = 0;
	tdbFile list[128];
	int n = 0;
	bool all = false;		// code files too
	char title[12];
	int cols = 1, rows = 1;		// columns seen, files in each
	int total = 1;			// columns
	int cur = 0;
	int first = 0;			// the first column seen
	double x = 0, y = 0, sx = 0;		// the cursor among all the files, and what is scrolled off, dots
	double x0 = 0, y0 = 0, sx0 = 0;		// where the slide began
	int slide = 0;			// frames left of it
	int keys = 0;			// held at the last look
	int wait = 0;			// frames to the next repeat
	int done = 0;			// BM_PICK or BM_LEAVE: over once the key is up, or the machine would take it too
	int mx = 0, my = 0, mwheel = 0;		// the mouse's counters then
	int movX = 0, movY = 0;
	double smp = 0;			// samples to the next picture
	long long at = 0;		// when the last one was made
	int swaps = -1;			// bufSwaps of the picture with the menu
	long long tick = 0;		// the machine's time under it: a snapshot loaded moves it
	std::vector<unsigned char> under;	// the machine's own
	bmLook drawn;
	bool stale = true;		// the list or the machine's own is not the one drawn
	std::vector<uint8_t> cells;	// the screen's, 32 a row: 1 where the menu is
} bm;

int bootmenu_on() {
	return bm.comp ? 1 : 0;
}

const std::vector<uint8_t>* bootmenu_cells() {
	return (bm.comp && (bm.swaps == bufSwaps) && !bm.cells.empty()) ? &bm.cells : nullptr;
}

static bool bm_allowed(Computer* comp) {
	return tdb_held(comp) && !(rewind_wanted() && conf.emu.rewind.on);
}

static Floppy* bm_drive(Computer* comp) {
	return comp->dif->fdc->flp;
}

// THE KEYS: the machine's own, as they are mapped, so a joystick and the keyboard windows work too

static bool bm_key(Computer* comp, int row, int bit) {
	return !(comp->keyb->map[row] & (1 << bit));
}

// a gamepad as a cursor joystick: it presses 5 to 8 with no Caps Shift
static bool bm_cursor_pad() {
	return (conf.gpctrl->gpada->scheme() == GPS_CURSOR) || (conf.gpctrl->gpadb->scheme() == GPS_CURSOR);
}

static int bm_input(Computer* comp) {
	int k = 0;
	const bool caps = bm_key(comp, 7, 0);
	if (bm_key(comp, 5, 0)) k |= BM_UP;		// Q
	if (bm_key(comp, 6, 0)) k |= BM_DOWN;		// A
	if (bm_key(comp, 2, 1)) k |= BM_LEFT;		// O
	if (bm_key(comp, 2, 0)) k |= BM_RIGHT;		// P
	if (bm_key(comp, 0, 2) || bm_key(comp, 1, 0)) k |= BM_PICK;	// M, Enter
	if (bm_key(comp, 0, 0)) k |= caps ? BM_LEAVE : BM_PICK;		// Break, Space
	if (bm_key(comp, 7, 3)) k |= BM_ALL;		// C
	const bool d6 = bm_key(comp, 3, 4), d7 = bm_key(comp, 3, 3), d8 = bm_key(comp, 3, 2);
	if (caps || bm_cursor_pad()) {			// the cursor keys
		if (bm_key(comp, 4, 4)) k |= BM_LEFT;
		if (d6) k |= BM_DOWN;
		if (d7) k |= BM_UP;
		if (d8) k |= BM_RIGHT;
		if (!caps && bm_key(comp, 3, 0)) k |= BM_PICK;
	} else {					// the two Sinclair joysticks
		if (d6 || bm_key(comp, 4, 0)) k |= BM_LEFT;
		if (d7 || bm_key(comp, 4, 1)) k |= BM_RIGHT;
		if (d8 || bm_key(comp, 4, 2)) k |= BM_DOWN;
		if (bm_key(comp, 3, 1) || bm_key(comp, 4, 3)) k |= BM_UP;
		if (bm_key(comp, 3, 0) || bm_key(comp, 4, 4)) k |= BM_PICK;
	}
	int joy = comp->joy->state;
	if (comp->joyb->type == XJ_KEMPSTON2) joy |= comp->joyb->state;
	if (joy & XJ_UP) k |= BM_UP;
	if (joy & XJ_DOWN) k |= BM_DOWN;
	if (joy & XJ_LEFT) k |= BM_LEFT;
	if (joy & XJ_RIGHT) k |= BM_RIGHT;
	if (joy & XJ_FIRE) k |= BM_PICK;
	if (comp->mouse->lmb) k |= BM_PICK;
	if (comp->mouse->rmb) k |= BM_LEAVE;
	return k;
}

static void bm_mouse_here(Computer* comp) {
	bm.mx = comp->mouse->xpos;
	bm.my = comp->mouse->ypos;
	bm.mwheel = comp->mouse->wheel;
	bm.movX = bm.movY = 0;
}

// THE LIST

static void bm_target(double* x, double* y, double* sx) {
	*x = (bm.cur / bm.rows) * BM_COL;
	*y = (bm.cur % bm.rows) * BM_ROW;
	*sx = bm.first * BM_COL;
}

static void bm_go(int to, bool slide = true) {
	bm.cur = std::max(0, std::min(to, bm.n - 1));
	const int col = bm.cur / bm.rows;
	bm.first = std::max(col - bm.cols + 1, std::min(bm.first, col));
	bm.x0 = bm.x;
	bm.y0 = bm.y;
	bm.sx0 = bm.sx;
	bm.slide = slide ? BM_SLIDE : 0;
	if (!slide) bm_target(&bm.x, &bm.y, &bm.sx);
}

static bool bm_read(Computer* comp) {
	Floppy* flp = bm_drive(comp);
	tdbFile was = {};
	if (bm.n > 0) was = bm.list[bm.cur];
	const bool other = (bm.gen != flp->gen);
	bm.gen = flp->gen;
	bm.writes = flp->writes;
	bm.stale = true;
	bm.n = tdb_files(flp, bm.list, bm.all);
	if (bm.n < 1) return false;
	unsigned char sys[256];
	bm.title[0] = 0;
	if (diskGetSectorData(flp, 0, 9, sys, 256)) trd_label(sys, bm.title);
	if (!bm.title[0]) strcpy(bm.title, "TR-DOS");
	const int need = (bm.n + BM_ROWS - 1) / BM_ROWS;
	bm.cols = std::min(need, BM_COLS);
	bm.rows = (need > BM_COLS) ? BM_ROWS : (bm.n + bm.cols - 1) / bm.cols;
	bm.total = (bm.n + bm.rows - 1) / bm.rows;
	bm.first = 0;
	int cur = -1;
	for (int i = 0; i < bm.n; i++)
		if (!memcmp(bm.list[i].name, was.name, sizeof(was.name))) cur = i;
	if ((bm.done == BM_PICK) && (other || (cur < 0))) bm.done = 0;	// picked in another list
	bm_go(cur, false);
	return true;
}

static void bm_step(int key) {
	const int col = bm.cur / bm.rows;
	switch (key) {
		case BM_UP: bm_go((bm.cur > 0) ? bm.cur - 1 : bm.n - 1); break;
		case BM_DOWN: bm_go((bm.cur < bm.n - 1) ? bm.cur + 1 : 0); break;
		case BM_LEFT: if (col > 0) bm_go(bm.cur - bm.rows); break;
		case BM_RIGHT: if (col < bm.total - 1) bm_go(bm.cur + bm.rows); break;
	}
}

// false: a pick was made
static bool bm_look(Computer* comp) {
	int dx, dy;
	if (comp->keyb->cbWait) kbd_combo_sync(comp->keyb, comp->vid->nsPerFrame);	// a cursor key's second contact
	pad_mouse_frame(comp->vid->nsPerFrame, &dx, &dy);
	x_mouse_move(comp, dx, dy);
	const int keys = bm_input(comp);
	const int down = keys & ~bm.keys;
	const int move = BM_UP | BM_DOWN | BM_LEFT | BM_RIGHT;
	if (bm.done) {
		if (keys & (BM_PICK | BM_LEAVE)) return true;
		tdb_pick(comp, (bm.done == BM_PICK) ? &bm.list[bm.cur] : nullptr);
		return false;
	}
	bm.done = (down & BM_LEAVE) ? BM_LEAVE : (down & BM_PICK);
	if (bm.done) {
		bm.keys = keys;
		return true;
	}
	if (down & BM_ALL) {
		bm.all = !bm.all;
		bm_read(comp);
	}
	int go = down & move;
	if (go || ((keys ^ bm.keys) & move)) {
		bm.wait = BM_HOLD;
	} else if ((keys & move) && (--bm.wait <= 0)) {
		bm.wait = BM_REPEAT;
		go = keys & move;
	}
	for (int bit = BM_UP; bit <= BM_RIGHT; bit <<= 1)
		if (go & bit) bm_step(bit);
	bm.keys = keys;
	const Mouse* ms = comp->mouse;
	bm.movX += ms->xpos - bm.mx;
	bm.movY += ms->ypos - bm.my;
	int wheel = (signed char)(ms->wheel - bm.mwheel);
	bm.mx = ms->xpos;
	bm.my = ms->ypos;
	bm.mwheel = ms->wheel;
	int rows = -(bm.movY / BM_MOUSE_Y);		// its counter grows upwards
	const int cols = bm.movX / BM_MOUSE_X;
	bm.movY %= BM_MOUSE_Y;
	bm.movX %= BM_MOUSE_X;
	rows += wheel;
	if (rows) bm_go(bm.cur + rows);		// no wrap: a mouse overshoots
	if (cols) bm_step((cols > 0) ? BM_RIGHT : BM_LEFT);
	return true;
}

// THE PICTURE

static bmRgb bm_mix(bmRgb a, bmRgb b, double k) {
	return {(int)lround(a.r + (b.r - a.r) * k), (int)lround(a.g + (b.g - a.g) * k), (int)lround(a.b + (b.b - a.b) * k)};
}

static int bm_luma(bmRgb c) {
	return (c.r * 76 + c.g * 148 + c.b * 30) >> 8;		// the core's
}

static bmRgb bm_hsv(double h, double s, double v) {
	const QColor c = QColor::fromHsvF(h, std::min(s, 1.0), std::min(v, 1.0));
	return {c.red(), c.green(), c.blue()};
}

struct bmCanvas {
	unsigned char* img;
	int line;		// bytes of a line
	int k;			// lines a dot takes
	int x0, x1;		// the text and the cursor are cut to these
	bmRgb get(int x, int y) const {
		const unsigned char* p = img + y * k * line + x * 8;
		return {p[0], p[1], p[2]};
	}
	void put(int x, int y, bmRgb c) const {
		for (int j = 0; j < k; j++) {
			unsigned char* p = img + (y * k + j) * line + x * 8;
			p[0] = p[4] = c.r;
			p[1] = p[5] = c.g;
			p[2] = p[6] = c.b;
		}
	}
	// picked: the color over the cursor, whose corner is cx, cy
	void text(int x, int y, const char* s, int n, bmRgb c, bmRgb picked, int cx, int cy) const {
		for (int i = 0; (i < n) && s[i]; i++, x += BM_LETTER) {
			const int ch = (unsigned char)s[i];
			const unsigned char* f = bmFont[((ch >= 32) && (ch < 127)) ? ch - 32 : 95];
			for (int a = 0; a < 5; a++)
				for (int b = 0; b < 8; b++)
					if ((f[a] & (1 << b)) && (x + a >= x0) && (x + a < x1)) {
						const bool on = (x + a >= cx) && (x + a < cx + BM_COL) && (y + b >= cy) && (y + b < cy + BM_ROW);
						put(x + a, y + b, on ? picked : c);
					}
		}
	}
	void text(int x, int y, const char* s, int n, bmRgb c) const {
		text(x, y, s, n, c, c, 0, 0);
	}
	void sign(int x, int y, bmRgb c) const {
		for (const char* f : bmSign) {
			for (int b = 0; b < 5; b++)
				for (int a = 0; a < 3; a++)
					if ((f[b] - '0') & (4 >> a)) put(x + a, y + b, c);
			x += 4;
		}
	}
};

static bmLook bm_now(Computer* comp) {
	const Video* vid = comp->vid;
	bmLook l;
	l.w = bm.cols * BM_COL + 8;
	l.h = bm.rows * BM_ROW + 29;
	l.k = vid->linedbl ? 2 : 1;
	l.x = std::max(0, vid->bord.x + (vid->scrn.x - l.w) / 2);
	l.y = std::max(0, vid->bord.y + (vid->scrn.y - l.h) / 2);
	if ((l.x + l.w > vid->full.x) || (l.y + l.h > vid->full.y)) l.w = 0;	// no room
	l.sl = l.x - vid->bord.x;
	l.st = l.y - vid->bord.y;
	l.sx = (int)lround(bm.sx);
	l.cx = l.x + 4 + (int)lround(bm.x) - l.sx;
	l.cy = l.y + BM_TOP + (int)lround(bm.y);
	l.first = bm.first;
	l.grey = greyScale;
	l.color = conf.bootColor.rgb();
	return l;
}

static void bm_draw(const bmLook& l) {
	const QColor col(l.color);
	const double h = std::max(col.hsvHueF(), decltype(col.hsvHueF())(0));	// -1: a grey
	const double s = col.hsvSaturationF();
	const double v = col.valueF();
	bmRgb cursor = {col.red(), col.green(), col.blue()};
	bmRgb panel = bm_hsv(h, s * 1.33, v * 0.376);
	bmRgb edge = bm_hsv(h, s * 0.67, 1.0);
	bmRgb ink = {236, 242, 255};
	bmRgb picked = (bm_luma(cursor) > 150) ? bm_mix(panel, {0, 0, 0}, 0.5) : ink;
	if (l.grey)
		for (bmRgb* c : {&cursor, &panel, &edge, &ink, &picked}) c->r = c->g = c->b = bm_luma(*c);

	const int x = l.x, y = l.y, w = l.w, ht = l.h;
	bm.cells.assign(32 * 24, 0);
	if (!w) return;
	for (int i = 0; i < 32 * 24; i++) {
		const int cx = (i & 31) * 8, cy = (i >> 5) * 8;
		bm.cells[i] = (cx + 8 > l.sl) && (cx < l.sl + w) && (cy + 8 > l.st) && (cy < l.st + ht);
	}
	bmCanvas cv;
	cv.img = bufimg;
	cv.line = bytesPerLine;
	cv.k = l.k;
	for (int j = y; j < y + ht; j++) {
		for (int i = x; i < x + w; i++) {
			const bool out = (i == x) || (i == x + w - 1) || (j == y) || (j == y + ht - 1);
			cv.put(i, j, out ? edge : bm_mix(cv.get(i, j), panel, 0.8));
		}
	}
	cv.x0 = x + 4;
	cv.x1 = x + w - 4;
	for (int i = x + 5; i < x + w - 5; i++)
		cv.put(i, y + BM_LINE, bm_mix(panel, edge, 0.45));
	cv.sign(x + w - 3 - BM_SIGN_W, y + ht - 8, edge);
	cv.text(x + 10, y + 4, bm.title, (w - 14) / BM_LETTER, edge);
	if (l.first > 0) cv.text(x + w - BM_PREV, y + 4, "<", 1, edge);
	if (l.first + bm.cols < bm.total) cv.text(x + w - BM_NEXT, y + 4, ">", 1, edge);
	for (int j = l.cy; j < l.cy + BM_ROW; j++)
		for (int i = std::max(l.cx, cv.x0); i < std::min(l.cx + BM_COL, cv.x1); i++)
			cv.put(i, j, bm_mix(cv.get(i, j), cursor, 0.9));
	for (int i = 0; i < bm.n; i++) {
		const int tx = x + 10 + (i / bm.rows) * BM_COL - l.sx;
		if ((tx + BM_COL < x) || (tx > x + w)) continue;
		cv.text(tx, y + BM_TOP + 1 + (i % bm.rows) * BM_ROW, (const char*)bm.list[i].name, 8, ink, picked, l.cx, l.cy);
	}
}

static void bm_drawn(Computer* comp, void*) {
	vid_set_nodraw(comp->vid, 0);		// fast mode may have left it off
}

// the machine's next picture under the menu, the machine as it was; also after someone else drew
static void bm_under(Computer* comp, void (*prep)(Computer*, void*) = bm_drawn) {
	const int size = vid_raster_bytes(comp->vid);
	Video* vid = comp->vid;
	const int nodraw = vid->nodraw, nodrawNext = vid->nodrawNext;	// not in the state
	const int drawn = emu_draw_ahead(comp, prep, nullptr);
	vid->nodraw = nodraw;
	vid->nodrawNext = nodrawNext;
	// not possible, with a tape on: the last one, and bufimg only before the menu is in it
	if (drawn || ((int)bm.under.size() != size)) bm.under.assign(bufimg, bufimg + size);
	bm.tick = comp->tickTotal;
}

static bool bm_fits(Computer* comp) {
	return (bufSwaps == bm.swaps) && (comp->tickTotal == bm.tick) && ((int)bm.under.size() == vid_raster_bytes(comp->vid));
}

static void bm_compose(const bmLook& l) {
	memcpy(bufimg, bm.under.data(), bm.under.size());
	bm_draw(l);
	bm.drawn = l;
	bm.stale = false;
}

// A new picture each time, mostly the same one: the looks go by its number
static void bm_picture(Computer* comp) {
	if (!bm_fits(comp)) {
		bm_under(comp);
		bm.stale = true;
	}
	if (bm.slide > 0) {
		double x, y, sx;
		bm_target(&x, &y, &sx);
		bm.slide--;
		const double left = pow((double)bm.slide / BM_SLIDE, 3);	// fast, then slower
		bm.x = x + (bm.x0 - x) * left;
		bm.y = y + (bm.y0 - y) * left;
		bm.sx = sx + (bm.sx0 - sx) * left;
	}
	const bmLook l = bm_now(comp);
	if (bm.stale || memcmp(&l, &bm.drawn, sizeof(l))) bm_compose(l);
	bm.swaps = ++bufSwaps;
}

bool bootmenu_redraw(Computer* comp, void (*prep)(Computer*, void*)) {
	if ((bm.comp != comp) || !bm_allowed(comp)) return false;	// a pause closes no menu
	bm_under(comp, prep);
	bm_compose(bm_now(comp));
	bm.swaps = bufSwaps;
	return true;
}

// OPEN AND CLOSED

static void bm_close(Computer* comp) {
	if ((bm.comp == comp) && bm_fits(comp)) memcpy(bufimg, bm.under.data(), bm.under.size());
	bm.comp = nullptr;
}

void bootmenu_open(Computer* comp) {
	if (bm.comp || !bm_allowed(comp) || autostart_busy()) return;
	bm.n = 0;
	bm.all = false;
	bm.done = 0;
	bm.under.clear();
	if (!bm_read(comp)) {
		tdb_pick(comp, nullptr);	// the disk was taken out or changed meanwhile
		return;
	}
	bm.comp = comp;
	bm.keys = bm_input(comp);		// the Enter of RUN is still down
	bm.wait = BM_HOLD;
	bm_mouse_here(comp);
	bm.smp = 0;
	bm.at = 0;
	bm.swaps = -1;
	xlog(XLG_FILE, XLL_INFO, "TR-DOS disk with no boot: menu, %i files", bm.n);
}

// the columns seen, one on; the cursor stays in them
static void bm_scroll(int by) {
	bm.first = std::max(0, std::min(bm.first + by, bm.total - bm.cols));
	const int col = bm.cur / bm.rows;
	const int to = std::max(bm.first, std::min(col, bm.first + bm.cols - 1));
	bm_go(bm.cur + (to - col) * bm.rows);
}

bool bootmenu_point(Computer* comp, int x, int y, int act, int steps) {
	if (!bm.comp) return false;
	emu_lock();
	bool on = false;
	int w = 0;
	if ((bm.comp == comp) && bm_allowed(comp)) {
		const bmLook l = bm_now(comp);
		x -= l.x;
		y -= l.y;
		w = l.w;
		on = (x >= 0) && (x < w) && (y >= 0) && (y < l.h);
	}
	if (on && !bm.done) {
		const int col = (x - 4) / BM_COL, row = (y - BM_TOP) / BM_ROW;
		int at = -1;
		if ((x >= 4) && (col < bm.cols) && (y >= BM_TOP) && (row < bm.rows)) at = (bm.first + col) * bm.rows + row;
		if (at >= bm.n) at = -1;
		if (act == BMP_WHEEL) {
			if (steps) bm_go(bm.cur + steps);
		} else if (at >= 0) {
			if (at != bm.cur) bm_go(at);
			if (act == BMP_CLICK) bm.done = BM_PICK;
		} else if ((act == BMP_CLICK) && (y <= BM_LINE)) {
			if (x >= w - BM_NEXT - 1) bm_scroll(1);
			else if (x >= w - BM_PREV - 4) bm_scroll(-1);
		}
	}
	emu_unlock();
	return on;
}

int bootmenu_play(Computer* comp, bool each) {
	if (!bm.comp) return 0;
	if ((comp != bm.comp) || !bm_allowed(comp)) {
		bm_close(comp);
		return 0;
	}
	const long long now = paceClockNs();
	if (!each && conf.emu.fast) {		// fast forward: at the machine's pace all the same
		if (now - bm.at < comp->vid->nsPerFrame) return 1;
	} else if (!each) {
		if (bm.smp-- > 0) {
			snd_put(sndPair());
			return 1;
		}
		bm.smp += conf.snd.rate / comp_fps(comp);
	}
	bm.at = now;
	if ((bm_drive(comp)->gen != bm.gen) || (bm_drive(comp)->writes != bm.writes)) {
		if (!bm_read(comp)) {
			tdb_pick(comp, nullptr);
			bm_close(comp);
			return 0;
		}
	}
	if (!bm_look(comp)) {
		bm_close(comp);
		return 0;
	}
	bm_picture(comp);
	return 2;
}
