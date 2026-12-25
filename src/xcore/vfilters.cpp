#include <QColor>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include "vfilters.h"

// Linear->sRGB conversion table
static unsigned char linear_to_srgb[256];
// sRGB->Linear conversion table
static unsigned char srgb_to_linear[256];

// helper for clamping values
static inline float clampf(float x, float lo, float hi) {
	return fminf(fmaxf(x, lo), hi);
}

#define RING_FRAMES 5
float last_gamma = 0;
uint32_t *ring_base = NULL;
static int ring_head = 0; // last frame idx
static int ring_wid = 0;
static int ring_hei = 0;

// Adaptive modes mix a pixel only after its pattern has held for a while: a moving
// picture repeats A,B,A by chance, but not for three periods. 3C counts triples.
#define AF_CONFIRM_3C	4
#define AF_RUN_MAX	15
// per pixel: frames the 2C pattern has held (low nibble), the 3C one (high)
static std::vector<unsigned char> af_runs;

static inline unsigned char run_step(unsigned char run, bool hit) {
	return hit ? (run < AF_RUN_MAX ? run + 1 : AF_RUN_MAX) : 0;
}

// A scrolling GigaScreen picture is the same page shifted between t-2 and t, and
// the other page at t is t-1 shifted by half that. Rows are searched in bands,
// so a static picture and a scroller, or two scroll layers, each get their own.
#define AF_BAND		16	// rows in a band
#define AF_SHIFT_X	16	// search range, pixels (2 a dot)
#define AF_SHIFT_Y	8	// search range, rows
typedef struct {
	int dx, dy;		// the older frame moved by this is the newer; 0,0 when the band does not scroll
} afShift;
static std::vector<afShift> af_bands;		// t-2 to t
static std::vector<afShift> af_bands_ahead;	// t+2 to t

#define AF_STILL	16	// a band with fewer changed pixels in the sample has not changed

// Picks the band's shift from a sample of its rows. Only a whole-dot half shift
// can be followed, and only a clear winner over no shift at all is taken.
// A band that stood still between two of the three frames does not alternate: it
// is a picture scrolled at a fraction of the frame rate, and following its shift
// would pair every pixel with its neighbour.
static afShift af_find_shift(const uint32_t* cur, int cstride, const uint32_t* mid, const uint32_t* old, int wid, int hei, int y0) {
	afShift res = {0, 0};
	int y1 = y0 + AF_BAND;
	if (y1 > hei) y1 = hei;
	int xa = AF_SHIFT_X, xb = wid - AF_SHIFT_X;
	if (xb <= xa) return res;
	// sampled pixels of a that differ from b moved by dx,dy, counted up to lim
	auto diff = [&](const uint32_t* a, int astride, const uint32_t* b, int dx, int dy, int lim) {
		int n = 0;
		for (int y = y0 + 1; (y < y1) && (n < lim); y += 3) {	// odd step: rows of both parities
			int yo = y - dy;
			if ((yo < 0) || (yo >= hei)) continue;
			const uint32_t* pa = a + y * astride;
			const uint32_t* pb = b + yo * wid - dx;
			for (int x = xa; x < xb; x += 2)
				n += (pa[x] != pb[x]);
		}
		return n;
	};
	auto cost = [&](int dx, int dy) {
		return diff(cur, cstride, old, dx, dy, INT_MAX);
	};
	int cost0 = cost(0, 0);
	if (cost0 < AF_STILL) return res;		// a band that changed little keeps no shift
	if ((diff(cur, cstride, mid, 0, 0, AF_STILL) < AF_STILL) || (diff(mid, wid, old, 0, 0, AF_STILL) < AF_STILL))
		return res;
	int best = -1, bdx = 0, bdy = 0;
	for (int dy = -AF_SHIFT_Y; dy <= AF_SHIFT_Y; dy++) {
		for (int dx = -AF_SHIFT_X; dx <= AF_SHIFT_X; dx += 2) {
			if ((dx && dy) || (!dx && !dy)) continue;	// along one axis at a time
			int c = cost(dx, dy);
			if ((best < 0) || (c < best)) {
				best = c;
				bdx = dx;
				bdy = dy;
			}
		}
	}
	if (best * 4 >= cost0) return res;		// no shift explains the band
	if ((bdx & 3) || (bdy & 1)) return res;		// half the shift is not a whole dot / row
	res.dx = bdx;
	res.dy = bdy;
	return res;
}

static void af_fill_shifts(std::vector<afShift>& v, const uint32_t* cur, int cstride, const uint32_t* mid, const uint32_t* old,
		int wid, int hei) {
	v.resize((hei + AF_BAND - 1) / AF_BAND);
	for (size_t b = 0; b < v.size(); b++)
		v[b] = af_find_shift(cur, cstride, mid, old, wid, hei, b * AF_BAND);
}

// A,B,A across three frames, oldest or newest first alike: c is A in the end
// frame `far`, `mid` holds B. Tried along the band's shift first, then in place -
// unless the shift shows the pixel simply moved. On a hit, *mate is B.
// A shift of an odd number of rows still tells motion, but it is not followed to
// pair: a picture interleaved by line would meet its other set of lines.
static inline bool af_triple(uint32_t c, const uint32_t* mid, int ms, const uint32_t* far, int fs, int wid, int hei,
		int x, int y, const afShift& s, uint32_t* mate) {
	bool moved = false;
	if (s.dx || s.dy) {
		int x2 = x - s.dx, y2 = y - s.dy;
		if ((x2 >= 0) && (x2 < wid) && (y2 >= 0) && (y2 < hei)) {
			uint32_t m = mid[(y - s.dy / 2) * ms + x - s.dx / 2];
			moved = (c == m);
			if (!moved && !(s.dy & 3) && (c == far[y2 * fs + x2])) {
				*mate = m;
				return true;
			}
		}
	}
	if (moved) return false;
	uint32_t m = mid[y * ms + x];
	if ((c != m) && (c == far[y * fs + x])) {
		*mate = m;
		return true;
	}
	return false;
}

#define AF_SPAN		6	// frames a pixel has to alternate for, around this one

static void ring_rotate(void) {
	ring_head = (ring_head + RING_FRAMES - 1) % RING_FRAMES;
}

static uint32_t *ring_get_frame(int i, int size) { // i = 0..4, 0 = last, 1 = last-1, ...
	return ring_base + ((ring_head + i) % RING_FRAMES) * size;
}

static void rebuild_gamma_lut(float gamma) {

	gamma = fmaxf(1.0, gamma);	// gamma <= 1 == linear blending

	const float igamma = 1.0f / gamma;
	const float maxvalue = (float)(256 - 1);

	// generating sRGB colorspace conversion tables
	for (int i = 0; i < 256; i++) {
		const float component = (float)i / maxvalue;

		// building Linear->sRGB conversion table
		float v_fwd = component <= 0.0031308f ? (12.92f * component) * maxvalue
											: (1.055f * powf(component, igamma) - 0.055f) * maxvalue;
		linear_to_srgb[i] = (unsigned char)(clampf(v_fwd, 0.0f, maxvalue) + 0.5f);

		// building sRGB->Linear conversion table
		float v_rev = component <= 0.04045f ? (component / 12.92f) * maxvalue
											: powf((component + 0.055f) / 1.055f, gamma) * maxvalue;
		srgb_to_linear[i] = (unsigned char)(clampf(v_rev, 0.0f, maxvalue) + 0.5f);
	}
	last_gamma = gamma;
}

// - Blending functions --------------------------------------------------------
// Gigascreen blending via LUTs
static uint32_t blend_2c(uint32_t p0, uint32_t p1, float ratio) {
	const double ratio_rev = 1.0 - ratio;

	// Extract RGB pixel components for current frame (RGBA packed format)
	unsigned char frame0_r = srgb_to_linear[p0 & 0xFF];
	unsigned char frame0_b = srgb_to_linear[(p0 >> 16) & 0xFF];
	unsigned char frame0_g = srgb_to_linear[(p0 >> 8) & 0xFF];

	// Extract RGB pixel components for previous frame (RGBA packed format)
	unsigned char frame1_r = srgb_to_linear[p1 & 0xFF];
	unsigned char frame1_g = srgb_to_linear[(p1 >> 8) & 0xFF];
	unsigned char frame1_b = srgb_to_linear[(p1 >> 16) & 0xFF];

	// Look up precomputed blended components in encoded (8-bit) space.
	// Alpha forced opaque: the source pixels always are, but a bare RGB OR leaves it at 0.
	return 	linear_to_srgb[int(frame1_r * ratio + frame0_r * ratio_rev)] |
			linear_to_srgb[int(frame1_g * ratio + frame0_g * ratio_rev)] << 8 |
			linear_to_srgb[int(frame1_b * ratio + frame0_b * ratio_rev)] << 16 |
			0xFF000000;
}

// 3-Color blending in linear light using LUTs
static uint32_t blend_3c(uint32_t p0, uint32_t p1, uint32_t p2, float ratio) {
	const double ratio_rev = 1.0 - ratio;

	// Decode RGB components from RGBA encoded space to linear colorspace (sRGB -> linear)
	unsigned char frame0_r = srgb_to_linear[p0 & 0xFF];
	unsigned char frame0_b = srgb_to_linear[(p0 >> 16) & 0xFF];
	unsigned char frame0_g = srgb_to_linear[(p0 >> 8) & 0xFF];

	unsigned char frame1_r = srgb_to_linear[p1 & 0xFF];
	unsigned char frame1_g = srgb_to_linear[(p1 >> 8) & 0xFF];
	unsigned char frame1_b = srgb_to_linear[(p1 >> 16) & 0xFF];

	unsigned char frame2_r = srgb_to_linear[p2 & 0xFF];
	unsigned char frame2_g = srgb_to_linear[(p2 >> 8) & 0xFF];
	unsigned char frame2_b = srgb_to_linear[(p2 >> 16) & 0xFF];

	// Encode averaged linear components back to RGBA encoded space (linear -> sRGB).
	// Alpha forced opaque: the source pixels always are, but a bare RGB OR leaves it at 0.
	// the mean as a fraction: a whole-number /3 drops up to 2/3 of a step, which
	// takes the darkest mixes down to black
	return 	linear_to_srgb[int((frame0_r + frame1_r + frame2_r) * (1.0 / 3) * ratio + frame0_r * ratio_rev)] |
			linear_to_srgb[int((frame0_g + frame1_g + frame2_g) * (1.0 / 3) * ratio + frame0_g * ratio_rev)] << 8 |
			linear_to_srgb[int((frame0_b + frame1_b + frame2_b) * (1.0 / 3) * ratio + frame0_b * ratio_rev)] << 16 |
			0xFF000000;
}

// Check if RGBA pixel has more than one color component
static bool rgb_has_multi_component(uint32_t c) {

	// Components
	uint32_t r = c & 0x000000FF; // Red
	uint32_t g = c & 0x0000FF00; // Green
	uint32_t b = c & 0x00FF0000; // Blue

	// More than one non-zero component?
	return ((r != 0) + (g != 0) + (b != 0)) > 1;
}

// blend src into dst with weight `mass` in linear space (sRGB-correct),
// then store original dst back to src for the next frame.
// sRGB colorspace in Gigascreen reference: https://hype.retroscene.org/blog/graphics/808.html
// dst is the top left corner of the shown frame inside the whole raster, so
// only that part is mixed - the ring keeps frames of exactly that size, and
// nothing is spent on the raster around it.
// reset: the frame before this one was not mixed (fast mode, rewind, mixing
// off), so the history does not lead up to it.
// ahead: the AF_AHEAD frames that follow, run ahead, or NULL; they let a flicker
// that has just started be mixed sooner.
void scrMix(unsigned char* src, unsigned char* dst, int wid, int hei, int stride, double ratio, float gamma, int mode, int reset,
		const uint32_t* ahead) {
	const double ratio_x2 = ratio * 2.0;
	int size = wid * hei;			// pixels in one frame of the ring

	// Init ring buffer pointer if not set yet
	if (ring_base == NULL) { ring_base = (uint32_t *)src; }
	// Rebuild gamma LUTs if Gamma value has changed
	if (last_gamma != gamma) { rebuild_gamma_lut(gamma); }

	// a history of another size or from before a gap would mix in a picture that
	// is not there: start it again from this frame, shown as it is
	if (reset || (wid != ring_wid) || (hei != ring_hei)) {
		ring_wid = wid;
		ring_hei = hei;
		af_runs.assign(size, 0);
		for (int i = 0; i < RING_FRAMES; i++) {
			uint32_t *pf = ring_get_frame(i, size);
			for (int y = 0; y < hei; y++)
				memcpy(pf + y * wid, dst + y * stride, wid * 4);
		}
		return;
	}

	// screen is in GL_RGBA 32-bit format: Red,Green,Blue,Alpha
	uint32_t *p0 = reinterpret_cast<uint32_t*>(dst);
	unsigned char *pr = af_runs.data();
	uint32_t *p1 = ring_get_frame(0, size);
	uint32_t *p2 = ring_get_frame(1, size);
	uint32_t *p3 = ring_get_frame(2, size);
	uint32_t *p4 = ring_get_frame(3, size);
	uint32_t *p5 = ring_get_frame(4, size);
	const uint32_t *f1 = p1;		// t-1 and t-2 from their first pixel, for the shifted reads
	const uint32_t *f2 = p2;
	int rest = wid;				// pixels left in the current line
	const int skip = stride - wid * 4;	// from a line's last pixel to the next line's first
	int x = 0, y = 0;
	const afShift* band = NULL;
	bool adaptive = (mode == AF_2C_ADAPTIVE) || (mode == AF_3C_ADAPTIVE);
	if (!adaptive) ahead = NULL;
	const uint32_t* ahead2 = ahead ? ahead + size : NULL;	// t+2; size counts down below
	if (adaptive) {
		af_fill_shifts(af_bands, p0, stride / 4, f1, f2, wid, hei);
		if (ahead) af_fill_shifts(af_bands_ahead, p0, stride / 4, ahead, ahead2, wid, hei);
		band = af_bands.data();
	}
	ring_rotate();

	while (size > 0) {
		const uint32_t c0 = *p0; // current pixel color
		const uint32_t c1 = *p1;
		const uint32_t c2 = *p2;
		const uint32_t c3 = *p3;
		const uint32_t c4 = *p4;
		const uint32_t c5 = *p5;
		uint32_t output_color = c0;
		bool multi_components;
		bool aba = false, per3, mix2 = false;
		unsigned char run2 = 0, run3;
		uint32_t mate = c1;		// what c0 is mixed with in 2C
		if (adaptive) {
			aba = af_triple(c0, f1, wid, f2, wid, wid, hei, x, y, band[y / AF_BAND], &mate);
			run2 = run_step(*pr & 0x0F, aba);
			// frames alternating around this one: run2+2 back to here, and with the
			// same pair going on ahead, two more
			int span = aba ? run2 + 2 : 0;
			uint32_t mf;
			if (aba && (span < AF_SPAN) && ahead
					&& af_triple(c0, ahead, wid, ahead2, wid, wid, hei, x, y, af_bands_ahead[y / AF_BAND], &mf)
					&& (mf == mate))
				span += 2;
			mix2 = (span >= AF_SPAN);
		}

		switch (mode) {
		// 2C+3C (adaptive)
		case AF_3C_ADAPTIVE:
			// skip static pixels
			if (c0 == c1 && c0 == c2 && !mix2) {
				*pr = 0;
				break;
			}

			// 3Color simple check
			multi_components =	rgb_has_multi_component(c0) ||
								rgb_has_multi_component(c1) ||
								rgb_has_multi_component(c2);
			// static RGB-image check
			per3 = !multi_components && c0 == c3 && c1 == c4 && c2 == c5;
			run3 = run_step(*pr >> 4, per3);
			*pr = run2 | (run3 << 4);
			if (per3 && run3 >= AF_CONFIRM_3C) {
				output_color = blend_3c(c0, c1, c2, ratio_x2);
			} else if (mix2) {
				// fallback to 2C blending
				output_color = blend_2c(c0, mate, ratio);
			}
			break;

		// 2C only (adaptive)
		case AF_2C_ADAPTIVE:
			*pr = run2;
			if (mix2)
				output_color = blend_2c(c0, mate, ratio);
			break;

		// 2C only (fullscreen)
		case AF_2C_FULL:
			// blend only on changed pixel
			if (c0 != c1)
				output_color = blend_2c(c0, c1, ratio);
			break;

		// 3C only (fullscreen)
		case AF_3C_FULL:
			// skip static pixels
			if (c0 == c1 && c0 == c2)
				break;

			output_color = blend_3c(c0, c1, c2, ratio_x2);
			break;

		default:
			break;
		}

		*p5++ = c0;				// replace most expired buffer with fresh data
		*p0++ = output_color;	// update current screen buffer with calculated color
		p1++;
		p2++;
		p3++;
		p4++;
		pr++;
		size--;
		x++;
		if (--rest == 0) {			// next line of the frame
			rest = wid;
			x = 0;
			y++;
			p0 = reinterpret_cast<uint32_t*>(reinterpret_cast<unsigned char*>(p0) + skip);
		}
	}
}

#define MIX_COLS	32	// the screen's 8x8 cells
#define MIX_ROWS	24
#define MIX_KINDS	8	// kinds of dots told apart in a cell

// a dot of a cell: this frame's colour, the mix, and with three frames mixed the one before, which tells the
// other two apart
typedef struct {
	uint32_t c[3];
} mixDot;

static bool operator==(const mixDot& a, const mixDot& b) {
	return (a.c[0] == b.c[0]) && (a.c[1] == b.c[1]) && (a.c[2] == b.c[2]);
}

enum {MIX_ONE = 0, MIX_SHAPES, MIX_ADDED};

// The cell at xa, ya: MIX_ONE - not mixed, or frames of one shape: its ink is one kind of dots and its paper
// another, whatever the colours. MIX_SHAPES - more kinds. MIX_ADDED - more too, but the ink of all is that of
// one of the frames, and the cell stood still until then: a letter come or gone once beside others.
static int mix_cell(const unsigned char* p0, int stride, int xa, int ya, int wid, const uint32_t* const* frame, int frames, bool full) {
	mixDot dot[64], kind[MIX_KINDS];
	int first[MIX_KINDS];		// a dot of each kind
	int kinds = 0;
	bool mixed = false;
	for (int i = 0; i < 64; i++) {
		const int x = xa + (i % 8) * 2;		// 2 pixels a dot
		const int at = (ya + i / 8) * wid + x;
		mixDot& d = dot[i];
		d.c[0] = frame[0][at];
		d.c[1] = reinterpret_cast<const uint32_t*>(p0 + (ya + i / 8) * stride)[x];
		d.c[2] = (frames > 2) ? frame[1][at] : 0;
		mixed |= (d.c[0] != d.c[1]);
		int k = 0;
		while ((k < kinds) && !(kind[k] == d)) k++;
		if ((k == kinds) && (kinds < MIX_KINDS)) {
			first[kinds] = i;
			kind[kinds++] = d;
		}
	}
	if (!mixed || (kinds < 3)) return MIX_ONE;
	if (!full) return MIX_SHAPES;		// the adaptive modes mix nothing that comes or goes once
	auto at = [&](int i) {return (ya + i / 8) * wid + xa + (i % 8) * 2;};
	// dots changed from frame f + 1 to f
	auto moved = [&](int f) {
		for (int i = 0; i < 64; i++)
			if (frame[f][at(i)] != frame[f + 1][at(i)]) return true;
		return false;
	};
	// changed once in the frames mixed, still in the two before them
	if (moved(frames - 1) || moved(frames) || ((frames > 2) && moved(0) && moved(1))) return MIX_SHAPES;
	for (int k = 0; k < kinds; k++) {
		// the paper: a kind that did not change (which of the still ones, the match below tells)
		const int p = at(first[k]);
		bool still = true;
		for (int f = 1; f < frames; f++) still = still && (frame[f][p] == frame[0][p]);
		for (int f = 0; still && (f < frames); f++) {
			bool same = true;
			for (int i = 0; same && (i < 64); i++)
				same = (dot[i] == kind[k]) == (frame[f][at(i)] == frame[f][p]);
			if (same) return MIX_ADDED;
		}
	}
	return MIX_SHAPES;
}

// MIX_SHAPES cells are marked, and the MIX_ADDED ones that touch a marked one: part of something that moves
int scrMixCells(const unsigned char* p0, int stride, int x0, int y0, int mode, unsigned char* cells) {
	memset(cells, 0, MIX_COLS * MIX_ROWS);
	const int wid = ring_wid;
	const int hei = ring_hei;
	if (!ring_base || (wid <= 0) || (hei <= 0)) return 0;
	const uint32_t* frame[RING_FRAMES];
	for (int i = 0; i < RING_FRAMES; i++) frame[i] = ring_get_frame(i, wid * hei);
	const int frames = ((mode == AF_3C_FULL) || (mode == AF_3C_ADAPTIVE)) ? 3 : 2;
	const bool full = (mode == AF_2C_FULL) || (mode == AF_3C_FULL);
	int kind[MIX_ROWS][MIX_COLS];
	int marks[MIX_COLS * MIX_ROWS];		// the cells marked, those before next with their neighbours looked at
	int marked = 0;
	auto mark = [&](int cx, int cy) {
		cells[cy * MIX_COLS + cx] = 1;
		marks[marked++] = cy * MIX_COLS + cx;
	};
	for (int cy = 0; cy < MIX_ROWS; cy++) {
		for (int cx = 0; cx < MIX_COLS; cx++) {
			const int xa = x0 + cx * 16;
			const int ya = y0 + cy * 8;
			kind[cy][cx] = MIX_ONE;
			if ((xa < 0) || (ya < 0) || (xa + 16 > wid) || (ya + 8 > hei)) continue;	// not all shown
			kind[cy][cx] = mix_cell(p0, stride, xa, ya, wid, frame, frames, full);
			if (kind[cy][cx] == MIX_SHAPES) mark(cx, cy);
		}
	}
	for (int next = 0; next < marked; next++) {
		const int cx = marks[next] % MIX_COLS;
		const int cy = marks[next] / MIX_COLS;
		for (int y = std::max(cy - 1, 0); y <= std::min(cy + 1, MIX_ROWS - 1); y++)
			for (int x = std::max(cx - 1, 0); x <= std::min(cx + 1, MIX_COLS - 1); x++)
				if ((kind[y][x] == MIX_ADDED) && !cells[y * MIX_COLS + x]) mark(x, y);
	}
	return marked;
}
