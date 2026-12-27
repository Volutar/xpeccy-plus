// The Next KS3 (issue 5, core 3.03.03) beside the Next (issue 2, core 3.02.03):
//	--ks3 ddmakit.bin	what ddmakit measures on each: its screen, and a sum of its raw data
//	--ks3 clocks		the clocks of every opcode at 28 MHz with NR 07 b2 clear, and which of
//				them b2 shortens
//	--ks3 board		the board's registers and memory, snapshots, a DMA job through one
//	--ks3 speed		what a change of the CPU's speed takes, on each
//	--ks3 config		config mode over the BRAM pages, the board's buttons, the FPGA's temperature
//
// ddmakit is asm/ddmakit.asm: the same program runs on a real Next.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "cpu/Z80/z80.h"
#include "filetypes/filetypes.h"
#include "filetypes/szx.h"
#include "hardware/zxnext.h"
#include "npinput.h"

static int failures;

static void check(const char* name, int ok) {
	printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

#define SRAM_PAGE(p)	(0x40000 + (p) * 0x2000)

static Computer* machine(int ks3) {
	Computer* comp = compCreate();
	compSetHardware(comp, ks3 ? "ZXNextKS3" : "ZXNext");
	compSetBaseFrq(comp, 3.5);
	compReset(comp, RES_DEFAULT);
	comp->flgBOOT = 0;
	comp->next->configMode = 0;
	comp->next->nr[0x80] = 0;
	comp->next->nr[0x83] = 0xff;
	comp->next->nr[0x8c] = 0;
	comp->next->p123b = 0;
	static const int pages[8] = {0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27};
	for (int i = 0; i < 8; i++) next_mmu_set(comp, i, pages[i]);
	comp->cpu->regSP = 0xbff0;
	comp->cpu->flgIFF1 = 0;
	comp->cpu->flgIFF2 = 0;
	return comp;
}

static unsigned char* cell(Computer* comp, int adr) {
	return comp->mem->ramData + SRAM_PAGE(0x20 + (adr >> 13)) + (adr & 0x1fff);
}

static void put(Computer* comp, int adr, const unsigned char* d, int n) {
	for (int i = 0; i < n; i++) *cell(comp, adr + i) = d[i];
}

static int nextreg(Computer* comp, int r, int v) {
	unsigned char c[8] = {0xed, 0x91, r, v};
	put(comp, 0x8000, c, 4);
	comp->cpu->regPC = 0x8000;
	compExec(comp);
	comp->cpu->regPC = 0x8000;
	*cell(comp, 0x8000) = 0;
	compExec(comp);			// the write has landed
	return next_nr_peek(comp, r);
}

// == ddmakit ==

static int kit(const char* path) {
	unsigned char bin[0x4000];
	FILE* f = fopen(path, "rb");
	if (!f) {
		fprintf(stderr, "can't open %s\n", path);
		return 1;
	}
	int n = fread(bin, 1, sizeof(bin), f);
	fclose(f);
	for (int ks3 = 0; ks3 < 2; ks3++) {
		printf("== %s\n", ks3 ? "ddmakit ks3" : "ddmakit next");
		Computer* comp = machine(ks3);
		next_mmu_set(comp, 4, 4);
		next_mmu_set(comp, 5, 5);
		next_mmu_set(comp, 6, 0x28);
		memcpy(comp->mem->ramData + SRAM_PAGE(4), bin, n);
		comp->cpu->regPC = 0x8000;
		// it ends in a write to FFFF, the last byte of page DF
		next_mmu_set(comp, 7, 0xdf);
		unsigned char* end = comp->mem->ramData + SRAM_PAGE(0xe0) - 1;
		*end = 0x55;
		int steps = 0;
		while ((*end == 0x55) && (steps++ < 4000000)) compExec(comp);
		check("ends", *end != 0x55);
		const unsigned char* t = comp->mem->ramData + SRAM_PAGE(5) + 0x800;
		for (int y = 0; y < 24; y++) {
			char line[33];
			memcpy(line, t + y * 32, 32);
			int e = 32;
			while (e && (line[e - 1] == ' ')) e--;
			line[e] = 0;
			if (e) printf("%s\n", line);
		}
		unsigned s = 1, s2 = 0;
		for (int i = 0; i < 0x4000; i++) {
			s = (s + comp->mem->ramData[SRAM_PAGE(0x2a) + i]) % 65521;
			s2 = (s2 + s) % 65521;
		}
		printf("raw data %04X%04X\n", s2, s);
		compDestroy(comp);
	}
	return failures ? 1 : 0;
}

// == the clocks of every opcode ==

static int op_clocks(Computer* comp, const unsigned char* pre, int n, int op) {
	CPU* cpu = comp->cpu;
	unsigned char c[8] = {0};
	int len = 0;
	for (int i = 0; i < n; i++) c[len++] = pre[i];
	if (n == 2) c[len++] = 1;		// DD CB d op
	c[len++] = op;
	c[len] = 0x01;
	c[len + 1] = 0x90;
	put(comp, 0x9001, c, 8);
	cpu->regPC = 0x9001;
	cpu->regSP = 0xbf00;
	cpu->regHL = 0xa000;
	cpu->regDE = 0xa200;
	cpu->regBC = 0x0201;
	cpu->regIX = 0xa400;
	cpu->regIY = 0xa500;
	cpu->regA = 0;
	cpu->flgZ = cpu->flgC = cpu->flgPV = cpu->flgS = 0;
	cpu->flgIFF1 = cpu->flgIFF2 = 0;
	cpu->flgHALT = 0;
	long long t = comp->tickTotal;
	compExec(comp);
	while ((cpu->regPC > 0x9001) && (cpu->regPC < 0x9001 + n)) compExec(comp);
	return (int)(comp->tickTotal - t);
}

// HALT, the prefixes, and what writes to a port or a register; k: the set
static int op_skipped(int k, int op) {
	int base = (k == 0) || (k == 3);		// no prefix, DD
	switch (op) {
		case 0x76: return base || (k == 2);
		case 0xcb: case 0xdd: case 0xed: case 0xfd: case 0xd3: return base;
		case 0x91: case 0x92: return k == 2;
	}
	return 0;
}

static int clocks(void) {
	static const struct {const char* name; unsigned char pre[2]; int n;} set[] = {
		{"no prefix", {0, 0}, 0}, {"CB", {0xcb, 0}, 1}, {"ED", {0xed, 0}, 1}, {"DD", {0xdd, 0}, 1}, {"DD CB", {0xdd, 0xcb}, 2}
	};
	Computer* comp = machine(1);
	nextreg(comp, 7, 3);
	for (int k = 0; k < 5; k++) {
		printf("== ks3 clocks %s\n", set[k].name);
		for (int row = 0; row < 16; row++) {
			printf("%X0", row);
			for (int i = 0; i < 16; i++) {
				int op = (row << 4) | i;
				if (op_skipped(k, op)) {
					printf("  -   ");
					continue;
				}
				comp->cpu->flgFAST = 0;
				int a = op_clocks(comp, set[k].pre, set[k].n, op);
				comp->cpu->flgFAST = 1;
				int b = op_clocks(comp, set[k].pre, set[k].n, op);
				if (a == b) printf(" %2d   ", a);
				else printf(" %2d:%-2d", a, b);
			}
			printf("\n");
		}
	}
	compDestroy(comp);
	return 0;
}

// == the board ==

static unsigned sum(Computer* comp, int from, int len) {
	unsigned h = 2166136261u;
	for (int i = 0; i < len; i++) h = (h ^ comp->mem->ramData[from + i]) * 16777619u;
	return h;
}

// a snapshot of one machine loaded into another
static int carry(Computer* from, Computer* to) {
	szxBuf z;
	int ok = !szx_build(from, &z) && !z.fail && (loadSZX_buf(to, z.data, z.len) == ERR_OK);
	free(z.data);
	return ok;
}

// a rectangle of 64 rows of 32, past the MMU to the upper 2 MB, slowed by the prescaler
static const unsigned char job[] = {
	0x83, 0xc3, 0xd7, 0x08, 0xdb, 0x31, 0xe3, 32, 0, 0xe7, 64, 0, 0xeb, 40, 0, 0xef, 0x00, 0x01, 0xf3, 0x07,
	0x7d, 0x00, 0x20, 0x10, 0x00, 0x54, 0x02, 0x50, 0x22, 0x03, 0xcd, 0x80, 0xff, 0x82, 0xdf, 0x07, 0xcf, 0x87
};

static void job_start(Computer* comp) {
	for (int i = 0; i < 0x1000; i++) comp->mem->ramData[0x82000 + i] = (i * 7) ^ (i >> 5);
	unsigned char c[] = {0x21, 0x00, 0x90, 0x01, 0x6b, sizeof(job), 0xed, 0xb3, 0x18, 0xfe};
	put(comp, 0x9000, job, sizeof(job));
	put(comp, 0x8000, c, sizeof(c));
	comp->cpu->regPC = 0x8000;
}

static int board(void) {
	printf("== ks3 board\n");
	Computer* old = machine(0);
	Computer* comp = machine(1);
	for (int i = 0; i < 2; i++) {
		Computer* c = i ? comp : old;
		printf("%s: NR 00 %02X 01 %02X 0E %02X 0F %02X, 07 after C7 %02X, A0 after FF %02X, %d MB\n", i ? "KS3" : "Next", next_nr_peek(c, 0),
			next_nr_peek(c, 1), next_nr_peek(c, 0x0e), next_nr_peek(c, 0x0f), nextreg(c, 7, 0xc7), nextreg(c, 0xa0, 0xff),
			c->mem->ramSize >> 20);
	}
	nextreg(comp, 0x7f, 0xa5);
	nextreg(comp, 2, 1);
	printf("KS3 after a soft reset: NR 07 %02X 7F %02X A0 %02X\n", next_nr_peek(comp, 7), next_nr_peek(comp, 0x7f), next_nr_peek(comp, 0xa0));
	check("cell pages: 0xE0 on 4 MB", comp_cell_pages(comp, CELL_RAM) == 0xe0);
	compDestroy(comp);

	// the job whole, and cut by a snapshot in the middle, loaded into another KS3
	Computer* a = machine(1);
	Computer* b = machine(1);
	job_start(a);
	for (int i = 0; i < 20000; i++) compExec(a);
	unsigned whole = sum(a, 0x31ff00, 0x5000);
	int moved = a->mem->ramData[0x31ff82] == 14;
	int skip = a->mem->ramData[0x31ff81] == 0;		// 7, the transparent value
	int edge = a->mem->ramData[0x320080] == 0x19;		// row 1, past the 64K
	check("rows past the MMU, above 2 MB, across 64K", moved && edge);
	check("the transparent value left out", skip);
	compDestroy(a);
	a = machine(1);
	job_start(a);
	int cut = 0;
	for (int i = 0; (i < 20000) && !cut; i++) {
		compExec(a);
		cut = (a->next->ddma.row == 20) && a->next->ddma.col;
	}
	check("stopped inside a row", cut);
	int ok = carry(a, b) && b->next->ks3;
	for (int i = 0; ok && (i < 20000); i++) compExec(b);
	check("the rest after a snapshot", ok && (whole == sum(b, 0x31ff00, 0x5000)));
	// NR 07 b2 comes back with the CPU's flags, on this board alone
	nextreg(a, 7, 7);
	ok = carry(a, b) && a->cpu->flgFAST && b->cpu->flgFAST;
	ok = ok && carry(old, old) && !old->cpu->flgFAST;
	check("the faster Z80 after a snapshot", ok);
	// an SPI transfer of a time to come, in a damaged file: the CPU would wait for it
	a->next->spiT = 1LL << 40;
	ok = carry(a, b) && (b->next->spiT == -1);
	check("a damaged file's SPI time", ok);
	// a file knows its board
	check("hw ids", (hw_snap_id(b->hw) != hw_snap_id(old->hw)) && (findHardwareSnap(hw_snap_id(b->hw)) == b->hw)
		&& (findHardwareSnap(hw_snap_id(old->hw)) == old->hw));
	compDestroy(a);
	compDestroy(b);
	compDestroy(old);
	return failures ? 1 : 0;
}

// == a change of speed ==

// the CLK_28 from PC to end, a program of NEXTREGs, NOPs and LDs
static long long run_to(Computer* comp, int pc, int end) {
	comp->cpu->regPC = pc;
	long long t = nx_now(comp);
	for (int i = 0; (comp->cpu->regPC != end) && (i < 100000); i++) compExec(comp);
	return nx_now(comp) - t;
}

// NEXTREG 07, v
static int speed_reg(unsigned char* c, int v) {
	c[0] = 0xed;
	c[1] = 0x91;
	c[2] = 7;
	c[3] = v;
	return 4;
}

// LD A,v; OUT (C),A
static int speed_out(unsigned char* c, int v) {
	c[0] = 0x3e;
	c[1] = v;
	c[2] = 0xed;
	c[3] = 0x79;
	return 4;
}

// There and back with 0-3 NOPs after each, in CLK_28 a round. Real machines gave the first
// five pairs: an N-Go with core 3.02.00 and a KS3 with 3.02.04 (the Next), a KS3 with 3.03.03.
// Their kit's numbers are a T-state of the second speed more, its timer's code (128 T in 128
// rounds). 7 - 14 MHz is what the core's clock tree gives, simulated
static void speed_pairs(Computer* comp, int ks3) {
	static const char* mhz[4] = {"3.5", "7", "14", "28"};
	static const struct {unsigned char a, b; short want[2][4];} pair[] = {
		{2, 3, {{68, 82, 94, 108}, {62, 74, 86, 98}}},
		{1, 3, {{108, 132, 152, 172}, {104, 124, 144, 164}}},
		{0, 3, {{200, 240, 264, 304}, {184, 224, 256, 296}}},
		{0, 1, {{248, 296, 344, 392}, {248, 296, 344, 392}}},
		{0, 2, {{208, 248, 288, 328}, {208, 248, 288, 328}}},
		{1, 2, {{132, 156, 180, 204}, {132, 156, 180, 204}}}
	};
	enum {ROUNDS = 64};
	for (unsigned i = 0; i < sizeof(pair) / sizeof(pair[0]); i++) {
		int ok = 1;
		printf("%s - %s MHz:", mhz[pair[i].a], mhz[pair[i].b]);
		for (int nops = 0; nops < 4; nops++) {
			unsigned char c[(ROUNDS + 1) * 14 + 1];
			int n = 0;
			memset(c, 0, sizeof(c));
			for (int r = 0; r <= ROUNDS; r++) {
				n += speed_reg(c + n, pair[i].a) + nops;
				n += speed_reg(c + n, pair[i].b) + nops;
			}
			int round = n / (ROUNDS + 1);
			nextreg(comp, 7, pair[i].b);
			put(comp, 0x8100, c, n + 1);
			run_to(comp, 0x8100, 0x8100 + round);
			double t = (double)run_to(comp, 0x8100 + round, 0x8100 + n) / ROUNDS;
			double d = t - pair[i].want[ks3][nops];
			printf(" %.1f", t);
			ok = ok && (d >= -1) && (d <= 1);	// its phase may drift over the rounds
		}
		printf("%s\n", ok ? "" : " FAIL");
		if (!ok) failures++;
	}
}

// NR 03's timing, in effect from the next frame on, and line 20 of the picture under it
static void timing_at20(Computer* comp, int nr3) {
	int hc, vc, cvc;
	nextreg(comp, 3, nr3);
	do {
		nextreg(comp, 7, 0);		// only passes the time
		next_counters(comp, &hc, &vc, &cvc);
	} while ((vc != 20) || (comp->next->timing != ((nr3 >> 4) & 7) - 1));
}

// All the changes at 14 phases each from line 20 of the picture, the code in memory that is
// contended or not. The totals are the emulator's own, no machine's: programs like this one
// were compared with the core simulated, read by read, when they were made
static void speed_contended(Computer* comp) {
	static const struct {const char* name; int nr3, page;} tim[] = {{"48K", 0x90, 0x0b}, {"128K", 0xa0, 3}, {"+3", 0xb0, 9}};
	static unsigned char c[0x1800];
	for (int k = 0; k < 6; k++) {
		int cont = k & 1;
		int page = cont ? tim[k >> 1].page : 0x23;
		int n = 0;
		memset(c, 0, sizeof(c));
		for (int i = 0; i < 16 * 14; i++) {
			int a = i & 3, b = (i >> 2) & 3, ph = i >> 4;
			if (a == b) continue;
			n += speed_reg(c + n, 0) + ph % 6;
			n += speed_reg(c + n, a) + (ph * 5 + b) % 8;
			n += speed_reg(c + n, b);
			c[n++] = 0x7e;			// LD A,(HL)
		}
		n += speed_reg(c + n, 0) + 1;
		next_mmu_set(comp, 3, page);
		memcpy(comp->mem->ramData + SRAM_PAGE(page), c, n);
		comp->cpu->regHL = 0x6000;
		timing_at20(comp, tim[k >> 1].nr3);
		printf("%s, %scontended: %lld\n", tim[k >> 1].name, cont ? "" : "not ", run_to(comp, 0x6000, 0x6000 + n));
	}
}

// A change under way goes with a snapshot: two machines at each step of changes in contended
// memory, one of them out of the other's snapshot, have the same state before and after it
static void speed_carry(int ks3) {
	Computer* a = machine(ks3);
	Computer* b = machine(ks3);
	unsigned char c[0x1000];
	int n = 0;
	memset(c, 0, sizeof(c));
	for (int i = 0; i < 24; i++) {
		n += speed_reg(c + n, 3) + i % 7;
		c[n++] = (i & 1) ? 0x23 : 0x7e;		// INC HL, LD A,(HL): phases of their own
		n += speed_reg(c + n, (i % 4) ? 0 : 1 + i % 3) + i % 5;
	}
	next_mmu_set(a, 3, 3);
	memcpy(a->mem->ramData + SRAM_PAGE(3), c, n);
	timing_at20(a, 0xa0);
	a->cpu->regPC = 0x6000;
	int same = 1;
	long long most = 0;
	while (same && (a->cpu->regPC < 0x6000 + n)) {
		same = carry(a, b);
		memcpy(b->sysflag, a->sysflag, sizeof(a->sysflag));	// the host's are not in a snapshot
		same = same && (szx_ext_sum(a, 0, NULL, NULL) == szx_ext_sum(b, 0, NULL, NULL));
		compExec(a);
		compExec(b);
		same = same && (nx_now(a) == nx_now(b)) && (szx_ext_sum(a, 0, NULL, NULL) == szx_ext_sum(b, 0, NULL, NULL));
		if (a->next->speedX - a->next->speedC > most) most = a->next->speedX - a->next->speedC;
	}
	printf("the longest change %lld, ", most);
	check("through a snapshot", same);
	compDestroy(a);
	compDestroy(b);
}

// The changes by port 253B, each on the first T-state of what comes next: an instruction,
// an INT of the CTC's, or a DMA that has asked for the bus; and a DMA's own writes there.
// Totals of the emulator's own, compared as speed_contended()'s
static void speed_beside(Computer* comp) {
	enum {INTS = 1, IM2 = 2, DMA = 4, OWN = 8};
	static const struct {const char* name; int has;} row[] = {
		{"IM 1", INTS}, {"IM 2", INTS | IM2}, {"a burst DMA", DMA}, {"a DMA's own", DMA | OWN}, {"a DMA's own, IM 1", DMA | OWN | INTS}
	};
	static const unsigned char handler[] = {0x34, 0xfb, 0xed, 0x4d};	// INC (HL), EI, RETI
	static const unsigned char dma[] = {0x83, 0xc3, 0x7d, 0, 0x90, 0, 4, 0x54, 2, 0x50, 0x22, 5, 0xcd, 0, 0xb0, 0xa2, 0xcf, 0x87};
	static const unsigned char own[] = {0x83, 0xc3, 0x7d, 0, 0x90, 0, 4, 0x54, 2, 0x68, 0x22, 5, 0xcd, 0x3b, 0x25, 0xa2, 0xcf, 0x87};
	static const unsigned char dmaStart[] = {0x21, 0x00, 0x03, 0x01, 0x6b, sizeof(dma), 0xed, 0xb3};
	// CTC 0: INT every 37 * 16 clocks
	static const unsigned char ctc[] = {0x01, 0x3b, 0x18, 0x3e, 0x87, 0xed, 0x79, 0x3e, 0x25, 0xed, 0x79};
	static const unsigned char sel[] = {0x01, 0x3b, 0x24, 0x3e, 7, 0xed, 0x79, 0x04, 0x21, 0x00, 0xa0};
	static unsigned char c[0x1800];
	for (unsigned k = 0; k < sizeof(row) / sizeof(row[0]); k++) {
		int has = row[k].has;
		int n = 0;
		memset(c, 0, sizeof(c));
		put(comp, 0x38, handler, sizeof(handler));
		put(comp, 0x300, (has & OWN) ? own : dma, sizeof(dma));
		for (int i = 0; i < 256; i++) *cell(comp, 0xa100 + i) = (i & 1) ? 0 : 0x38;
		for (int i = 0; i < 0x400; i++) *cell(comp, 0x9000 + i) = (has & OWN) ? (i ^ (i >> 2) ^ (i >> 5)) & 3 : 0;
		*cell(comp, 0xa000) = 0;
		nextreg(comp, 7, 0);
		nextreg(comp, 0xc0, (has & IM2) ? 1 : 0);
		nextreg(comp, 0xc4, 0);
		nextreg(comp, 0xc5, (has & INTS) ? 1 : 0);
		comp->cpu->regI = 0xa1;
		if (has & INTS) {
			memcpy(c + n, ctc, sizeof(ctc));
			n += sizeof(ctc);
		}
		if (has & DMA) {
			memcpy(c + n, dmaStart, sizeof(dmaStart));
			n += sizeof(dmaStart);
		}
		memcpy(c + n, sel, sizeof(sel));
		n += sizeof(sel);
		c[n++] = 0xed;			// IM 1 or 2: the controller goes by the instruction
		c[n++] = (has & IM2) ? 0x5e : 0x56;
		c[n++] = (has & INTS) ? 0xfb : 0;
		for (int i = 0; i < 16 * 24; i++) {
			int from = i & 3, to = (i >> 2) & 3, ph = i >> 4;
			if (from == to) continue;
			n += ((has & OWN) ? 4 : speed_out(c + n, from)) + (ph * 5 + to) % 7;
			n += ((has & OWN) ? 4 : speed_out(c + n, to)) + (ph + from) % 5;
		}
		c[n++] = 0xf3;
		put(comp, 0x8100, c, n + 1);
		long long t = run_to(comp, 0x8100, 0x8100 + n);
		printf("%s: %lld, %d\n", row[k].name, t, (has & INTS) ? *cell(comp, 0xa000) : comp->next->dma.counter);
	}
}

static int speed(void) {
	for (int ks3 = 0; ks3 < 2; ks3++) {
		printf("== speed change %s\n", ks3 ? "ks3" : "next");
		Computer* comp = machine(ks3);
		speed_pairs(comp, ks3);
		speed_contended(comp);
		compDestroy(comp);
		comp = machine(ks3);
		speed_beside(comp);
		compDestroy(comp);
		speed_carry(ks3);
	}
	return failures ? 1 : 0;
}

// == config mode, buttons, temperature ==

// LD A,(HL) or LD (HL),A at 8000
static int cpu_at(Computer* comp, int adr, int wr, int v) {
	*cell(comp, 0x8000) = wr ? 0x77 : 0x7e;
	comp->cpu->regPC = 0x8000;
	comp->cpu->regHL = adr;
	comp->cpu->regA = v;
	compExec(comp);
	return comp->cpu->regA;
}

// Pages 0A, 0B and 0E are BRAM to the cpu; config mode's bank is the SRAM behind them. 0F has no BRAM
static void config_pages(Computer* comp) {
	static const int pages[] = {0x0a, 0x0b, 0x0e, 0x0f};
	static const unsigned char dma[] = {0xc3, 0x7d, 0x00, 0x91, 4, 0, 0x14, 0x10, 0xad, 0x40, 0x21, 0xcf, 0x87};
	static const unsigned char out[] = {0x21, 0x00, 0x90, 0x01, 0x6b, sizeof(dma), 0xed, 0xb3};
	next_mmu_set(comp, 0, 0xff);
	next_mmu_set(comp, 1, 0xff);
	nextreg(comp, 3, 7);
	for (int i = 0; i < 4; i++) {
		int pg = pages[i];
		int bram = (pg != 0x0f);
		int adr = ((pg & 1) << 13) | 0x123;
		nextreg(comp, 4, 0x10 + (pg >> 1));
		next_mmu_set(comp, 3, pg);
		cpu_at(comp, 0x6123, 1, 0x11);
		cpu_at(comp, adr, 1, 0xa5);
		int ok = (cpu_at(comp, 0x6123, 0, 0) == (bram ? 0x11 : 0xa5)) && (cpu_at(comp, adr, 0, 0) == 0xa5);
		ok = ok && (next_l2ram(comp, pg, 0x123) == 0xa5) && (comp_peek(comp, adr, MEM_VIEW_READ, NULL) == 0xa5);
		cpu_at(comp, 0x6123, 1, 0x22);
		ok = ok && (cpu_at(comp, adr, 0, 0) == (bram ? 0xa5 : 0x22));
		printf("page %02X, ", pg);
		check(bram ? "the SRAM behind the BRAM" : "one memory", ok);
	}
	// the DMA through the same window: 4 bytes to 2140, page 0B
	nextreg(comp, 4, 0x15);
	next_mmu_set(comp, 3, 0x0b);
	for (int i = 0; i < 4; i++) cpu_at(comp, 0x6140 + i, 1, 0x33);
	put(comp, 0x9000, dma, sizeof(dma));
	for (int i = 0; i < 4; i++) *cell(comp, 0x9100 + i) = 0x40 + i;
	put(comp, 0x8100, out, sizeof(out));
	run_to(comp, 0x8100, 0x8108);
	*cell(comp, 0x8108) = 0;
	compExec(comp);
	int ok = 1;
	for (int i = 0; i < 4; i++)
		ok = ok && (next_l2ram(comp, 0x0b, 0x140 + i) == 0x40 + i) && (cpu_at(comp, 0x6140 + i, 0, 0) == 0x33);
	check("the DMA's writes", ok);
}

static void key(Computer* comp, int code, int down) {
	keyEntry ent;
	memset(&ent, 0, sizeof(ent));
	ent.atCode = code;
	if (down) comp->hw->keyp(comp, &ent);
	else comp->hw->keyr(comp, &ent);
	printf(" %d", next_nr_peek(comp, 0x10) & 3);
}

static void frames(Computer* comp, int n) {
	static const unsigned char jr[] = {0x18, 0xfe};		// JR on itself
	put(comp, 0x8000, jr, 2);
	comp->cpu->regPC = 0x8000;
	long long end = comp->tickTotal + (long long)n * comp_frame_ticks(comp);
	while (comp->tickTotal < end) compExec(comp);
}

static int nmi_down(Computer* comp) {
	return next_nr_peek(comp, 0x10) & 1;
}

static int same_sums(Computer* a, Computer* b) {
	npMach m;
	memset(&m, 0, sizeof(m));
	return np_checksum(a, &m) == np_checksum(b, &m);
}

// b out of a's snapshot and hold, as a netplay guest takes the host's STATE
static int state_to(Computer* a, Computer* b) {
	npMach m;
	memset(&m, 0, sizeof(m));
	npRec r = {NULL, 0, 0};
	szxBuf s;
	npr_hold(&r, a, &m);
	int ok = (szx_build(a, &s) == ERR_OK) && (loadSZX_buf(b, s.data, s.len) == ERR_OK)
		&& np_hold_read(b, &m, r.data, r.len);
	free(s.data);
	free(r.data);
	return ok;
}

// snapshots and netplay's STATE over the NMI button and over config mode
static void loads(int ks3) {
	Computer* a = machine(ks3);
	Computer* b = machine(ks3);
	szxBuf s;
	frames(a, 5);
	int ok = (szx_build(a, &s) == ERR_OK);
	frames(a, 100);
	comp_irq(IRQ_NMI, a);
	comp_irq(IRQ_NMI_UP, a);
	ok = ok && nmi_down(a) && (loadSZX_buf(a, s.data, s.len) == ERR_OK);
	frames(a, 5);
	check("a click on NMI, then an older snapshot: the button is up", ok && !nmi_down(a));
	free(s.data);

	frames(b, 100);
	comp_irq(IRQ_NMI, b);
	comp_irq(IRQ_NMI_UP, b);
	ok = state_to(a, b);
	check("a guest's click, then the host's STATE: up on both", ok && !nmi_down(a) && !nmi_down(b) && same_sums(a, b));
	comp_irq(IRQ_NMI, a);
	frames(a, 10);
	ok = state_to(a, b);
	check("the host's button held in the STATE: down on both", ok && nmi_down(a) && nmi_down(b) && same_sums(a, b));
	comp_irq(IRQ_NMI_UP, a);
	comp_irq(IRQ_NMI_UP, b);
	frames(a, 10);
	frames(b, 10);
	check("...and let go on both", !nmi_down(a) && !nmi_down(b) && same_sums(a, b));
	comp_irq(IRQ_NMI, a);
	comp_power_on(a);		// the key still held
	compReset(a, RES_DEFAULT);
	a->flgBOOT = 0;
	ok = state_to(a, b);
	check("held over a power-on: up on both", ok && !nmi_down(a) && !nmi_down(b));

	// a 48K's file of another program's: its creator block is not ours
	compDestroy(b);
	b = machine(ks3);
	Computer* z = compCreate();
	compSetHardware(z, "ZX48");
	compSetBaseFrq(z, 3.5);
	compReset(z, RES_DEFAULT);
	z->cpu->regPC = 0x8000;
	ok = (szx_build(z, &s) == ERR_OK);
	for (size_t i = 8; ok && (i + 8 <= s.len); i += 8 + *(unsigned*)(s.data + i + 4)) {
		if (!memcmp(s.data + i, "CRTR", 4)) memcpy(s.data + i, "XXXX", 4);
	}
	nextreg(b, 3, 7);
	ok = ok && b->next->configMode && (loadSZX_buf(b, s.data, s.len) == ERR_OK);
	check("a foreign snapshot over config mode stays", ok && !b->flgBOOT && !b->next->configMode && (b->cpu->regPC == 0x8000));
	free(s.data);
	compDestroy(z);
	compDestroy(a);
	compDestroy(b);
}

static int config(void) {
	for (int ks3 = 0; ks3 < 2; ks3++) {
		printf("== config mode, buttons %s\n", ks3 ? "ks3" : "next");
		Computer* comp = machine(ks3);
		config_pages(comp);
		printf("NR 10 b1:0, F9 down, F10 down, F9 up, F10 up:");
		key(comp, 0x01, 1);
		key(comp, 0x09, 1);
		key(comp, 0x01, 0);
		key(comp, 0x09, 0);
		// a click in the window: down and up at once, held for a few frames
		comp_irq(IRQ_NMI, comp);
		comp_irq(IRQ_NMI_UP, comp);
		printf("; a click on NMI: %d", next_nr_peek(comp, 0x10) & 3);
		frames(comp, 5);
		printf(" %d\n", next_nr_peek(comp, 0x10) & 3);
		nextreg(comp, 6, 0xb8);
		comp_irq(IRQ_NMI, comp);
		int ok = !(comp->cpu->intrq & Z80_NMI);
		comp_irq(IRQ_NMI_UP, comp);
		nextreg(comp, 3, 3);
		comp_irq(IRQ_NMI, comp);
		check("an NMI, but not in config mode", ok && (comp->cpu->intrq & Z80_NMI));
		comp->cpu->intrq &= ~Z80_NMI;
		printf("the temperature, its minimum and maximum:");
		static const int reg[] = {0x00, 0x24, 0x20};
		for (int i = 0; i < 3; i++) {
			nextreg(comp, 0xf8, reg[i]);
			printf(" %02X%02X", next_nr_peek(comp, 0xfa), next_nr_peek(comp, 0xf9));
		}
		printf("\n");
		// the soft reset key does nothing in config mode, the Reset button loads the firmware
		nextreg(comp, 3, 7);
		comp->cpu->regPC = 0x8000;
		nx_board_key(comp, 3);
		check("F4 in config mode, nothing", comp->next->configMode && (comp->cpu->regPC == 0x8000));
		compReset(comp, RES_DEFAULT);
		check("Reset in config mode, a hard one", !comp->next->configMode && comp->flgBOOT);
		comp->flgBOOT = 0;
		compReset(comp, RES_DEFAULT);
		check("Reset out of it, a soft one", !comp->flgBOOT);
		compDestroy(comp);
		loads(ks3);
	}
	return failures ? 1 : 0;
}

int ks3_check(const char* what) {
	if (!strcmp(what, "config")) return config();
	if (!strcmp(what, "speed")) return speed();
	if (!strcmp(what, "clocks")) return clocks();
	if (!strcmp(what, "board")) return board();
	return kit(what);
}
