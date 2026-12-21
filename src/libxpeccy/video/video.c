#include <stdio.h>
#include "../xlog.h"
#include <string.h>
#include <math.h>

#include <assert.h>

#include "video.h"

#define SCRBUF_SIZE	2048*768*4

int bytesPerLine = 768;
int greyScale = 0;
int noflic = 0;
int noflicMode = 3;		// AF_3C_ADAPTIVE
float noflicGamma = 2.2f;
int noflicAhead = 1;

static unsigned char bufa[SCRBUF_SIZE];
static unsigned char bufb[SCRBUF_SIZE];
unsigned char* scrimg = bufa;			// current screen (raw/bw)
unsigned char* bufimg = bufb;			// previous screen (mixed)
static int curbuf = 0;
int bufSwaps = 0;
int bufSize = 3;

// the layer masks of bufa and bufb (video.h)
static unsigned char maska[SCRBUF_SIZE / 4];
static unsigned char maskb[SCRBUF_SIZE / 4];
int vidLayerMask = 0;

unsigned char* vid_mask_of(const unsigned char* img) {
	return (img == bufa) ? maska : maskb;
}

// turned on: what was drawn without it is not known to be readable
void vid_layer_mask(int on) {
	if (on && !vidLayerMask) {
		memset(maska, VID_MASK_OTHER, sizeof(maska));
		memset(maskb, VID_MASK_OTHER, sizeof(maskb));
	}
	vidLayerMask = on ? 1 : 0;
}

void vid_buf_get(vBufState* s) {
	s->scr = scrimg;
	s->buf = bufimg;
	s->cur = curbuf;
	s->swaps = bufSwaps;
}

void vid_buf_set(const vBufState* s) {
	scrimg = s->scr;
	bufimg = s->buf;
	curbuf = s->cur;
	bufSwaps = s->swaps;
}

// Ring buffer is used for antiflicker to store the history of frames.
// At least 5 frames are required to perform basic 3-Color mode detection.
#define RING_FRAMES 5
unsigned char pscr[SCRBUF_SIZE*RING_FRAMES] __attribute__((aligned(4)));

typedef void(*cbdot)(Video*, unsigned char);

static int32_t outcol;

// The buffer holds the whole raster at 2 pixels per dot, so a dot always lands
// at the same place whatever part of it is on screen. Cutting to the shown
// frame is the drawing side's job (MainWin::uploadFrame).

inline void vid_dot_full(Video* vid, unsigned char idx) {
	if (vid->nodraw) return;
	outcol = greyScale ? vid->gpal[idx] : vid->pal[idx];
	*(int32_t*)(vid->ray.ptr) = outcol;
	*(int32_t*)(vid->ray.ptr + 4) = outcol;
	vid->ray.ptr += 8;
}

inline void vid_dot_half(Video* vid, unsigned char idx) {
	if (vid->nodraw) return;
	outcol = greyScale ? vid->gpal[idx] : vid->pal[idx];
	*(int32_t*)(vid->ray.ptr) = outcol;
	vid->ray.ptr += 4;
}

// k dots of one colour, the way vid_dot_full() puts them out
static void vid_fill_dots(Video* vid, unsigned char idx, int k) {
	int32_t c = greyScale ? vid->gpal[idx] : vid->pal[idx];
	unsigned char* ptr = vid->ray.ptr;
	outcol = c;
	while (k-- > 0) {
		*(int32_t*)ptr = c;
		*(int32_t*)(ptr + 4) = c;
		ptr += 8;
	}
	vid->ray.ptr = ptr;
}

// Black out both image buffers. Wanted when the machine changes: the buffers
// are shared by every machine and read back with the current one's row length,
// so a frame left there by the machine before would come out skewed. Black is
// what a machine that has drawn nothing yet should show, and that is also the
// answer when it cannot be asked to draw - while the debugger holds it, say.
void vid_clear_image(void) {
	int32_t* pa = (int32_t*)scrimg;
	int32_t* pb = (int32_t*)bufimg;
	int cnt = bufSize / (int)sizeof(int32_t);
	while (cnt-- > 0) {
		*pa++ = 0xff000000;
		*pb++ = 0xff000000;
	}
}

// end of a raster line: move to the next row of the buffer
void vid_line(Video* vid) {
	if (vid->linedbl && !vid->nodraw) {
		memcpy(vid->ray.lptr + bytesPerLine, vid->ray.lptr, bytesPerLine);
		vid->ray.lptr += bytesPerLine;
	}
	vid->ray.lptr += bytesPerLine;
	vid->ray.ptr = vid->ray.lptr;
}

void vid_frame(Video* vid) {
	// an undrawn frame keeps the buffers where they are, so the last picture drawn
	// stays in bufimg for as long as the drawing is off
	if (!vid->debug && !vid->nodraw) {
		scrimg = curbuf ? bufb : bufa;
		bufimg = curbuf ? bufa : bufb;
		curbuf = !curbuf;
		bufSwaps++;
	}
	vid->ray.lptr = scrimg;
	vid->ray.ptr = scrimg;
	vid->newFrame = 1;
	vid->xirq(IRQ_VID_FRAME, vid->xptr);
}

Video* vidCreate(cbxrd cb, cbirq ci, void* dptr) {
	Video* vid = (Video*)malloc(sizeof(Video));
	memset(vid,0x00,sizeof(Video));
	vid->mrd = cb;
	vid->xirq = ci;
	vid->xptr = dptr;
	vid_set_dot_ns(vid, 150);
	vid->snowLow = -1;
	vid->nodrawNext = -1;
	vid->flashShow = -1;
	vid->res.x = -1;
	vid->res.y = -1;
	vid_set_mode(vid, VID_UNKNOWN);
	vLayout vlay = {{448,320},{74,48},{64,32},{256,192},{0,0},64};
	vid_set_layout(vid, &vlay);
	vid->inten = 0x01;		// FRAME INT for all

	vid->ula = ula_create();

	vid_set_border(vid, VID_BRD_FULL);

	vid->brdstep = 1;
	vid->nextbrd = 0;
	vid->vidPage = 5;
	vid->fcnt = 0;

	vid->nsDrawFixed = 0;
	vid->nsOwedFixed = 0;
	vid->ray.x = 0;
	vid->ray.y = 0;
	vid->idx = 0;

	vid->ray.ptr = scrimg;
	vid->ray.lptr = scrimg;

	return vid;
}

void vidDestroy(Video* vid) {
	ula_destroy(vid->ula);
	free(vid);
}

// The one place the dot period is set. nsPerDotFixed keeps the fraction, and
// is what the ray steps by.
void vid_set_dot_ns(Video* vid, double nspd) {
	vid_unlazy(vid);			// dots counted so far are of the old length
	vid->nsPerDotExact = nspd;
	vid->nsPerDotFixed = NSD_TO_FIXED(nspd);
	if (vid->nsPerDotFixed < 1)
		vid->nsPerDotFixed = 1;		// never let vid_sync_fixed spin forever
	vid->nsCalmFixed = vid->nsPerDotFixed;
	vid->tickWhole = 0;			// until the tick is worked out again from it
}

void vid_upd_timings(Video* vid, double nspd) {
	// nsPerFrame is rounded once from the precise nspd, not multiplied up
	// from a rounded dot period, so it does not inherit its error.
	vid_set_dot_ns(vid, nspd);
	vid->nsPerFrame = (int)llround(nspd * vid->full.x * vid->full.y);
}

// TODO: for zx only?
void vid_reset(Video* vid) {
	int i;
	for (i = 0; i<16; i++) {
		vid_reset_col(vid, i);
	}
	vid->ula->active = 0;
	vid->vidPage = 5;
	vid->nsDrawFixed = 0;
	vid->nsOwedFixed = 0;
	vid->clkFixed = 0;
	vid->stepFixed = 0;
	vid->nsCalmFixed = vid->nsPerDotFixed;
//	vidSetMode(vid, VID_NORMAL);
}

// a dot count wrapped into one frame; C keeps the sign of %
static int vid_wrap(Video* vid, int dots) {
	dots %= vid->dotPerFrame;
	return (dots < 0) ? dots + vid->dotPerFrame : dots;
}

// Put the ray this many dots after the INT. intp is counted from the blanking
// edges (xb/yb), not from the top-left of the raster, so every counter vid_tick()
// keeps is worked out from that one position: the INT fires on xb/yb, and a
// stale pair fires it at the old place, or at once.
void vid_set_ray(Video* vid, int dots) {
	vid_unlazy(vid);
	int fx = vid->full.x;
	int b = vid_wrap(vid, vid->intp.y * fx + vid->intp.x + dots);
	vid->ray.yb = b / fx;
	vid->ray.xb = b % fx;
	// xb/yb restart where the ray reaches vend.x on line vend.y - 1
	int p = vid_wrap(vid, b + (vid->vend.y - 1) * fx + vid->vend.x);
	vid->ray.y = p / fx;
	vid->ray.x = p % fx;
	vid->hblank = (vid->ray.x >= vid->vend.x);
	vid->vblank = (vid->ray.y >= vid->vend.y);
	vid->hbrd = (vid->ray.x < vid->bord.x) || (vid->ray.x >= vid->send.x);
	vid->vbrd = (vid->ray.y < vid->bord.y) || (vid->ray.y >= vid->send.y);
	vid->ray.lptr = scrimg + vid->ray.y * bytesPerLine;
	vid->ray.ptr = vid->ray.lptr + vid->ray.x * 8;
}

// How many dots the ray is past the INT, the other way round from vid_set_ray()
int vid_ray_dots(Video* vid) {
	vid_unlazy(vid);
	int fx = vid->full.x;
	return vid_wrap(vid, (vid->ray.yb - vid->intp.y) * fx + vid->ray.xb - vid->intp.x);
}

// Border shown on each side, in dots and lines. The frame is the same size on
// every machine (256x192 screen plus these), so the picture does not jump when
// profiles are switched. Every ZX layout has at least 48 dots/lines of border
// on all four sides, so nothing up to VID_BRD_FULL needs padding.
// Overscan asks for more than any raster has, so the clamp below settles it.
static const vCoord brdMargin[] = {
	{0, 0},			// VID_BRD_NONE		256x192
	{8, 8},			// VID_BRD_TINY		272x208
	{16, 16},		// VID_BRD_SMALL	288x224
	{32, 24},		// VID_BRD_MEDIUM	320x240
	{48, 48},		// VID_BRD_FULL		352x288
	{0x7fff, 0x7fff}	// VID_BRD_OVERSCAN	as much as there is
};

// The shown frame, without changing anything: the screen in the middle, that
// mode's border around it, clamped to what the raster holds. A layout with
// less border than the mode asks for (a hand-made one - no shipped machine is
// like that) gets a smaller frame rather than black bars.
// the border the raster has beside the screen, whichever side has less of it
static int brd_max_x(Video* vid) {
	int mx = vid->bord.x;					// border left of the screen
	if (vid->full.x - vid->send.x < mx)			// ...and right of it
		mx = vid->full.x - vid->send.x;
	return mx;
}

// The border a mode asks for on this machine, clamped to what the raster has.
// A layout with less border than the mode wants (a hand-made one - no shipped
// machine is like that) gets a smaller frame rather than black bars.
static vCoord brd_margin(Video* vid, int mode) {
	vCoord mrg;
	if (mode < vid->brdmin) mode = vid->brdmin;
	mrg.x = brd_max_x(vid);
	mrg.y = vid->bord.y;					// border above the screen
	if (vid->full.y - vid->send.y < mrg.y)			// ...and below it
		mrg.y = vid->full.y - vid->send.y;
	if (brdMargin[mode].x < mrg.x) mrg.x = brdMargin[mode].x;
	if (brdMargin[mode].y < mrg.y) mrg.y = brdMargin[mode].y;
	return mrg;
}

// the shown frame: the screen with that much border around it
static void vid_crop_margin(Video* vid, vCoord mrg) {
	vid->lcut.x = vid->bord.x - mrg.x;
	vid->lcut.y = vid->bord.y - mrg.y;
	vid->rcut.x = vid->send.x + mrg.x;
	vid->rcut.y = vid->send.y + mrg.y;
	vid->vsze.x = vid->rcut.x - vid->lcut.x;
	vid->vsze.y = vid->rcut.y - vid->lcut.y;
}

// size of the frame a mode gives on this machine, changing nothing
vCoord vid_crop_size(Video* vid, int mode) {
	vCoord sze, mrg;
	mrg = brd_margin(vid, mode);
	sze.x = vid->scrn.x + 2 * mrg.x;
	sze.y = vid->scrn.y + 2 * mrg.y;
	return sze;
}

// A fitted picture rarely has the room's shape: on a 16:9 screen there is room
// to spare on the sides, in a tall window above and below. Show border there
// instead of black, up to the full border - the screen stays in the middle and
// a dot keeps its shape, there is simply more border on show. Past the full
// border (the overscan, where border effects end ragged) only when overscan is
// the size asked for, or the least the machine shows. Never smaller than the
// border size asks for. wid, hei: the frame wanted, in dots (0: as it is); an
// odd one is rounded up, the caller cuts the picture at the room's edge.
static vCoord brd_widen_margin(Video* vid, int mode, int wid, int hei) {
	vCoord mrg;
	vCoord cap;
	int m;
	mrg = brd_margin(vid, mode);
	cap = brd_margin(vid, (mode > VID_BRD_FULL) ? mode : VID_BRD_FULL);
	m = (wid - vid->scrn.x + 1) / 2;
	if (m > cap.x) m = cap.x;
	if (m > mrg.x) mrg.x = m;
	m = (hei - vid->scrn.y + 1) / 2;
	if (m > cap.y) m = cap.y;
	if (m > mrg.y) mrg.y = m;
	return mrg;
}

void vid_widen_crop(Video* vid, int wid, int hei) {
	vid_crop_margin(vid, brd_widen_margin(vid, vid->brdmode, wid, hei));
}

// the frame vid_widen_crop() would give with a border mode, changing nothing
vCoord vid_widen_size(Video* vid, int mode, int wid, int hei) {
	vCoord sze, mrg;
	mrg = brd_widen_margin(vid, mode, wid, hei);
	sze.x = vid->scrn.x + 2 * mrg.x;
	sze.y = vid->scrn.y + 2 * mrg.y;
	return sze;
}

void vid_upd_crop(Video* vid) {
	vid_crop_margin(vid, brd_margin(vid, vid->brdmode));
}

// new layout:
// [ bord ][ scr ][ ? ][ blank ]
// [ <--------- full --------> ]
// ? = brdr = full - bord - scr - blank
void vid_upd_layout(Video* vid) {
	vid->tslKey = -1;		// vend moves: tslUpdatePorts re-centers off it
	vid->vend.x = vid->full.x - vid->blank.x;		// visible right dot
	vid->vend.y = vid->full.y - vid->blank.y;		// visible bottom line
	vid->send.x = vid->bord.x + vid->scrn.x;		// screen end column
	vid->send.y = vid->bord.y + vid->scrn.y;		// screen end line
	vid_upd_crop(vid);
	// what is drawn: the most any border size shows (Overscan's frame), so a border
	// change touches nothing the machine draws and shows a drawn picture, paused too
	vCoord m = brd_margin(vid, VID_BRD_OVERSCAN);
	vid->dlt.x = vid->bord.x - m.x;
	vid->dlt.y = vid->bord.y - m.y;
	vid->drb.x = vid->send.x + m.x;
	vid->drb.y = vid->send.y + m.y;
	vid->dotPerFrame = vid->full.y * vid->full.x;
	vid_upd_timings(vid, vid->nsPerDotExact);
}

void vid_set_layout(Video* vid, vLayout* lay) {
	vid_still_break(vid);
	vid_unlazy(vid);
	vid->full = lay->full;
	vid->bord = lay->bord;
	vid->blank = lay->blank;
	vid->scrn = lay->scr;
	vid->intp = lay->intpos;
	vid->intsize = lay->intSize;
	vid_upd_layout(vid);
	vid_int_place(vid);
}

// intAt = the pin (intp) + intLag dots, wrapping into the next frame; a pin outside the frame never fires.
void vid_int_place(Video* vid) {
	vid->intSkip = 0;
	vid->nsCalmFixed = vid->nsPerDotFixed;		// a lazy run counted to the old point stops here
	vid->intAt = vid->intp;
	if ((vid->intp.x >= vid->full.x) || (vid->intp.y >= vid->full.y) || !vid->intLag) return;
	vid->intAt.x += vid->intLag;
	if (vid->intAt.x >= vid->full.x) {
		vid->intAt.x -= vid->full.x;
		vid->intAt.y = (vid->intAt.y + 1) % vid->full.y;
	}
}

void vid_set_int_pos(Video* vid, int x, int y) {
	vid->intp.x = x;
	vid->intp.y = y;
	vid_int_place(vid);
}

// Only places the point: a switch while the machine runs goes through vid_int_moved() too.
void vid_set_int_lag(Video* vid, int lag) {
	if (lag == vid->intLag) return;
	vid->intLag = lag;
	vid_int_place(vid);
}

// intAt moved from old with the ray running: one INT a frame, compared round the frame.
void vid_int_moved(Video* vid, vCoord old) {
	if (!(vid->inten & 1) || vid->intFRAME) return;
	long long fx = vid->full.x;
	long long fr = fx * vid->full.y;
	long long pos = vid->ray.yb * fx + vid->ray.xb;
	long long o = old.y * fx + old.x;
	long long n = vid->intAt.y * fx + vid->intAt.x;
	long long d = ((n - o) % fr + fr) % fr;
	if (d > fr / 2) d -= fr;
	if ((d > 0) && (((pos - o) % fr + fr) % fr < d)) {
		vid->intSkip = 1;
	} else if ((d < 0) && (((pos - n) % fr + fr) % fr < -d)) {
		vid->xirq(IRQ_VID_INT, vid->xptr);
	}
}

// set visible area size
void vid_set_resolution(Video* vid, int w, int h) {
	if ((vid->vsze.y == h) && (vid->vsze.x == w)) return;
	if ((vid->vsze.x <= 0) || (vid->vsze.y <= 0)) return;
	xlog(XLG_VIDEO, XLL_DEBUG, "vid_set_resolution %i x %i",w,h);
	vid->res.x = w;
	vid->res.y = h;
	vid->scrn = vid->res;
	vid->blank.y = vid->full.y - h;
	vid->blank.x = vid->full.x - w;
	vid_upd_layout(vid);
	vid->upd = 1;
}

void vid_set_border(Video* vid, int brd) {
	if (brd < VID_BRD_NONE) brd = VID_BRD_NONE;
	else if (brd > VID_BRD_OVERSCAN) brd = VID_BRD_OVERSCAN;
	vid->brdmode = brd;
	vid_upd_crop(vid);
}

// font

void vid_fnt_load(Video* vid, const char* path) {
	FILE* file = fopen(path, "rb");
	if (file) {
		fseek(file, 0, SEEK_END);
		vid->font.size = ftell(file);
		fseek(file, 0, SEEK_SET);
		vid->font.data = realloc(vid->font.data, vid->font.size);
		vid->font.size = (int)fread(vid->font.data, 1, vid->font.size, file);
		fclose(file);
	}
}

void vid_fnt_del(Video* vid) {
	if (!vid->font.data) return;
	free(vid->font.data);
	vid->font.data = NULL;
	vid->font.size = 0;
}

int vid_fnt_rd(Video* vid, int adr) {
	int res = -1;
	if (vid->font.data) {
		if (adr < vid->font.size) {
			res = vid->font.data[adr];
		}
	}
	return res;
}

void vid_fnt_wr(Video* vid, int adr, int val) {
	if (vid->font.data) {
		if (adr < vid->font.size) {
			vid->font.data[adr] = val & 0xff;
		}
	}
}

static int xscr = 0;
static int yscr = 0;
static int adr = 0;
static unsigned char col = 0;
static unsigned char ink = 0;
static unsigned char pap = 0;
static unsigned char scrbyte = 0;
static unsigned char nxtbyte = 0;
static unsigned char nxtatr = 0;

void vid_dark_tail(Video* vid) {
	if (vid->tail) return;				// no filling while current fill is active (till end of frame)
	vid_still_break(vid);				// the picture up to the ray is the mode's own again
	vid_unlazy(vid);				// the dots counted are drawn first
	// from where the picture stops: on the Next its mixer's own pointer, a few dots
	// behind the ray - ray.ptr stays at the line's start there, and darkening from it
	// left the part of the line already drawn dark for the rest of the frame
	unsigned char* ptr = vid->cb->drawn ? vid->cb->drawn(vid) : vid->ray.ptr;
	unsigned char* zptr = bufimg + (ptr - scrimg);	// the same place in the previous frame
	unsigned char* btr = scrimg;			// begin of current buffer
	// current line
	while (ptr - vid->ray.lptr < bytesPerLine) {	// dark tail from prev.frame to cur.frame
		*ptr = ((*zptr - 0x80) >> 2) + 0x80;
		zptr++;
		ptr++;
	}
// fill all till end
	while (ptr - btr < bufSize) {
		*ptr = ((*zptr - 0x80) >> 2) + 0x80;
		zptr++;
		ptr++;
	}
	vid->tail = 1;
}

void vid_dark_all() {
	unsigned char* ptr = scrimg;
	int len = bufSize;
	while (len > 0) {
		*ptr = ((*ptr - 0x80) >> 2) + 0x80;
		ptr++;
		len--;
	}
}

//const unsigned char emptyBox[8] = {0x00,0x18,0x3c,0x7e,0x7e,0x3c,0x18,0x00};
//const unsigned char emptyBox[8] = {0x81,0x00,0x00,0x00,0x00,0x00,0x00,0x81};
static unsigned char emptyBox[8] = {0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00};

xColor uint_to_xcol(uint32_t);		// defined below, beside the palette
int vid_zx_palette(Video*);

// A packed colour as its grey self, by the weights the whole program greys with
static uint32_t uint_to_grey(uint32_t col) {
	int g = (((col >> 16) & 0xff) * 30 + (col & 0xff) * 76 + ((col >> 8) & 0xff) * 148) >> 8;
	return g | (g << 8) | (g << 16) | (0xffu << 24);
}

// One colour as the debugger's screen view should paint it. A machine showing
// the plain 16 zx colours keeps them in its live palette, ULA+ and a loaded
// preset included. One whose palette is a hardware CRAM of its own - TSConf
// and the like - has something else there entirely, while the screen being
// decoded is still a ULA one, so that takes the preset out of bpal instead.
static uint32_t vid_zxcol(Video* vid, int idx) {
	idx &= 0xff;
	if (vid_zx_palette(vid))
		return greyScale ? vid->gpal[idx] : vid->pal[idx];
	// bpal has no grey mirror the way pal has gpal, so this one is made here
	return greyScale ? uint_to_grey(vid->bpal[idx]) : vid->bpal[idx];
}

// The screens the debugger's view asked for, as they stood at the last frame
// boundary. Two copies: the emulation thread fills one while the gui reads the
// other, the same way scrimg and bufimg are handled. A want is spent by the
// snapshot that serves it, so a view that stops drawing stops the copying.
static struct {
	int want[VSCR_SLOTS];			// page asked for, -1 for none
	int wshift[VSCR_SLOTS];
	int page[2][VSCR_SLOTS];		// what each copy holds
	int shift[2][VSCR_SLOTS];
	int bank;				// the copy a reader may have
	unsigned char data[2][VSCR_SLOTS][VSCR_BYTES];
} scrSnap;

void vid_scr_want(int slot, int page, int shift) {
	if ((slot < 0) || (slot >= VSCR_SLOTS)) return;
	scrSnap.want[slot] = page;
	scrSnap.wshift[slot] = shift;
}

// the emulation thread, at the frame boundary and before run-ahead winds the
// machine forward: the one moment the screen is not half rewritten
void vid_scr_snap(Video* vid) {
	int fill = scrSnap.bank ^ 1;
	int slot, i, page, adr;
	int (*mrd)(int, void*) = vid->mrd;
	void* xptr = vid->xptr;
	unsigned char* data;
	for (slot = 0; slot < VSCR_SLOTS; slot++) {
		page = scrSnap.want[slot];
		scrSnap.want[slot] = -1;	// spent
		if (page == VSCR_ONAIR) page = vid->vidPage;
		scrSnap.page[fill][slot] = page;
		scrSnap.shift[fill][slot] = scrSnap.wshift[slot];
		if (page < 0) continue;
		data = scrSnap.data[fill][slot];
		// through the video's own read, so nothing here knows how memory is laid
		// out - it is also what applies the machine's ram mask
		adr = MADR(page, scrSnap.wshift[slot]);
		for (i = 0; i < VSCR_BYTES; i++)
			data[i] = mrd(adr + i, xptr);
	}
	scrSnap.bank = fill;
}

// the copy a reader may have, when it holds the screen being asked for
const unsigned char* vid_scr_snap_get(int slot, int page, int shift) {
	int bank = scrSnap.bank;
	if ((slot < 0) || (slot >= VSCR_SLOTS)) return NULL;
	if (scrSnap.page[bank][slot] < 0) return NULL;
	if ((page != VSCR_ONAIR) && (scrSnap.page[bank][slot] != page)) return NULL;
	if (scrSnap.shift[bank][slot] != shift) return NULL;
	return scrSnap.data[bank][slot];
}

int vid_scr_snap_page(int slot) {
	if ((slot < 0) || (slot >= VSCR_SLOTS)) return -1;
	return scrSnap.page[scrSnap.bank][slot];
}

// What the ULA makes of an attribute byte: the ink and paper indexes, and the
// flash bit inverting the pixels. ULA+ spends bits 6 and 7 on the palette group
// instead, so in that mode there is no flash. Both drawers and the debugger's
// screen panel read it here, so the panel cannot drift from the picture.
static void zx_attr_cols(Video* vid, unsigned char abyte, unsigned char* sbyte,
			unsigned char* ink, unsigned char* pap, int noflash) {
	if (vid->ula->active) {
		*ink = ((abyte & 0xc0) >> 2) | (abyte & 0x07);
		*pap = ((abyte & 0xc0) >> 2) | ((abyte & 0x38) >> 3) | 8;
	} else {
		if ((abyte & 0x80) && vid_flash_shown(vid) && !noflash) *sbyte ^= 0xff;
		*ink = (abyte & 0x07) | ((abyte & 0x40) >> 3);
		*pap = (abyte & 0x78) >> 3;
	}
}

static void vid_scr_rgb(uint32_t col, unsigned char* out) {
	xColor xcol = uint_to_xcol(col);
	out[0] = xcol.r;
	out[1] = xcol.g;
	out[2] = xcol.b;
}

// half way to the middle grey, which is what the grid does to a cell
static void vid_scr_dim(unsigned char* c) {
	int i;
	for (i = 0; i < 3; i++)
		c[i] = ((c[i] - 0x80) >> 1) + 0x80;
}

// Decode one ZX screen into an RGB888 buffer for the debugger. Colors come from
// the machine's live palette, so ULA+ and a loaded preset both show as they do
// on screen; VSCR_MONO is the one case that goes around the palette. src is a
// copy taken at a frame boundary, or NULL to read the memory as it stands.
void vid_get_screen(Video* vid, unsigned char* dst, int bank, int shift, int flag, const unsigned char* src) {
	if ((bank == 0xff) && (shift > 0x2800)) shift = 0x2800;
	int pixadr = MADR(bank, shift);
	int atradr = pixadr + 0x1800;
	int mono = (flag & VSCR_MONO);
	int grid = (flag & VSCR_GRID);
	// worked out once: the indexes run 0..15, or 0..63 under ULA+
	uint32_t pal[64];
	unsigned char sbyte, abyte, aink, apap;
	int prt, lin, row, xpos, bitn, i;
	int sadr, aadr;
	// the two colours of a cell, ready to be written: they cannot change from
	// one dot of a byte to the next, and neither can the grid dimming
	unsigned char cink[3], cpap[3];
	if (!mono)
		for (i = 0; i < 64; i++)
			pal[i] = vid_zxcol(vid, i);
	for (prt = 0; prt < 3; prt++) {
		for (lin = 0; lin < 8; lin++) {
			for (row = 0; row < 8; row++) {
				for (xpos = 0; xpos < 32; xpos++) {
					sadr = (prt << 11) | (lin << 5) | (row << 8) | xpos;
					aadr = (prt << 8) | (lin << 5) | xpos;
					sbyte = (flag & VSCR_NOPIX) ? emptyBox[row]
						: src ? src[sadr] : vid->mrd(pixadr + sadr, vid->xptr);
					if (mono) {
						cink[0] = cink[1] = cink[2] = 0xff;
						cpap[0] = cpap[1] = cpap[2] = 0x00;
					} else {
						abyte = src ? src[0x1800 + aadr] : vid->mrd(atradr + aadr, vid->xptr);
						zx_attr_cols(vid, abyte, &sbyte, &aink, &apap, flag & VSCR_NOFLASH);
						vid_scr_rgb(pal[aink], cink);
						vid_scr_rgb(pal[apap], cpap);
					}
					if (grid && ((lin ^ xpos) & 1)) {
						vid_scr_dim(cink);
						vid_scr_dim(cpap);
					}
					for (bitn = 0; bitn < 8; bitn++) {
						const unsigned char* c = (sbyte & (128 >> bitn)) ? cink : cpap;
						*(dst++) = c[0];
						*(dst++) = c[1];
						*(dst++) = c[2];
					}
				}
			}
		}
	}
}

// The border colour the machine last asked for, packed the way the palette
// holds it: the ULA+ palette group bit when that mode is on, and the grey copy
// when grey mode is. For a view that has to agree with the picture on screen.
xColor vid_brd_col(Video* vid) {
	int idx = vid->nextbrd & 0x0f;
	if (vid->ula->active) idx |= 8;
	return uint_to_xcol(vid_zxcol(vid, idx));
}

// A screen page is seen by the cpu at #4000 only when it is page 5; any other
// one has to be paged into the top window first.
int vid_scr_base(int page) {
	return (page == 5) ? 0x4000 : 0xc000;
}

// Which bit of its byte the dot at x holds. Pixels run left to right and bits
// the other way, so the leftmost dot of a byte is bit 7 - the number BIT, SET
// and RES take.
int vid_scr_bit(int x) {
	return 7 - (x & 7);
}

// Which dot an address names, counted from where its page is seen: a raster
// byte holds eight of them and an attribute byte colours a whole cell, so
// either way this is the dot at the top left of what it covers. 0 when the
// offset is past the screen.
int vid_scr_dot(int off, int* x, int* y) {
	if ((off < 0) || (off >= 0x1b00)) return 0;
	if (off < 0x1800) {
		*x = (off & 0x1f) << 3;
		*y = (((off >> 5) & 7) << 3) | ((off >> 8) & 7) | (((off >> 11) & 3) << 6);
	} else {
		off -= 0x1800;
		*x = (off & 0x1f) << 3;
		*y = (off >> 5) << 3;
	}
	return 1;
}

// Where the dot at x,y is held: the pixel byte and the attribute byte, counted
// from the address its page is seen at.
void vid_scr_adr(int base, int x, int y, int* pix, int* atr) {
	if (pix) *pix = (base + zx_pix_adr_xy(x, y)) & 0xffff;
	if (atr) *atr = (base + zx_atr_adr_xy(x, y)) & 0xffff;
}

// ula 5c/6c horizontal timings:
// 0	255	screen
// 256	319	right border (64)
// 320	415	HBlank (96)
// 416	447	left border (32)
// int @ 64 lines above screen

// ula vertical timings
// 0	191	screen
// 192	247	bottom border (56)
// 248	255	VBlank (8)
// 256	311	top border (56)

// NOTE: waiting cycle starts 8 dots before screen?
// (T14336 here), 4dots pre-wait, 2dots ula read pixels, 2dots ula read attr, (T14340:output starts here), 2 dots ula read next pixels, 2 dots ula read next atr, 4 no-wait dots
// ^ repeat 16 times each 16 dots in each of 192 screen rows

// The longest wait is 14 dots; contTicks[16] in Computer is sized off that.
static int contTabA[] = {12,11,10,9,8,7,6,5,4,3,2,1,0,0,0,0};		// 48K 128K +2 (bank 1,3,5,7)
static int contTabB[] = {2,1,0,0,14,13,12,11,10,9,8,7,6,5,4,3};		// +2A +3 (bank 4,5,6,7)

// Where the ray stands in the ULA's fetch group, counted from the dot it
// starts fetching on - which is ahead of the first pixel it will show. The
// wait table, the snow phase and the floating bus all count from this one
// number, so it is written once. dotofs is the caller's own anchor.
// Early timings put the wait table where fuse has it (48K: 14335), which is
// what Butler's 48K timing tests pass on; late ones are a tick later. The
// +2A/+3 gate array has no late version and is three ticks ahead of the
// early ULA, as photos of Rak's timing test on a real +3 and +2A show.
static int ula_fetch_x(Video* vid, int x, int dotofs) {
	int base = (vid->ula->conttype == CONT_PATB) ? 14 : (vid->ula->early ? 8 : 6);
	return x - vid->bord.x + base + dotofs;
}

// The delay for one bus cycle, read at the dot the cycle starts on. Returns
// dots, not nanoseconds: the callers want time in fixed point, so multiplying
// by the dot period here would both round and be thrown away.
// mreq tells a real memory cycle from an internal one that only parks an
// address on the bus. The Ferranti ULA of the 48K/128K/+2 contends both, the
// Amstrad ASIC of the +2A/+3 only the former - same split as fuse's
// ula_contention / ula_contention_no_mreq. An i/o cycle reads the same table
// at the same point, as it does in fuse.
int vid_wait_dots(Video* vid, int adr, int mreq) {
	if (!vid_cont_hit(vid, adr, mreq)) return 0;	// pattern/address test, the ray untouched
	int xscr;
	int end = vid->scrn.x;
	int* contTab;
	if (vid->ula->conttype == CONT_PATB) {
		contTab = contTabB;
		end += 2;			// the gate array holds one tick past the line
	} else {
		contTab = contTabA;
	}
	if (vid->vbrd) return 0;			// border (vertical): the dots counted stay on the line
	xscr = ula_fetch_x(vid, vid->ray.x + vid_lazy_dots(vid), 0);
	if (xscr < 0) return 0;				// line before contention
	if (xscr >= end) return 0;			// line after contention
	return contTab[xscr & 0x0f];			// wait length in dots
}

// ULA snow. At T4 of an opcode fetch the Z80 puts the refresh address on the
// bus with MREQ, and on a machine with the original ULA that lands inside the
// ULA's own memory cycle. The ULA reads a 16-pixel group as two bursts - one
// column address, then a row address per byte - and what the refresh does to
// it depends on which of the group's eight ticks T4 falls on:
//
//   3rd tick: bits 6-0 of the first burst's address come from R instead, for
//     the pixel byte and its attribute alike, so both are read from wherever R
//     points - that is the snow.
//   5th tick: the column address of the first burst is held over the second,
//     which therefore never happens, and the right half of the group repeats
//     the left one.
//
// Everything else leaves the ULA alone, so snow shows up on odd columns only
// and the doubles on even ones. Measured on real machines by Spectramine,
// zx-pk.ru thread 34737; the hardware side is TheMartian's reading of the RAS
// and CAS lines there, and zxdesign.info/dynamicRam.shtml for why it is bits
// 6-0 - they are the row address of the 4116s, and the row is what fails to
// latch.
//
// Those two ticks are also the wait table's entries worth 8 dots and 4, which
// is why the phases take the same anchor as the wait states and sit two ticks
// apart, the distance between the ULA's own two bursts.
//
// The count has to be in ticks and not dots: where a cpu tick falls against
// the dot grid is not fixed - the layout can put it on an odd dot - and a
// phase written as a single dot then never matches at all, which looks exactly
// like the effect not being implemented. A tick out is just as bad, only
// louder: code running on a 4T beat puts every one of its refresh cycles on
// two of the eight phases, so it either snows on almost every character or not
// at all. Measured against SpecEmu, counting spoiled character cells: snow128+
// gives 561 snowed cells here against its 591, and Robocop 3's main menu 24
// against 27. A tick earlier the same two come out 1049 and 25 - which is why
// one test alone does not settle this.
#define ULA_SNOW_PH	2
#define ULA_DUP_PH	4

// Where a byte of the first burst comes from: its own place, or - once the
// refresh cycle has taken the burst over - the same bank and row the snow put
// it in. Both bytes of the burst share it, as they share one row address.
static int ula_burst_adr(Video* vid, int adr) {
	if (vid->snowLow < 0) return MADR(vid->vidPage, adr);
	return MADR(vid->snowBank, (adr & ~0x7f) | vid->snowLow);
}

// The snow left out of the picture on this side alone: the machine has it all the same
int vid_snow_hide = 0;

// Returns 1 if the ULA's memory cycle was taken over, which is also the
// refresh cycle the ram did not get.
int vid_snow(Video* vid, int r, int bank) {
	if (vid->ula->conttype != CONT_PATA) return 0;	// the Ferranti ULA and nothing else
	if (vid->vbrd) return 0;
	// what the snow leaves is for the dots drawn: an undrawn frame walks none
	switch ((ula_fetch_x(vid, vid->ray.x + vid_lazy_dots(vid), 0) & 15) >> 1) {
		case ULA_SNOW_PH:
			if (!vid_snow_hide) vid->snowLow = r & 0x7f;
			vid->snowBank = bank;
			return 1;
		case ULA_DUP_PH:
			if (!vid_snow_hide) vid->snowDup = 1;
			return 1;
	}
	return 0;
}

// FLOATING BUS
//
// The ULA reads a 16-pixel group as four bytes back to back - pixels,
// attribute, next pixels, next attribute, two dots each - and then leaves the
// bus alone for the other eight dots of the group. A cpu read of a port
// nothing answers sees whatever is there, which is how a program can tell
// where the beam is.
//
// The first read comes 3T into the wait table's window (fuse: 14338 against
// 14335 on a 48K), and the port is read with the ray at the end of the i/o
// cycle, a tick after fuse reads it (periph.c readport) - eight dots in all.
// The +2A/+3 gate array reads two ticks later against its own wait window,
// which is how a photo of Hikaru's test on a real +2A lines up with Rak's.
//
// Returns the byte on the bus, or -1 while it is idle - what that means is the
// caller's, since the machines that have one answer differently. Given age,
// an idle moment returns instead the last byte fetched - the attribute that
// closed the last group read, on this line or an earlier one - and how many
// dots ago.
int vid_float_bus(Video* vid, int* age) {
	int x, y, last, col, phase, pix, atr;
	vid_settle(vid);
	x = ula_fetch_x(vid, vid->ray.x, (vid->ula->conttype == CONT_PATB) ? -12 : -8);
	y = vid->ray.y - vid->bord.y;
	if (!vid->vbrd && (x >= 0) && (x < vid->scrn.x)) {
		phase = (x >> 1) & 7;			// two dots per read, four reads then idle
		if (phase < 4) {
			if (age) *age = 0;
			col = ((x >> 4) << 1) | (phase >> 1);	// a group is two character cells
			vid_scr_adr(0, col << 3, y, &pix, &atr);
			return vid->mrd(MADR(vid->vidPage, (phase & 1) ? atr : pix), vid->xptr) & 0xff;
		}
		last = x & ~15;				// this group
	} else {
		last = vid->scrn.x - 16;		// the last group of the line
		if (x < 0) y--;				// above, on the left border
		if ((y < 0) || (y >= vid->scrn.y)) y = vid->scrn.y - 1;
	}
	if (!age) return -1;
	*age = (vid->ray.y - vid->bord.y - y) * vid->full.x + x - (last + 7);
	if (*age < 0) *age += vid->full.x * vid->full.y;	// the previous frame's
	vid_scr_adr(0, last + 8, y, NULL, &atr);
	return vid->mrd(MADR(vid->vidPage, atr), vid->xptr) & 0xff;
}

// An undrawn frame moves the ray and nothing else: every mode's dots leave the
// machine nothing but the border latch and what its latch kind says (VL_*)
static inline int vid_skips(Video* vid) {
	return (vid->nodraw || vid->still) && vid->cb;
}

// The dot the ray passed last, and the frame it was in: back 1 is the one before
static void vid_last_dot(Video* vid, int* x, int* y, int* back) {
	*x = vid->ray.x - 1;
	*y = vid->ray.y;
	*back = 0;
	if (*x < 0) {
		*x = vid->full.x - 1;
		if (--(*y) < 0) {
			*y = vid->full.y - 1;
			*back = 1;
		}
	}
}

// the bytes latched were taken at or after raster dot x, y of the frame back frames ago
static int vid_latched_since(Video* vid, int back, int x, int y) {
	int frm = vid->fcnt - back;
	int pos = y * vid->full.x + x;
	return (vid->latchFrm > frm) || ((vid->latchFrm == frm) && (vid->latchPos >= pos));
}

// VL_ATR_ZX: what vidDrawNormal() leaves in atrbyte - 0xff from a border dot, the
// attribute of the cell, read at its first dot, from a screen one
static int vid_atr_skipped(Video* vid) {
	int x, y, back, pix, atr;
	vid_last_dot(vid, &x, &y, &back);
	int xs = x - vid->bord.x;
	int ys = y - vid->bord.y;
	if ((ys < 0) || (ys >= vid->scrn.y) || (xs < 0) || (xs >= vid->scrn.x)) return 0xff;
	if (vid_latched_since(vid, back, (xs & ~7) + vid->bord.x, y)) return vid->atrbyte;
	vid_scr_adr(0, xs & ~7, ys, &pix, &atr);
	return vid->mrd(MADR(vid->vidPage, atr), vid->xptr) & 0xff;
}

// VL_FNT_*: the font byte the text modes fetch at the start of every 4 dots of
// their 320x200 window (vidDrawATMtext, vidDrawEvoText), kept outside it
// The font byte a text mode shows at gx,gy of its 320x200 window: the character
// code of the cell, in the even byte at #1C0 + its row (ATM: the odd half at ^#2000;
// ZX Evo: page+3, the odd half at +#1000), through the font - the drawers' and
// vid_fnt_skipped()'s one copy
static int vid_text_fnt(Video* vid, int evo, int gx, int gy) {
	int a = 0x1c0 + ((gy & 0xf8) << 3) + (gx >> 3);
	int code;
	if (evo)
		code = vid->mrd(MADR(vid->vidPage + 3, (gx & 7) ? a + 0x1000 : a), vid->xptr);
	else
		code = vid->mrd(MADR(vid->vidPage, (gx & 7) ? a ^ 0x2000 : a), vid->xptr);
	return vid_fnt_rd(vid, ((code & 0xff) << 3) | (gy & 7)) & 0xff;
}

static int vid_fnt_skipped(Video* vid) {
	int x, y, back;
	vid_last_dot(vid, &x, &y, &back);
	int gx = x - vid->bord.x + 32;		// vid_atm_org()
	int gy = y - vid->bord.y + 4;
	if ((gy >= 0) && (gy < 200) && (gx < 0)) {	// left of the window: the line above's last
		gx = 320;
		gy--;
	}
	if (gy < 0) {				// above it: the last line of the frame before
		gy = 199;
		gx = 320;
		back++;
	} else if (gy >= 200) {
		gy = 199;
		gx = 320;
	}
	gx = (gx >= 320) ? 316 : (gx & ~3);
	if (vid_latched_since(vid, back, gx - 32 + vid->bord.x, gy - 4 + vid->bord.y)) return vid->fntbyte;
	return vid_text_fnt(vid, vid->cb->latch == VL_FNT_EVO, gx, gy);
}

static void vid_latch_mark(Video* vid) {
	int x, y, back;
	vid_last_dot(vid, &x, &y, &back);
	vid->latchFrm = vid->fcnt - back;
	vid->latchPos = y * vid->full.x + x;
}

// The latch with the ray where it stands: for the callbacks inside the walk
static void vid_latch_at(Video* vid) {
	if (vid_skips(vid)) {
		switch (vid->cb->latch) {
			case VL_ATR_ZX:
				vid->atrbyte = vid_atr_skipped(vid);
				break;
			case VL_FNT_ATM:
			case VL_FNT_EVO:
				vid->fntbyte = vid_fnt_skipped(vid);
				break;
		}
	}
	vid_latch_mark(vid);
}

void vid_latch(Video* vid) {
	vid_settle(vid);
	vid_latch_at(vid);
}

int vid_latch_hit(Video* vid, int padr) {
	if (!vid_skips(vid)) return 0;
	switch (vid->cb->latch) {
		case VL_ATR_ZX:
			return ((padr >> 14) == vid->vidPage) && ((padr & 0x3fff) >= 0x1800) && ((padr & 0x3fff) < 0x1b00);
		case VL_FNT_ATM:
		case VL_FNT_EVO:
			return 1;		// the font is written through the memory as well
	}
	return 0;
}

// Drawn or not from here: whichever side keeps the bytes from now on gets them
// as they stand
static void vid_nodraw_to(Video* vid, int on) {
	on = on ? 1 : 0;
	if (on == vid->nodraw) return;
	vid_latch_at(vid);
	// a mode drawing behind the ray (VID_NEXT): the picture up to it as it was, and on
	// from there as it now is
	if (vid->cb && vid->cb->drawn) vid->cb->drawn(vid);
	vid->nodraw = on;
	if (vid->cb && vid->cb->drawn) vid->cb->drawn(vid);
	if (on) vid->stillBreak = 1;		// the buffers fall behind the machine
}

int vid_still_on = 1;

void vid_still_end(Video* vid) {
	if (!vid->still) return;
	if (vid->cb && vid->cb->wake)
		vid->cb->wake(vid);
	vid->still = 0;
}

void vid_still_break(Video* vid) {
	vid_still_end(vid);
	vid->stillBreak = 1;
}

// The memory about to be written past the machine's own writes (a tape trap, a cheat,
// the debugger): a still picture ends, and a mode drawing behind the ray (VID_NEXT) draws
// up to it first - the dots not drawn yet would show the new bytes before they came
void vid_outside_write(Video* vid) {
	vid_still_break(vid);
	if (vid->cb && vid->cb->drawn) vid->cb->drawn(vid);
}

long long vid_quiet_dots(Video* vid, int lineInt) {
	long long fx = vid->full.x;
	long long d = (vid->full.y - vid->ray.y) * fx - vid->ray.x;
	if (vid->intFRAME > 0) {
		if (vid->intFRAME < d) d = vid->intFRAME;
	} else if (vid->inten & 1) {
		// counted from the blanking edges, the way vid_tick() counts it
		long long pos = vid->ray.yb * fx + vid->ray.xb;
		long long to = vid->intAt.y * fx + vid->intAt.x - pos;
		if (to <= 0) to += fx * vid->full.y;
		if (to < d) d = to;
	}
	if (lineInt) {
		long long to = (vid->ray.x < vid->vend.x) ? (vid->vend.x - vid->ray.x) : (fx - vid->ray.x + vid->vend.x);
		if (to < d) d = to;
	}
	return d;
}

void vid_set_nodraw(Video* vid, int on) {
	vid_unlazy(vid);			// dots counted as undrawn stay undrawn
	vid_nodraw_to(vid, on);
	vid->nodrawNext = -1;
}

// A frame is drawn or not as a whole: the switch waits for the frame end
void vid_set_nodraw_next(Video* vid, int on) {
	vid->nodrawNext = on ? 1 : 0;
}

// The pulse bounds the calm stretch, so the dots counted under the old one are
// drawn first.
void vid_set_int_frame(Video* vid, int dots) {
	vid_unlazy(vid);
	vid->intFRAME = dots;
	vid->intlen = dots;
}

// Where the dots are skipped atrbyte is not kept, so it is read here from the
// cell of the last dot the ray passed.
int vid_atrbyte(Video* vid) {
	vid_settle(vid);
	if (vid_skips(vid) && (vid->cb->latch == VL_ATR_ZX)) return vid_atr_skipped(vid);
	return vid->atrbyte;
}

int vid_fntbyte(Video* vid) {
	vid_settle(vid);
	if (vid_skips(vid) && ((vid->cb->latch == VL_FNT_ATM) || (vid->cb->latch == VL_FNT_EVO)))
		return vid_fnt_skipped(vid);
	return vid->fntbyte;
}

void vid_set_grey(int f) {
	greyScale = f;
}

// palette

xColor uint_to_xcol(uint32_t c) {
	xColor xcol;
	xcol.r = c & 0xff;
	xcol.g = (c >> 8) & 0xff;
	xcol.b = (c >> 16) & 0xff;
	return xcol;
}

xColor vid_get_col(Video* vid, int i) {
	return uint_to_xcol(vid->pal[i & 0xff]);
}

void vid_set_col(Video* vid, int i, xColor xcol) {
	vid->pal[i & 0xff] = xcol.r | (xcol.g << 8) | (xcol.b << 16) | (0xffu << 24);
	vid->gpal[i & 0xff] = uint_to_grey(vid->pal[i & 0xff]);
}

// A preset palette only reaches the screen in the modes that show the plain 16
// zx colors. A machine running a palette of its own keeps it and takes the
// preset at its next reset.
int vid_zx_palette(Video* vid) {
	switch (vid->vmode) {
		case VID_NORMAL:
		case VID_ULA_SCR:
		case VID_ROBIK:
		case VID_ALCO:
		case VID_HWMC:
			return 1;
	}
	return 0;
}

// the ZX screen of memory on screen: the ULA's modes, TSConf's, the Next's ULA layer
int vid_zx_shown(Video* vid) {
	switch (vid->vmode) {
		case VID_NORMAL:
		case VID_ULA_SCR:
		case VID_ROBIK:
		case VID_TSL_NORMAL:
		case VID_NEXT:
			return 1;
	}
	return 0;
}

// set base color palette (used for preset loading)
void vid_set_bcol(Video* vid, int i, xColor xcol) {
	vid->bpal[i & 0xff] = xcol.r | (xcol.g << 8) | (xcol.b << 16) | (0xff << 24);
}

// set current palette color from preloaded preset
// NOTE: set gpal too
void vid_reset_col(Video* vid, int i) {
	xColor col = uint_to_xcol(vid->bpal[i & 0xff]);
	vid_set_col(vid, i, col);
}

// video drawing

// the zx border color: ULA+ keeps its bright set while it is on
static inline int zx_brd_col(Video* vid) {
	return vid->ula->active ? (vid->brdcol | 8) : vid->brdcol;
}

void vidDrawBorder(Video* vid) {
	vid_dot_full(vid, vid->brdcol);
}

// ZX Screen 256 x 192
void vidDrawNormal(Video* vid) {
	if (vid->vbrd) {
		col = zx_brd_col(vid);
		vid->atrbyte = 0xff;
	} else {
		xscr = vid->ray.x - vid->bord.x;
		yscr = vid->ray.y - vid->bord.y;
		if ((xscr & 7) == 3) {
			adr = zx_box_pix_adr(vid->idx);
			nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
		}
		if (vid->hbrd) {
			col = zx_brd_col(vid);
			vid->atrbyte = 0xff;
		} else {
			if ((xscr & 7) == 0) {
				scrbyte = nxtbyte;
				adr = zx_box_atr_adr(vid->idx);
				vid->atrbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
				if (vid->idx < 0x1b00) vid->idx++;
				zx_attr_cols(vid, vid->atrbyte, &scrbyte, &ink, &pap, 0);
			}
			col = (scrbyte & 0x80) ? ink : pap;
			scrbyte <<= 1;
		}
	}
	vid_dot_full(vid, col);
}

// The Robik: the screen as vidDrawNormal() draws it, with two things of its own.
// BRIGHT is not wired on the factory board, so every color, the border's too,
// comes at its bright level (allBright); the owners' jumper gives a 48K's two.
// Most boards show a thin line where a cell's attribute differs from the one
// before (cellEdge): the first half-dot of a cell is its pixel in the old
// attribute's colors. The column count is 5 bits and runs on through the border
// and the blank, 21 more cells of a 53-cell line: after column 31 comes the same
// line's column 0, whose first pixel shows half a dot into the border in column
// 31's colors (the owners' photos of the start screen: a dot of the copyright
// sign at the right edge), and the last cell it fetches before the paper, the
// line's first cell's old attribute, is column 20 (ROBIK TEST 2 on two boards).

static void rb_cols(Video* vid) {
	zx_attr_cols(vid, vid->atrbyte, &scrbyte, &ink, &pap, 0);
	if (vid->allBright && !vid->ula->active) {	// a ULA+ index has no bright bit
		ink |= 8;
		pap |= 8;
	}
}

void vidDrawRobik(Video* vid) {
	unsigned char brd = zx_brd_col(vid) | ((vid->allBright && !vid->ula->active) ? 8 : 0);
	if (vid->vbrd) {
		vid->atrbyte = 0xff;
		vid_dot_full(vid, brd);
		return;
	}
	xscr = vid->ray.x - vid->bord.x;
	yscr = vid->ray.y - vid->bord.y;
	if ((xscr & 7) == 3) {
		adr = zx_box_pix_adr(vid->idx);
		nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
	}
	if (vid->hbrd) {
		if (vid->cellEdge && (xscr == vid->scrn.x)) {	// column 0's first pixel, column 31's colors
			unsigned char pix = vid->mrd(MADR(vid->vidPage, zx_box_pix_adr(vid->idx - 32)), vid->xptr);
			if ((vid->atrbyte & 0x80) && vid_flash_shown(vid) && !vid->ula->active)
				pix ^= 0xff;
			vid_dot_half(vid, (pix & 0x80) ? ink : pap);
			vid_dot_half(vid, brd);
		} else {
			vid_dot_full(vid, brd);
		}
		vid->atrbyte = 0xff;
		return;
	}
	if ((xscr & 7) == 0) {
		unsigned char oldInk = xscr ? ink : vid->rbInkL;
		unsigned char oldPap = xscr ? pap : vid->rbPapL;
		scrbyte = nxtbyte;
		adr = zx_box_atr_adr(vid->idx);
		vid->atrbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
		if (vid->idx < 0x1b00) vid->idx++;
		rb_cols(vid);
		if (xscr == 20 * 8) {
			vid->rbInkL = ink;
			vid->rbPapL = pap;
		}
		if (vid->cellEdge) {
			int on = scrbyte & 0x80;
			vid_dot_half(vid, on ? oldInk : oldPap);
			vid_dot_half(vid, on ? ink : pap);
			scrbyte <<= 1;
			return;
		}
	}
	col = (scrbyte & 0x80) ? ink : pap;
	scrbyte <<= 1;
	vid_dot_full(vid, col);
}

// this mode default for ZX48K ULA (defferent moments of pix/atr read)
static int adr2;		// the odd box's pixel address, taken at the even box's start

void ula_dot(Video* vid) {
	if (vid->vbrd) {
		col = zx_brd_col(vid);
		vid->atrbyte = 0xff;
	} else {
		xscr = vid->ray.x - vid->bord.x;
		yscr = vid->ray.y - vid->bord.y;
		// dots 12/14 and 0/1 are the ULA's two bursts; vid_snow says whether a
		// cpu refresh cycle caught one of them. A late ULA fetches a tick later, as
		// it waits a tick later, while the picture stays put.
		int ph = (xscr - (vid->ula->early ? 0 : 2)) & 15;
		switch (ph) {
			case 12:
				adr = zx_box_pix_adr(vid->idx);
				nxtbyte = vid->mrd(ula_burst_adr(vid, adr), vid->xptr);
				break;		// 4dots before each even box: box pix
			case 14:
				adr = zx_box_atr_adr(vid->idx);
				nxtatr = vid->mrd(ula_burst_adr(vid, adr), vid->xptr);
				vid->snowLow = -1;	// the burst is over, and with it the address it was given
				break;		// 2dots before each even box: box atr
		}
		switch (xscr & 15) {
			case 0:
				scrbyte = nxtbyte;
				vid->atrbyte = nxtatr;
				vid->idx++;		// lame (idx is still not updated, but we need address of next box)
				adr2 = zx_box_pix_adr(vid->idx);
				vid->idx--;
				break;		// start of even box
			case 8:
				scrbyte = nxtbyte;
				vid->atrbyte = nxtatr;
				break;		// odd box start
		}
		switch (ph) {
			case 0:
				if (vid->snowDup) break;	// burst lost: nxtbyte/nxtatr stay as they are
				nxtbyte = vid->mrd(MADR(vid->vidPage, adr2), vid->xptr);
				break;		// next (odd) box pix
			case 1:
				if (vid->snowDup) {
					vid->snowDup = 0;
					break;
				}
				adr = zx_box_atr_adr(vid->idx);
				nxtatr = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
				break;		// next (odd) box atr
		}
		if (vid->hbrd) {
			col = zx_brd_col(vid);
			vid->atrbyte = 0xff;
		} else {
			if ((xscr & 7) == 0) {
				if (vid->idx < 0x1b00) vid->idx++;
				zx_attr_cols(vid, vid->atrbyte, &scrbyte, &ink, &pap, 0);
			}
			col = (scrbyte & 0x80) ? ink : pap;
			scrbyte <<= 1;
		}
	}
	vid_dot_full(vid, col);
}

// A run of dots on a line above or below the screen: the ULA fetches nothing
// there, so the whole stretch is border - in two colours if a write to the
// border port is still waiting for the latch. Both ZX drawers land here.
static int ula_fill_brd(Video* vid, int k) {
	int x = vid->ray.x;
	int n = k;
	if (vid->brdcol != vid->nextbrd) {
		int i = 0;
		while ((i < n) && ((x + i) & vid->brdstep))	// dots before the next latch
			i++;
		if (i > 0) {
			col = zx_brd_col(vid);
			vid_fill_dots(vid, col, i);
			n -= i;
		}
		if (n > 0) vid->brdcol = vid->nextbrd;
	}
	if (n > 0) {
		col = zx_brd_col(vid);
		vid_fill_dots(vid, col, n);
	}
	vid->atrbyte = 0xff;
	return k;
}

// Eight dots of the screen at once. A character cell holds one byte and one
// attribute, so the colours are worked out once and the pixels only follow the
// bits; the ULA's own fetches still happen at the dots they belong to.
// The drawer with the late bursts (48K/128K timings).
// The eight pixels of a cell: two colours and the bits of the byte between
// them, so the palette is read twice instead of eight times.
static void vid_cell_dots(Video* vid) {
	int i;
	int32_t ci = greyScale ? vid->gpal[ink] : vid->pal[ink];
	int32_t cp = greyScale ? vid->gpal[pap] : vid->pal[pap];
	unsigned char* ptr = vid->ray.ptr;
	for (i = 0; i < 8; i++) {
		int32_t c;
		if (scrbyte & 0x80) {
			col = ink;
			c = ci;
		} else {
			col = pap;
			c = cp;
		}
		scrbyte <<= 1;
		*(int32_t*)ptr = c;
		*(int32_t*)(ptr + 4) = c;
		ptr += 8;
	}
	outcol = (col == ink) ? ci : cp;
	vid->ray.ptr = ptr;
}

// n dots the plain way, ray and border latch as vid_tick() would leave them
static void ula_dots_plain(Video* vid, int n, cbvid dot) {
	int x = vid->ray.x;
	for (int i = 0; i < n; i++, x++) {
		if ((x & vid->brdstep) == 0)
			vid->brdcol = vid->nextbrd;
		vid->ray.x = x;
		dot(vid);
	}
	vid->ray.x = x;
}

static int ula_run_scr_late(Video* vid, int k);

static int ula_run_scr(Video* vid, int k) {
	if (!vid->ula->early) return ula_run_scr_late(vid, k);
	if (vid->snowDup || (vid->snowLow >= 0)) return 0;	// a spoilt burst goes dot by dot
	int xs = vid->ray.x - vid->bord.x;
	int done = 0;
	if (xs & 7) {			// the rest of the cell the ray stands in
		int head = 8 - (xs & 7);
		if (head > k) head = k;
		ula_dots_plain(vid, head, ula_dot);
		xs += head;
		done += head;
		k -= head;
	}
	while (k >= 8) {
		scrbyte = nxtbyte;			// dot 0 or 8: what the burst read four dots ago
		vid->atrbyte = nxtatr;
		if ((xs & 15) == 0) {			// even cell: the odd cell's pixel byte
			vid->idx++;
			adr = zx_box_pix_adr(vid->idx);
			nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
			vid->idx--;
		}
		if (vid->idx < 0x1b00) vid->idx++;
		zx_attr_cols(vid, vid->atrbyte, &scrbyte, &ink, &pap, 0);
		if ((xs & 15) == 0) {			// dot 1: that cell's attribute
			adr = zx_box_atr_adr(vid->idx);
			nxtatr = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
		} else {				// dots 12 and 14: the next burst
			adr = zx_box_pix_adr(vid->idx);
			nxtbyte = vid->mrd(ula_burst_adr(vid, adr), vid->xptr);
			adr = zx_box_atr_adr(vid->idx);
			nxtatr = vid->mrd(ula_burst_adr(vid, adr), vid->xptr);
			vid->snowLow = -1;
		}
		vid_cell_dots(vid);
		xs += 8;
		done += 8;
		k -= 8;
	}
	return done;
}

// The same for a late ULA, whose bursts all come a tick later (see ula_dot)
static int ula_run_scr_late(Video* vid, int k) {
	if (vid->snowDup || (vid->snowLow >= 0)) return 0;	// a spoilt burst goes dot by dot
	int xs = vid->ray.x - vid->bord.x;
	int done = 0;
	if (xs & 7) {
		int head = 8 - (xs & 7);
		if (head > k) head = k;
		ula_dots_plain(vid, head, ula_dot);
		xs += head;
		done += head;
		k -= head;
	}
	while (k >= 8) {
		if ((xs & 15) == 0) {			// dot 0: the first burst's attribute
			adr = zx_box_atr_adr(vid->idx);
			nxtatr = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
		}
		scrbyte = nxtbyte;
		vid->atrbyte = nxtatr;
		if ((xs & 15) == 0) {
			vid->idx++;
			adr2 = zx_box_pix_adr(vid->idx);
			vid->idx--;
		}
		if (vid->idx < 0x1b00) vid->idx++;
		zx_attr_cols(vid, vid->atrbyte, &scrbyte, &ink, &pap, 0);
		if ((xs & 15) == 0) {			// dots 2 and 3: the second burst
			nxtbyte = vid->mrd(MADR(vid->vidPage, adr2), vid->xptr);
			adr = zx_box_atr_adr(vid->idx);
			nxtatr = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
		} else {				// dot 14: the next pixel byte
			adr = zx_box_pix_adr(vid->idx);
			nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
		}
		vid_cell_dots(vid);
		xs += 8;
		done += 8;
		k -= 8;
	}
	return done;
}

// The same for the drawer with the single early fetch (Pentagon and the rest)
static int nrm_run_scr(Video* vid, int k) {
	int xs = vid->ray.x - vid->bord.x;
	int done = 0;
	if (xs & 7) {
		int head = 8 - (xs & 7);
		if (head > k) head = k;
		ula_dots_plain(vid, head, vidDrawNormal);
		xs += head;
		done += head;
		k -= head;
	}
	while (k >= 8) {
		scrbyte = nxtbyte;
		adr = zx_box_atr_adr(vid->idx);
		vid->atrbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
		if (vid->idx < 0x1b00) vid->idx++;
		zx_attr_cols(vid, vid->atrbyte, &scrbyte, &ink, &pap, 0);
		adr = zx_box_pix_adr(vid->idx);
		nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);	// dot 3
		vid_cell_dots(vid);
		xs += 8;
		done += 8;
		k -= 8;
	}
	return done;
}

// Where a run of dots can be drawn in one go. Beside the screen the drawer
// still fetches, but from an address that does not move while the ray is off
// the screen - so the read happens once and the stretch is filled.
// Beside the screen the late-burst ULA keeps fetching at its phases, but from
// addresses that do not move while the ray is off the screen: the fetches are
// made where they fall and the stretch itself is border.
static int ula_run_hbrd(Video* vid, int k) {
	if (vid->snowDup || (vid->snowLow >= 0)) return 0;	// a spoilt burst goes dot by dot
	int xs = vid->ray.x - vid->bord.x;
	if (!vid->ula->early) {			// late: the bursts a tick on, as in ula_dot
		for (int i = 0; i < k; i++) {
			int x = (xs + i) & 15;
			switch ((x - 2) & 15) {
				case 12:
					adr = zx_box_pix_adr(vid->idx);
					nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
					break;
				case 14:
				case 1:
					adr = zx_box_atr_adr(vid->idx);
					nxtatr = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
					break;
				case 0:
					nxtbyte = vid->mrd(MADR(vid->vidPage, adr2), vid->xptr);
					break;
			}
			if (x == 0) {
				scrbyte = nxtbyte;
				vid->idx++;
				adr2 = zx_box_pix_adr(vid->idx);
				vid->idx--;
			} else if (x == 8) {
				scrbyte = nxtbyte;
			}
		}
		return ula_fill_brd(vid, k);
	}
	for (int i = 0; i < k; i++) {
		switch ((xs + i) & 15) {
			case 12:
				adr = zx_box_pix_adr(vid->idx);
				nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
				break;
			case 14:
			case 1:
				adr = zx_box_atr_adr(vid->idx);
				nxtatr = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
				break;
			case 0:
				scrbyte = nxtbyte;
				vid->idx++;
				adr = zx_box_pix_adr(vid->idx);
				nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
				vid->idx--;
				break;
			case 8:
				scrbyte = nxtbyte;
				break;
		}
	}
	return ula_fill_brd(vid, k);
}

static int ula_run(Video* vid, int k) {
	if (vid->vbrd) return ula_fill_brd(vid, k);
	if (vid->hbrd) return ula_run_hbrd(vid, k);
	return ula_run_scr(vid, k);
}

static int nrm_run(Video* vid, int k) {
	int xs, i;
	if (vid->vbrd) return ula_fill_brd(vid, k);
	if (vid->hbrd) {
		xs = vid->ray.x - vid->bord.x;
		for (i = 0; i < k; i++) {
			if (((xs + i) & 7) == 3) {	// the same address every cell out here
				adr = zx_box_pix_adr(vid->idx);
				nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
				break;
			}
		}
		return ula_fill_brd(vid, k);
	}
	return nrm_run_scr(vid, k);
}

// alco 16col
void vidDrawAlco(Video* vid) {
	if (vid->vbrd || vid->hbrd) {
		col = vid->brdcol;
	} else {
		yscr = vid->ray.y - vid->bord.y;
		xscr = vid->ray.x - vid->bord.x;
//		if ((xscr < 0) || (xscr > 255)) {
//			col = vid->brdcol;
//		} else {
			adr = zx_pix_adr_xy(xscr, yscr);
			switch (xscr & 7) {
				case 0:
					scrbyte = vid->mrd(MADR(vid->vidPage ^ 1, adr), vid->xptr);
					col = (scrbyte & 7) | ((scrbyte & 0x40) >> 3);
					break;
				case 2:
					scrbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
					col = (scrbyte & 7) | ((scrbyte & 0x40) >> 3);
					break;
				case 4:
					scrbyte = vid->mrd(MADR(vid->vidPage ^ 1, adr + 0x2000), vid->xptr);
					col = (scrbyte & 7) | ((scrbyte & 0x40) >> 3);
					break;
				case 6:
					scrbyte = vid->mrd(MADR(vid->vidPage, adr + 0x2000), vid->xptr);
					col = (scrbyte & 7) | ((scrbyte & 0x40) >> 3);
					break;
				default:
					col = ((scrbyte & 0x38)>>3) | ((scrbyte & 0x80)>>4);
					break;

			}
//		}
	}
	vid_dot_full(vid, col);
}

// hardware multicolor
void vidDrawHwmc(Video* vid) {
	if (vid->vbrd) {
		col = vid->brdcol;
	} else {
		xscr = vid->ray.x - vid->bord.x;
		yscr = vid->ray.y - vid->bord.y;
		if ((xscr & 7) == 4) {
			adr = zx_pix_adr_xy(xscr + 4, yscr);
			nxtbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
		}
		if (vid->hbrd) {
			col = vid->brdcol;
		} else {
			if ((xscr & 7) == 0) {
				scrbyte = nxtbyte;
				adr = zx_pix_adr_xy(xscr, yscr);
				adr |= 0x2000;		// the cell's attribute, one per 8x1 (video_addrgen.v addr_phm)
				vid->atrbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
				if ((vid->atrbyte & 0x80) && vid_flash_shown(vid)) scrbyte ^= 0xff;
				ink = (vid->atrbyte & 0x07) | ((vid->atrbyte & 0x40) >> 3);
				pap = (vid->atrbyte & 0x78) >> 3;
			}
			col = (scrbyte & 0x80) ? ink : pap;
			scrbyte <<= 1;
		}
	}
	vid_dot_full(vid, col);
}

// The 320x200 modes sit around the ZX screen: 32 dots more on each side and 4
// lines above and below it. So their origin follows the layout's border rather
// than a constant - BaseConf's raster starts the ATM window at hcount 108
// against 140 for the ZX one, and at line 76 against 80 (video_sync_h.v,
// video_sync_v.v). With a constant they came out 8 dots left and 16 lines high
// of where the border puts them.
static void vid_atm_org(Video* vid) {
	xscr = vid->ray.x - vid->bord.x + 32;
	yscr = vid->ray.y - vid->bord.y + 4;
}

// atm ega
void vidDrawATMega(Video* vid) {
	vid_atm_org(vid);
	if ((yscr < 0) || (yscr > 199) || (xscr < 0) || (xscr > 319)) {
		col = vid->brdcol;
	} else {
		adr = (yscr * 40) + (xscr >> 3);
		switch (xscr & 7) {
			case 0:
				scrbyte = vid->mrd(MADR(vid->vidPage ^ 4, adr), vid->xptr) & 0xff;
				col = (scrbyte & 7) | ((scrbyte & 0x40) >> 3); // inkTab[scrbyte & 0x7f];
				break;
			case 2:
				scrbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr) & 0xff;
				col = (scrbyte & 7) | ((scrbyte & 0x40) >> 3);
				break;
			case 4:
				scrbyte = vid->mrd(MADR(vid->vidPage ^ 4, adr + 0x2000), vid->xptr) & 0xff;
				col = (scrbyte & 7) | ((scrbyte & 0x40) >> 3);
				break;
			case 6:
				scrbyte = vid->mrd(MADR(vid->vidPage, adr + 0x2000), vid->xptr) & 0xff;
				col = (scrbyte & 7) | ((scrbyte & 0x40) >> 3);
				break;
			default:
				col = ((scrbyte & 0x38) >> 3) | ((scrbyte & 0x80) >> 4);
				break;
		}
	}
	vid_dot_full(vid, col);
}

// atm text

void vidDrawByteDD(Video* vid) {		// draw byte $scrbyte with colors $ink,$pap at double-density mode
	for (int i = 0x80; i > 0; i >>= 1) {
		vid_dot_half(vid, (scrbyte & i) ? ink : pap);
	}
}

void vidATMDoubleDot(Video* vid,unsigned char colr) {
	ink = (colr & 0x07) | ((colr & 0x40) >> 3);
	pap = ((colr & 0x38) >> 3) | ((colr & 0x80) >> 4);
	vidDrawByteDD(vid);
}

void vidDrawATMtext(Video* vid) {
	vid_atm_org(vid);
	if ((yscr < 0) || (yscr > 199) || (xscr < 0) || (xscr > 319)) {
		vid_dot_full(vid, vid->brdcol);
	} else {
		adr = 0x1c0 + ((yscr & 0xf8) << 3) + (xscr >> 3);
		if ((xscr & 3) == 0) {
			if ((xscr & 7) == 0)
				col = vid->mrd(MADR(vid->vidPage ^ 4, adr ^ 0x2000), vid->xptr) & 0xff;
			else
				col = vid->mrd(MADR(vid->vidPage ^ 4, adr + 1), vid->xptr) & 0xff;
			scrbyte = vid_text_fnt(vid, 0, xscr, yscr);
			vid->fntbyte = scrbyte;
			vidATMDoubleDot(vid,col);
		}
	}
}

// atm hardware multicolor
void vidDrawATMhwmc(Video* vid) {
	vid_atm_org(vid);
	if ((yscr < 0) || (yscr > 199) || (xscr < 0) || (xscr > 319)) {
		vid_dot_full(vid, vid->brdcol);
	} else {
		adr = (yscr * 40) + (xscr >> 3);
		if ((xscr & 3) == 0) {
			if ((xscr & 7) == 0) {
				scrbyte = vid->mrd(MADR(vid->vidPage, adr), vid->xptr);
				col = vid->mrd(MADR(vid->vidPage ^ 4, adr), vid->xptr);
			} else {
				scrbyte = vid->mrd(MADR(vid->vidPage, adr + 0x2000), vid->xptr);
				col = vid->mrd(MADR(vid->vidPage ^ 4, adr + 0x2000), vid->xptr);
			}
			vidATMDoubleDot(vid,col);
		}
		//vid->ray.ptr++;
		//if (vidFlag & VF_DOUBLE) vid->ray.ptr++;
	}
}

// baseconf text

void vidDrawEvoText(Video* vid) {
	vid_atm_org(vid);
	if ((yscr < 0) || (yscr > 199) || (xscr < 0) || (xscr > 319)) {
		vid_dot_full(vid, vid->brdcol);
	} else {
		if ((xscr & 3) == 0) {
			adr = 0x1c0 + ((yscr & 0xf8) << 3) + (xscr >> 3);
			if ((xscr & 7) == 0)
				col = vid->mrd(MADR(vid->vidPage + 3, adr + 0x3000), vid->xptr);
			else
				col = vid->mrd(MADR(vid->vidPage + 3, adr + 0x2001), vid->xptr);
			scrbyte = vid_text_fnt(vid, 1, xscr, yscr);
			vid->fntbyte = scrbyte;
			vidATMDoubleDot(vid,col);
		}
	}
}

// profi 512x240: the left byte of a pair from +#2000, the right from +0.
// v5 takes the attribute from page #38/#3A; v3 has none: ink is the color of
// the last OUT #FE, paper its inverse - which is what the border shows here.

static void vid_profi(Video* vid, int mono) {
	yscr = vid->ray.y - vid->bord.y + 24;	// (240-192)/2 = 24
	if ((yscr < 0) || (yscr > 239)) {
		vid_dot_full(vid, vid->brdcol);
	} else {
		xscr = vid->ray.x - vid->bord.x;
		if ((xscr < 0) || (xscr > 255)) {
			vid_dot_full(vid, vid->brdcol);
		} else {
			if ((xscr & 3) == 0) {
				//adr = scrAdrs[vid->idx & 0x1fff] & 0x1fff;
				adr = zx_box_pix_adr(vid->idx);
				if (xscr & 4) {
					vid->idx++;
				} else {
					adr |= 0x2000;
				}
				int pg = (vid->vidPage == 7) ? 6 : 4;
				scrbyte = vid->mrd(MADR(pg, adr), vid->xptr);
				if (mono) {
					pap = vid->brdcol & 7;
					ink = pap ^ 7;
				} else {
					col = vid->mrd(MADR(pg + 0x34, adr), vid->xptr);	// b0..2 ink, b3..5 pap, b6 inkBR, b7 papBR
					ink = (col & 0x07) | ((col & 0x40) >> 3);
					pap = ((col & 0x38) >> 3) | ((col & 0x80) >> 4);
				}
				vidDrawByteDD(vid);
			}
		}
	}
}

static void vidProfiScr(Video* vid) {vid_profi(vid, 0);}
static void vidProfiMono(Video* vid) {vid_profi(vid, 1);}

// tsconf

void vts_hblk(Video*);
void nxv_dot(Video*);
int nxv_run(Video*, int);
unsigned char* nxv_drawn(Video*);
void nxv_frm(Video*);
void nxv_wake(Video*);
void nxv_sweep(Video*);
void vts_line(Video*);
void vts_frame(Video*);
void vidDrawTSLNormal(Video*);
void vidDrawTSLExt(Video*);
void vidDrawTSLText(Video*);
void vidDrawEvoText(Video*);

// weiter

// id,(@on),(@every_visible_dot),(@HBlank),(@LineStart),(@VBlank),(@Frame)
// HWMC and TSConf's ZX screen leave atrbyte too, but no machine with them reads
// it back (ZX Evo has no floating bus); the TSConf line work runs undrawn as well,
// what it fetches is counted (vidTSRender)
static xVideoMode vidModeTab[] = {
	{VID_NORMAL, NULL, vidDrawNormal, NULL, NULL, NULL, NULL, nrm_run, VL_ATR_ZX},
	{VID_ULA_SCR, NULL, ula_dot, NULL, NULL, NULL, NULL, ula_run, VL_ATR_ZX},
	{VID_ALCO, NULL, vidDrawAlco, NULL, NULL, NULL, NULL, NULL, VL_NONE},
	{VID_HWMC, NULL, vidDrawHwmc, NULL, NULL, NULL, NULL, NULL, VL_NONE},
	{VID_ATM_EGA, NULL, vidDrawATMega, NULL, NULL, NULL, NULL, NULL, VL_NONE},
	{VID_ATM_TEXT, NULL, vidDrawATMtext, NULL, NULL, NULL, NULL, NULL, VL_FNT_ATM},
	{VID_ATM_HWM, NULL, vidDrawATMhwmc, NULL, NULL, NULL, NULL, NULL, VL_NONE},
	{VID_EVO_TEXT, NULL, vidDrawEvoText, NULL, NULL, NULL, NULL, NULL, VL_FNT_EVO},
	{VID_TSL_NORMAL, NULL, vidDrawTSLNormal, vts_hblk, vts_line, NULL, vts_frame, NULL, VL_NONE},
	{VID_TSL_16, NULL, vidDrawTSLExt, vts_hblk, vts_line, NULL, vts_frame, NULL, VL_NONE},		// vidDrawTSL16
	{VID_TSL_256, NULL, vidDrawTSLExt, vts_hblk, vts_line, NULL, vts_frame, NULL, VL_NONE},	// vidDrawTSL256
	{VID_TSL_TEXT, NULL, vidDrawTSLText, vts_hblk, vts_line, NULL, vts_frame, NULL, VL_NONE},
	{VID_PRF_MC, NULL, vidProfiScr, NULL, NULL, NULL, NULL, NULL, VL_NONE},
	{VID_PRF_MONO, NULL, vidProfiMono, NULL, NULL, NULL, NULL, NULL, VL_NONE},
	{VID_NEXT, NULL, nxv_dot, NULL, NULL, NULL, nxv_frm, nxv_run, VL_NONE, nxv_drawn, nxv_wake, nxv_sweep},
	{VID_ROBIK, NULL, vidDrawRobik, NULL, NULL, NULL, NULL, NULL, VL_NONE},


	{VID_UNKNOWN, NULL, vidDrawBorder, NULL, NULL, NULL, NULL, NULL, VL_NONE}
};

void vid_set_core(Video* vid, xVideoMode* xvm) {
	vid->cb = xvm;
	if (xvm->init)
		xvm->init(vid);
}

void vid_set_mode(Video* vid, int mode) {
	vid_still_break(vid);
	vid_unlazy(vid);
	vid_latch_at(vid);		// the old mode's bytes, where an undrawn frame keeps them
	vid->vmode = mode;
	int i = 0;
	while ((vidModeTab[i].id != VID_UNKNOWN) && (vidModeTab[i].id != mode)) {
		i++;
	}
	vid_set_core(vid, &vidModeTab[i]);
	// the Next draws a line once the ray has left it (nxv_line): its queues hold what a
	// line brings, and the ray goes on uncounted up to the next event
	vid->lazyDraw = (mode == VID_NEXT) ? (1 << 20) : 0;
	vid_latch_mark(vid);		// the new one reads back what was kept until its dots move it
}

// NOTE: VBlank starts after last HBlank

void vid_tick(Video* vid) {
	if ((vid->ray.x & vid->brdstep) == 0)
		vid->brdcol = vid->nextbrd;

	if (vid->cb->dot && !vid_skips(vid))
		vid->cb->dot(vid);
	// move ray to next dot, update counters
	vid->ray.x++;
	vid->ray.xb++;
	if (vid->ray.x >= vid->full.x) {			// new line
		vid_line(vid);					// next row of the image buffer
		vid->hblank = 0;
		vid->ray.x = 0;
		vid->snowLow = -1;				// the ULA stops fetching at the line end
		vid->snowDup = 0;
		vid->ray.y++;
		if (vid->ray.y == vid->vend.y) {		// vblank (@ start of line)
			vid->vblank = 1;
			vid_irq(vid, IRQ_VID_VBLANK);
			if (vid->cb->vbl)
				vid->cb->vbl(vid);
		}
		if (vid->ray.y >= vid->full.y) {		// new frame
			vid_frame(vid);				// complete frame image
			if (vid->nodrawNext >= 0) {
				vid_nodraw_to(vid, vid->nodrawNext);
				vid->nodrawNext = -1;
			}
			vid->idx = 0;
			vid->ray.y = 0;
			vid->vblank = 0;
			vid->fcnt++;
			vid->flash = (vid->fcnt & 0x10) ? 1 : 0;
			if (vid->cb->frm)
				vid->cb->frm(vid);
			vid->tail = 0;
			if (vid->debug)
				vid_dark_all();
		}
		if (vid->cb->line)
			vid->cb->line(vid);
		vid->vbrd = (vid->ray.y < vid->bord.y) || (vid->ray.y >= vid->send.y);
	}
	if (vid->ray.x == vid->vend.x) {			// hblank
		vid->ray.xb = 0;
		vid->ray.yb++;
		if (vid->ray.y == vid->vend.y - 1) {
			vid->ray.yb = 0;
		}
		vid->hblank = 1;
		vid_irq(vid, IRQ_VID_HBLANK);
		if (vid->cb->hbl)
			vid->cb->hbl(vid);
	}
	vid->hbrd = (vid->ray.x < vid->bord.x) || (vid->ray.x >= vid->send.x);
	// generate int
	if (vid->intFRAME) {
		vid->intFRAME--;
		if (!vid->intFRAME)
			vid->xirq(IRQ_VID_IEND, vid->xptr);
	} else if ((vid->ray.yb == vid->intAt.y) && (vid->ray.xb == vid->intAt.x) && (vid->inten & 1)) {		// added: ...and frame int enabled
		if (vid->intSkip)
			vid->intSkip = 0;
		else
			vid->xirq(IRQ_VID_INT, vid->xptr);
	}
}

// How many of the next n dots vid_tick() would do nothing for but draw and
// count: the run stops short of the line end, the border edges, the blanking
// and the interrupt edge, which are all left to vid_tick() itself. 0 when the
// very next dot is one of those.
static int vid_run_len(Video* vid, int n) {
	int x = vid->ray.x;
	int k = n;
	if (vid->full.x - 1 - x < k) k = vid->full.x - 1 - x;
	if ((vid->vend.x > x) && (vid->vend.x - 1 - x < k)) k = vid->vend.x - 1 - x;
	// the border edges only change what a dot draws: an undrawn run goes past them,
	// and so does a mode that draws its lines itself; hbrd is worked out where it ends
	// (vid_run)
	if (!vid_skips(vid) && !vid->lazyDraw) {
		if ((vid->bord.x > x) && (vid->bord.x - 1 - x < k)) k = vid->bord.x - 1 - x;
		if ((vid->send.x > x) && (vid->send.x - 1 - x < k)) k = vid->send.x - 1 - x;
	}
	if (vid->intFRAME > 0) {
		if (vid->intFRAME - 1 < k) k = vid->intFRAME - 1;
	} else if ((vid->inten & 1) && (vid->ray.yb == vid->intAt.y) && (vid->intAt.x > vid->ray.xb)) {
		if (vid->intAt.x - 1 - vid->ray.xb < k) k = vid->intAt.x - 1 - vid->ray.xb;
	}
	return k;
}

// k dots of vid_tick() in a row, where vid_run_len() says none of them is an
// event. The drawing is the same call per dot; what goes is the bookkeeping
// between them. hbrd is the one flag that changes: vid_tick() works it out for
// the dot it moves to, so the first dot still sees the value it was left.
static void vid_run(Video* vid, int k) {
	cbvid dot = vid->cb->dot;
	int x = vid->ray.x;
	int end = x + k;
	int hbrd = (x < vid->bord.x) || (x >= vid->send.x);	// the same for every dot of the run
	int done = 0;
	if (vid_skips(vid)) {
		// only the border latch, at the first dot of the run it falls on
		if (((x + vid->brdstep) & ~vid->brdstep) < end)
			vid->brdcol = vid->nextbrd;
		done = k;
	} else if (vid->hbrd != hbrd) {
		// left behind by a jump of the ray (vid_set_ray): as in vid_tick(), the
		// first dot still sees it and the rest see the real one
		if ((x & vid->brdstep) == 0)
			vid->brdcol = vid->nextbrd;
		if (dot) dot(vid);
		vid->hbrd = hbrd;
		vid->ray.x = x + 1;
		done = 1;
	}
	if (vid->cb->run && (done < k))
		done += vid->cb->run(vid, k - done);
	for (x += done; x < end; x++) {
		if ((x & vid->brdstep) == 0)
			vid->brdcol = vid->nextbrd;
		vid->ray.x = x;
		if (dot) dot(vid);
	}
	// the flags a dot leaves behind: hbrd cannot change inside a run, the
	// edges bound it, so it is worked out once for where the ray ends up
	vid->hbrd = (end < vid->bord.x) || (end >= vid->send.x);
	vid->ray.x = end;
	vid->ray.xb += k;
	if (vid->intFRAME > 0) vid->intFRAME -= k;
}

// Draws the whole dots that nsDrawFixed holds. The ray steps in fixed point ns.
static inline void vid_take_dots(Video* vid) {
	if (vid->nsDrawFixed >= vid->nsPerDotFixed) {
		long long left;
		int n = vid_count_dots(vid->nsDrawFixed, vid->nsPerDotFixed, &left);
		vid->nsDrawFixed = left;
		while (n > 0) {
			int k = vid_run_len(vid, n);
			if (k > 0) {
				vid_run(vid, k);
				n -= k;
			} else {
				vid_tick(vid);
				n--;
			}
		}
	}
}

// What the walk above used to count of the time: the dots the time completes,
// in whole ns for everything downstream (sound pacing among others), the fraction
// they are owed riding along in nsOwedFixed rather than dropped once per call.
// The walk takes the same dots as these, the same way, only later.
int vid_clock_slow(Video* vid, long long nsFixed) {
	long long f = vid->clkFixed + nsFixed;
	if (f >= vid->nsPerDotFixed) {
		long long left;
		vid_count_dots(f, vid->nsPerDotFixed, &left);
		vid->nsOwedFixed += f - left;
		f = left;
	}
	vid->clkFixed = f;
	long long whole = FIXED_TO_NS(vid->nsOwedFixed);
	vid->nsOwedFixed -= NS_TO_FIXED(whole);
	return (int)whole;
}

// the step's time so far through the same count, its whole ns left owed for the step's end
void vid_step_fold(Video* vid) {
	long long f = vid->clkFixed + vid->stepFixed;
	if (!vid->stepFixed || (f < 0)) return;
	long long left;
	vid_count_dots(f, vid->nsPerDotFixed, &left);
	vid->nsOwedFixed += f - left;
	vid->clkFixed = left;
	vid->stepFixed = 0;
}

// The same, out of line: the copy inlined in vid_sync_lazy_slow() is the hot one
__attribute__((noinline)) static void vid_take(Video* vid) {
	vid_take_dots(vid);
}

// vid_unlazy() found dots counted
void vid_unlazy_slow(Video* vid) {
	vid->nsCalmFixed = vid->nsPerDotFixed;
	vid_take(vid);
}

// How far the ray can go with nothing happening but the count: in an undrawn
// blind frame, up to the next event vid_run_len() stops at. Dots drawn in a
// run of k are the same as those drawn in two runs that add up to k, which is
// what lets vid_sync_lazy() put them off. A drawn frame is left as it was.
static inline void vid_calm(Video* vid) {
	if (vid_skips(vid))
		vid->nsCalmFixed = (vid_run_len(vid, 1 << 20) + 1) * vid->nsPerDotFixed;
	else if (vid->lazyDraw && !vid->debug)	// the debugger draws up to the ray each step
		vid->nsCalmFixed = (vid_run_len(vid, vid->lazyDraw) + 1) * vid->nsPerDotFixed;
}

void vid_sync_fixed(Video* vid, long long nsFixed) {
	vid_unlazy(vid);
	if (!nsFixed) return;			// no time passed: the tail is a no-op
	vid->nsDrawFixed += nsFixed;
	vid->stepFixed += nsFixed;
	vid_take(vid);
}

// Past the calm stretch. The dots counted and these are drawn in one go, which
// comes to the same as one call at a time; a step back in time is taken the
// way vid_sync_fixed() took it, after the dots already counted.
void vid_sync_lazy_slow(Video* vid, long long nsFixed) {
	if (nsFixed < 0) vid_unlazy(vid);
	vid->nsCalmFixed = vid->nsPerDotFixed;	// no counting while an event runs
	if (!nsFixed) return;
	vid->nsDrawFixed += nsFixed;
	vid->stepFixed += nsFixed;
	vid_take_dots(vid);
	vid_calm(vid);
}

// the dots counted are all short of the next event, so what is left of the way
// to it is known without looking again
void vid_settle_slow(Video* vid) {
	long long d = vid->nsDrawFixed;
	long long calm = vid->nsCalmFixed;
	vid_take(vid);
	vid->nsCalmFixed = calm - (d - vid->nsDrawFixed);
}


// A whole frame drawn from the memory as it stands, at once, and swapped into
// bufimg: fast mode's picture when its frames are not drawn. A copy of the video
// runs it with its interrupts cut off, so the machine sees nothing of it; the
// border is one colour and there is no multicolour - nothing the cpu does
// meanwhile is in it.
static void vid_sweep_irq(int t, void* ptr) {
	(void)t;
	(void)ptr;
}

void vid_sweep(Video* vid) {
	static Video v;
	unsigned char* scr = scrimg;
	if (vid->cb && vid->cb->sweep) {
		// a mode drawing behind the ray (VID_NEXT) draws the frame itself; the copy
		// only swaps it in
		vid->cb->sweep(vid);
		v = *vid;
		v.xirq = vid_sweep_irq;
		v.nodraw = 0;
		v.debug = 0;
		vid_frame(&v);
		vid->ray.lptr = scrimg + (vid->ray.lptr - scr);
		vid->ray.ptr = scrimg + (vid->ray.ptr - scr);
		return;
	}
	v = *vid;
	v.xirq = vid_sweep_irq;
	v.nodraw = 0;
	v.nodrawNext = -1;
	v.debug = 0;
	v.inten = 0;
	v.intFRAME = 0;
	v.ray.x = 0;
	v.ray.y = 0;
	v.ray.lptr = scrimg;
	v.ray.ptr = scrimg;
	v.idx = 0;
	v.snowLow = -1;
	v.snowDup = 0;
	v.tail = 0;
	v.hblank = 0;
	v.vblank = 0;
	v.vbrd = (v.bord.y > 0) || (v.send.y <= 0);
	v.hbrd = (v.bord.x > 0) || (v.send.x <= 0);
	v.nsOwedFixed = 0;
	v.nsCalmFixed = v.nsPerDotFixed;
	if (v.cb->frm) v.cb->frm(&v);
	if (v.cb->line) v.cb->line(&v);
	v.nsDrawFixed = (long long)v.dotPerFrame * v.nsPerDotFixed;
	vid_take_dots(&v);			// its last dot ends the frame: vid_frame() swaps
	// the machine's own ray goes on in whichever buffer is the one drawn into now
	vid->ray.lptr = scrimg + (vid->ray.lptr - scr);
	vid->ray.ptr = scrimg + (vid->ray.ptr - scr);
}
