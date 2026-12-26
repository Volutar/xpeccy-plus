#pragma once

#include <stdint.h>

enum {
	AF_2C_FULL = 0,
	AF_2C_ADAPTIVE,
    AF_3C_FULL,
	AF_3C_ADAPTIVE
};

#define AF_AHEAD	2	// frames the look ahead runs

// ahead: the AF_AHEAD frames after this one, wid x hei each, back to back, or NULL
void scrMix(unsigned char *src, unsigned char *p0, int wid, int hei, int stride, double mass, float gamma, int mode, int reset,
	const uint32_t* ahead);

#define MIX_COLS	32	// the 8x8 cells of a 256x192 screen
#define MIX_ROWS	24
#define MIX_CELLS	(MIX_COLS * MIX_ROWS)

// After scrMix, while its history still ends with that frame: the cells (MIX_CELLS bytes, 0 or 1) of the
// screen at x0, y0 of the mixed picture p0 where frames of different shapes were mixed; how many
int scrMixCells(const unsigned char* p0, int stride, int x0, int y0, int mode, unsigned char* cells);
