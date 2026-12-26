// The Next KS3 (issue 5, core 3.03.03) beside the Next (issue 2, core 3.02.03):
//	--ks3 ddmakit.bin	what ddmakit measures on each: its screen, and a sum of its raw data
//	--ks3 clocks		the clocks of every opcode at 28 MHz with NR 07 b2 clear, and which of
//				them b2 shortens
//	--ks3 board		the board's registers and memory, snapshots, a DMA job through one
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
	while (cpu->regPC != 0x9001 && (cpu->regPC > 0x9001) && (cpu->regPC < 0x9001 + n)) compExec(comp);
	return (int)(comp->tickTotal - t);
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
				// HALT, the prefixes, and what writes to a port or a register
				int skip = ((k != 1) && (k != 4) && (op == 0x76)) || (((k == 0) || (k == 3)) && ((op == 0xcb) || (op == 0xdd)
					|| (op == 0xed) || (op == 0xfd) || (op == 0xd3))) || ((k == 2) && ((op == 0x91) || (op == 0x92)));
				if (skip) {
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

static const char* sum(Computer* comp, int from, int len) {
	static char buf[4][12];
	static int k;
	unsigned h = 2166136261u;
	for (int i = 0; i < len; i++) h = (h ^ comp->mem->ramData[from + i]) * 16777619u;
	char* p = buf[k++ & 3];
	snprintf(p, 12, "%08X", h);
	return p;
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
	const char* whole = sum(a, 0x31ff00, 0x5000);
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
	szxBuf z;
	int ok = !szx_build(a, &z) && !z.fail && (loadSZX_buf(b, z.data, z.len) == ERR_OK) && b->next->ks3;
	free(z.data);
	for (int i = 0; ok && (i < 20000); i++) compExec(b);
	check("the rest after a snapshot", ok && !strcmp(whole, sum(b, 0x31ff00, 0x5000)));
	// NR 07 b2 comes back with the CPU's flags, on this board alone
	nextreg(a, 7, 7);
	ok = !szx_build(a, &z) && !z.fail && (loadSZX_buf(b, z.data, z.len) == ERR_OK) && a->cpu->flgFAST && b->cpu->flgFAST;
	free(z.data);
	ok = ok && !szx_build(old, &z) && !z.fail && (loadSZX_buf(old, z.data, z.len) == ERR_OK) && !old->cpu->flgFAST;
	free(z.data);
	check("the faster Z80 after a snapshot", ok);
	// an SPI transfer of a time to come, in a damaged file: the CPU would wait for it
	a->next->spiT = 1LL << 40;
	ok = !szx_build(a, &z) && !z.fail && (loadSZX_buf(b, z.data, z.len) == ERR_OK) && (b->next->spiT == -1);
	free(z.data);
	check("a damaged file's SPI time", ok);
	// a file knows its board
	check("hw ids", (hw_snap_id(b->hw) != hw_snap_id(old->hw)) && (findHardwareSnap(hw_snap_id(b->hw)) == b->hw)
		&& (findHardwareSnap(hw_snap_id(old->hw)) == old->hw));
	compDestroy(a);
	compDestroy(b);
	compDestroy(old);
	return failures ? 1 : 0;
}

int ks3_check(const char* what) {
	if (!strcmp(what, "clocks")) return clocks();
	if (!strcmp(what, "board")) return board();
	return kit(what);
}
