// Random lines for TSConf's tile/sprite unit: registers, sprites, a tile map, graphics and
// the cpu's DRAM cycles, all from the scene's number. Plain enough for the Verilog bench
// that made expected.txt to include (README.md).

#include <stdint.h>
#include <string.h>

#define SC_LINES	40		// in a row: a line may start with what the one before left
#define SC_WARM		8		// not compared: the first may have a line before it
#define SC_TMPAGE	0x20
#define SC_T0GPAGE	0x4b		// their low bits are dropped
#define SC_T1GPAGE	0x57
#define SC_SGPAGE	0x45
#define SC_VPAGE	0x60		// the bitmap: zeroes

typedef struct {
	int vconf, tsconf, palsel, t0x, t1x, t0y, t1y, gx;
	int cpumode, cpua, cpub;
	int seed, hole;
	int first;			// line of the window
	unsigned char sf[512];
} tsuScene;

// video_mode.v, by VConfig b7..6
static const int scBegX[4] = {140, 108, 108, 88};
static const int scEndX[4] = {396, 428, 428, 448};
static const int scBegY[4] = {80, 76, 56, 32};
static const int scEndY[4] = {272, 276, 296, 320};
static const int scTiles[4] = {34, 42, 42, 47};

static uint32_t sc_hash(uint32_t a) {
	a ^= a >> 16;
	a *= 0x7feb352d;
	a ^= a >> 15;
	a *= 0x846ca68b;
	return a ^ (a >> 16);
}

static uint32_t scRnd;

static uint32_t sc_rnd(void) {
	scRnd ^= scRnd << 13;
	scRnd ^= scRnd >> 17;
	scRnd ^= scRnd << 5;
	return scRnd;
}

static int sc_range(int a, int b) {
	return a + sc_rnd() % (b - a + 1);
}

// a byte of RAM
static int sc_mem(const tsuScene* s, int adr) {
	int page = adr >> 14;
	if (page >= SC_VPAGE) return 0;
	if (page != SC_TMPAGE) return sc_hash(adr + s->seed * 13) & 255;
	int w = sc_hash((adr >> 1) * 7 + s->seed);
	if ((int)(sc_hash(w) % 100) < s->hole) w &= 0xf000;
	return ((adr & 1) ? (w >> 8) : w) & 255;
}

// the cpu asks for a DRAM cycle at dot h of raster line v, both from the blanking on
static int sc_cpu(const tsuScene* s, int v, int h) {
	int k = v * 448 + h;
	if (!s->cpumode) return 0;
	if (s->cpumode == 1) return (k % s->cpua) == (s->cpub % s->cpua);
	return (int)(sc_hash(k + s->seed * 31) % 100) < s->cpua;
}

static int sc_window(const tsuScene* s) {
	return (s->tsconf & 1) ? 3 : (s->vconf >> 6);
}

static void sc_make(tsuScene* s, int n) {
	scRnd = sc_hash(n + 1) | 1;
	for (int i = 0; i < 5; i++) sc_rnd();
	memset(s, 0, sizeof(*s));
	s->seed = n;
	s->vconf = sc_range(0, 3) << 6;
	s->vconf |= sc_range(0, 3);
	if (!sc_range(0, 4)) s->vconf |= 0x20;
	if (sc_range(0, 5)) s->tsconf |= 0x80;
	if (!sc_range(0, 2)) s->tsconf |= 0x20;
	if (!sc_range(0, 2)) s->tsconf |= 0x40;
	if (sc_range(0, 1)) s->tsconf |= 0x04;
	if (sc_range(0, 1)) s->tsconf |= 0x08;
	if (!sc_range(0, 5)) s->tsconf |= 0x01;
	s->palsel = sc_rnd() & 0xf0;
	s->t0x = sc_rnd() & 255;
	s->t1x = sc_rnd() & 255;
	s->t0y = sc_rnd() & 255;
	s->t1y = sc_rnd() & 255;
	if (!sc_range(0, 1)) s->gx = sc_range(0, 7);
	s->hole = sc_range(0, 3) * 33;
	s->cpumode = sc_range(0, 2);
	s->cpua = (s->cpumode == 1) ? sc_range(3, 20) : sc_range(1, 40);
	s->cpub = sc_range(0, 19);
	int m = sc_window(s);
	if (!sc_range(0, 4)) s->first = scEndY[m] - scBegY[m] - SC_LINES;
	int tall = sc_range(0, 3);
	int count = sc_range(4, 85);
	int leap = sc_range(0, 12) * 4 + 3;
	int wide = sc_range(0, 2) * 3;
	for (int i = 0; i < 85; i++) {
		unsigned char* p = s->sf + i * 6;
		int y = (s->first + sc_range(-40, 40)) & 511;
		int x = sc_range(0, 1) ? (int)(sc_rnd() & 511) : sc_range(0, 300);
		int ys = sc_range(tall, 7);
		int xs = sc_range(wide, 7);
		p[0] = y;
		p[1] = (y >> 8) | (ys << 1);
		if ((i < count) && sc_range(0, 9)) p[1] |= 0x20;
		if (!sc_range(0, leap)) p[1] |= 0x40;
		if (sc_range(0, 1)) p[1] |= 0x80;
		p[2] = x;
		p[3] = (x >> 8) | (xs << 1);
		if (sc_range(0, 1)) p[3] |= 0x80;
		p[4] = sc_rnd();
		p[5] = sc_rnd();
	}
}

// what a line shows into the scenes' sum: the text mode puts out the low nibble only
static uint32_t sc_sum(uint32_t h, const tsuScene* s, const unsigned char* dots, int n) {
	int mask = ((s->vconf & 3) == 3) ? 15 : 255;
	for (int i = 0; i < n; i++) h = (h ^ ((dots[i] & 15) ? (dots[i] & mask) : 0)) * 0x01000193;
	return h;
}
