#ifndef X_TS_GFX_H
#define X_TS_GFX_H

// Where TSConf's tiles and sprites are in RAM and what their descriptors hold (video_ts.v)

// Where line `line` of graphics tile `tile` starts. A graphics page is 64x64 tiles of
// 8x8 dots, two dots a byte: 4 bytes a tile line, 256 bytes a line across the page.
static inline int ts_gfx_adr(int page, int tile, int line) {
	return (page << 14) + (((tile & 0xfc0) << 5) | ((line & 7) << 8) | ((tile & 0x3f) << 2));
}

// n bytes on: the graphics wrap round in their line across the page
static inline int ts_gfx_next(int adr, int n) {
	return (adr & ~0xff) | ((adr + n) & 0xff);
}

// A tile map entry: tile b11..0, palette b13..12, XFlip b14, YFlip b15. Where line `line`
// of the cell starts, YFlip taken in.
static inline int ts_cell_line_adr(int page, int entry, int line) {
	int fa = ts_gfx_adr(page, entry, line);
	return (entry & 0x8000) ? (fa ^ 0x0700) : fa;
}

// the color's high nibble a map entry gets: PalSel b7..6 for the layer, b5..4 its own
static inline int ts_cell_pal(int entry, int palhi) {
	return palhi | ((entry >> 8) & 0x30);
}

// tile 0 is a hole in the layer unless its Z_EN (TSConfig b2, b3) is on
static inline int ts_cell_hole(int tconfig, int lay, int entry) {
	return !(entry & 0xfff) && !(tconfig & (lay ? 8 : 4));
}

// A sprite's record in SFILE, 6 bytes: Y b8..0, height b11..9, ACT, LEAP, YFlip; X b8..0,
// width b11..9, XFlip b15; tile b11..0, palette b15..12
#define TS_SPR_SIZE	6
#define TS_SPR_ACT	0x20		// in byte 1
#define TS_SPR_LEAP	0x40
#define TS_SPR_YF	0x80
#define TS_SPR_XF	0x80		// in byte 3

static inline int ts_spr_y(const unsigned char* p) {return p[0] | ((p[1] & 1) << 8);}
static inline int ts_spr_h(const unsigned char* p) {return (((p[1] >> 1) & 7) + 1) << 3;}
static inline int ts_spr_x(const unsigned char* p) {return p[2] | ((p[3] & 1) << 8);}
static inline int ts_spr_w(const unsigned char* p) {return (((p[3] >> 1) & 7) + 1) << 3;}
static inline int ts_spr_tile(const unsigned char* p) {return p[4] | ((p[5] & 15) << 8);}
static inline int ts_spr_pal(const unsigned char* p) {return p[5] & 0xf0;}

// the line of its graphics a sprite shows on line ln, YFlip taken in; -1: not on it
static inline int ts_spr_row(const unsigned char* p, int ln) {
	int row = (ln - ts_spr_y(p)) & 0x1ff;
	int h = ts_spr_h(p);
	if (row >= h) return -1;
	return (p[1] & TS_SPR_YF) ? (h - 1 - row) : row;
}

static inline int ts_spr_line_adr(int page, const unsigned char* p, int row) {
	return ts_gfx_adr(page, ts_spr_tile(p) + ((row & 0x1f8) << 3), row);
}

#endif
