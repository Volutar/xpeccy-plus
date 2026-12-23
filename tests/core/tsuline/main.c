// What TSConf's tile/sprite unit has time for in a line (video/tsu_line.c) against the
// original Verilog: the sums in expected.txt are of the dots the Verilog put out.
//
//	tsuline-bench [first scene, scenes in a sum, sums]	(none: 24 sums of 25 and three scenes more)

#include <stdio.h>
#include <stdlib.h>

#include "video/tsu_line.h"
#include "scene.h"

static tsuBmp bitmap_of(const tsuScene* s, int v) {
	tsuBmp b;
	int r = s->vconf >> 6;
	b.on = !(s->vconf & 0x20) && (v >= scBegY[r]) && (v < scEndY[r]);
	b.mode = s->vconf & 3;
	b.xoff = (b.mode == 2) ? (s->gx & 1) : (s->gx & 3);
	b.beg = scBegX[r];
	b.end = scEndX[r];
	return b;
}

static void map_rows(const tsuScene* s, int ln, unsigned short tmb[2][4][64]) {
	for (int t = 0; t < 2; t++) {
		int y = t ? s->t1y : s->t0y;
		for (int r = ln >> 3; r <= (ln >> 3) + 1; r++) {
			for (int c = 0; c < 64; c++) {
				int a = (SC_TMPAGE << 14) | (((r + (y >> 3)) & 63) << 8) | (t << 7) | (c << 1);
				tmb[t][r & 3][c] = sc_mem(s, a) | (sc_mem(s, a | 1) << 8);
			}
		}
	}
}

int main(int argc, char** argv) {
	int first = (argc > 1) ? atoi(argv[1]) : 0;
	int each = (argc > 2) ? atoi(argv[2]) : 25;
	int sums = (argc > 3) ? atoi(argv[3]) : 24;
	// a hole of the next line's map in the last clock but one
	static const int extra[3] = {3537, 3720, 4988};
	int more = (argc > 1) ? 0 : 3;
	static tsuScene s;
	static tsuLine l;
	static tsuRun run;
	static unsigned short tmb[2][4][64];
	int cut = 0, late = 0;
	printf("== rtl\n");
	for (int g = 0; g < sums + more; g++) {
		uint32_t h = 0x811c9dc5;
		int from = (g < sums) ? (first + g * each) : extra[g - sums];
		int to = (g < sums) ? (from + each) : (from + 1);
		for (int n = from; n < to; n++) {
			sc_make(&s, n);
			tsuTail tail;
			memset(&tail, 0, sizeof(tail));
			memset(&l, 0, sizeof(l));
			int m = sc_window(&s);
			l.tconfig = s.tsconf;
			l.ntiles = scTiles[m];
			l.beg = scBegX[m];
			l.xo[0] = s.t0x;
			l.xo[1] = s.t1x;
			l.yo[0] = s.t0y;
			l.yo[1] = s.t1y;
			l.gpage[0] = SC_T0GPAGE;
			l.gpage[1] = SC_T1GPAGE;
			l.spage = SC_SGPAGE;
			l.pal[0] = (s.palsel << 2) & 0xc0;
			l.pal[1] = s.palsel & 0xc0;
			memcpy(l.sfile, s.sf, sizeof(l.sfile));
			for (int k = 0; k < SC_LINES; k++) {
				l.ln = s.first + k;
				int v = scBegY[m] + l.ln - 1;		// drawn during the line before
				l.bmp = bitmap_of(&s, v);
				tsuBmp next = bitmap_of(&s, v + 1);
				l.prefetch = l.ln < scEndY[m] - scBegY[m] - 8;
				map_rows(&s, l.ln, tmb);
				uint64_t cpu[TSU_BITS] = {0};
				for (int i = 0; i < TSU_PRE + TSU_DOTS; i++) {
					int d = v * 448 + l.beg - TSU_PRE + i;
					if (sc_cpu(&s, (d / 448) % 320, d % 448)) cpu[i >> 6] |= 1ULL << (i & 63);
				}
				tsuTail in = tail;
				tsu_line_run(&l, &next, cpu, tmb, &in, &run);
				tail = run.tail;
				unsigned char dots[512] = {0};
				for (int i = 0; i < run.nops; i++) {
					const tsuOp* o = &run.ops[i];
					int a = o->adr, x = o->x;
					for (int d = 0; d < o->dots; d++) {
						int b = sc_mem(&s, a);
						int c = (d & 1) ? (b & 15) : (b >> 4);
						if (c) dots[x & 511] = o->pal | c;
						if (d & 1) a = (a & ~255) | ((a + 1) & 255);
						x += o->step;
					}
				}
				if (k < SC_WARM) continue;
				h = sc_sum(h, &s, dots, scEndX[m] - scBegX[m]);
				cut += run.cut;
				late += in.words != 0;
			}
		}
		printf("scenes %d-%d: %08X\n", from, to - 1, h);
	}
	fprintf(stderr, "%d lines cut, %d with a tail\n", cut, late);
	return 0;
}
