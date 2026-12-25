#ifndef X_TSU_LINE_H
#define X_TSU_LINE_H

#include <stdint.h>

// What TSConf's tile/sprite unit has time for in a line (zx-evo, video_ts.v, video_ts_render.v,
// arbiter.v). A line of it runs 448 dots from its window's left edge to the next line's,
// a DRAM cycle a dot; the bitmap and the CPU take theirs first.

#define TSU_DOTS	448
#define TSU_HBLANK	88		// hcount of the first dot shown
#define TSU_PRE		24		// dots before the line: the bitmap is fetched from up to 21 ahead
#define TSU_BITS	8		// words of a mask of TSU_PRE + TSU_DOTS dots
#define TSU_MARKS	(TSU_BITS + TSU_DOTS / 64)	// and of one with the line after it
#define TSU_SPRITES	85
#define TSU_OPS		(TSU_SPRITES + 2 * 48 + 2)

// the bitmap of a raster line, as the arbiter sees it. Dots are counted from the start
// of the blanking (hcount)
typedef struct {
	unsigned char on;		// it is fetched on this line
	unsigned char mode;		// VConfig b1..0
	unsigned char xoff;		// what the X offset moves the fetch by, 0..3
	short beg, end;
} tsuBmp;

// the word stream a line leaves to the next one
typedef struct {
	int adr;			// next byte of graphics
	short x;			// next dot
	signed char step;		// 1, -1: X flip
	unsigned char pal;
	unsigned char words;		// words of it the next line starts with
	unsigned char spill;		// dots of a word this line had begun, from sadr and sx on
	int sadr;
	short sx;
	signed char sstep;
	unsigned char spal;
} tsuTail;

// what a line is drawn from
typedef struct {
	tsuBmp bmp;
	unsigned char tconfig;		// TSConfig
	unsigned char prefetch;		// the tile map is read on this line
	unsigned char ntiles;		// video_mode.v x_tiles
	short beg;			// the window's left edge, in hcount
	short ln;			// line of the window, 0..287
	unsigned short xo[2], yo[2];
	unsigned char gpage[2], pal[2];
	unsigned char spage;
	unsigned char sfile[0x200];
} tsuLine;

// a run of dots to draw, in the order drawn
typedef struct {
	int adr;
	short x;
	short dots;
	signed char step;
	unsigned char pal;
	unsigned char lay;		// 0..4: S0 T0 S1 T1 S2
} tsuOp;

typedef struct {
	int nops;
	int cut;			// not all of the line was drawn
	tsuTail tail;
	tsuOp ops[TSU_OPS];
} tsuRun;

// cpu: bit TSU_PRE + n is a DRAM cycle the CPU asks for at dot n of the line.
// next: the bitmap of the raster line that follows. tmb: the tile map rows, by layer
void tsu_line_run(const tsuLine* l, const tsuBmp* next, const uint64_t* cpu,
	unsigned short tmb[2][4][64], const tsuTail* tail, tsuRun* run);
// DRAM cycles the bitmap takes of a line
int tsu_bmp_words(const tsuBmp* b);
// the hcounts the blocks of its fetch start in: from..to-1
void tsu_bmp_window(const tsuBmp* b, int* from, int* to);
// arbiter.v's blocks by VConfig b1..0: dots of one, words the bitmap needs in it
extern const unsigned char tsuBlk[4], tsuBlkNeed[4];

#endif
