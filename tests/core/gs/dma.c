// The NeoGS's ZX-DMA against its FPGA sources (dma_zx.v, dma_sequencer.v, zxbus.v): what
// a Z80 program of the host reads and writes in #0000-#3FFF, on a Pentagon with the card.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "npinput.h"
#include "filetypes/filetypes.h"
#include "filetypes/szx.h"
#include "cpu/Z80/z80.h"

int gsiord(int, void*);
void gsiowr(int, int, void*);

static int failures;

static void check(const char* name, int ok) {
	printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

#define ORG	0x8000

// compExec, comp_exec_quiet, comp_run_quiet, compExec with a mix at every step
enum {BY_STEP, BY_QUIET, BY_RUN, BY_MIX, BY_ALL};

static Computer* machine(double mhz) {
	Computer* comp = compCreate();
	if (!compSetHardware(comp, "Pentagon")) {
		fprintf(stderr, "no Pentagon core\n");
		exit(1);
	}
	vLayout lay = {{448, 320}, {72, 64}, {64, 16}, {256, 192}, {0, 0}, 64};
	comp_set_layout(comp, &lay);
	bytesPerLine = comp->vid->full.x * 8;
	memSetSize(comp->mem, MEM_128K, MEM_64K);
	for (int i = 0; i < MEM_64K; i++) comp->mem->romData[i] = 0xe5;		// not what the card holds
	compSetBaseFrq(comp, mhz);
	comp->gs->enable = 1;
	comp->gs->reset = 1;
	gs_set_model(comp->gs, GS_NEOGS);
	compReset(comp, RES_48);
	comp->cpu->flgIFF1 = comp->cpu->flgIFF2 = 0;
	return comp;
}

static unsigned char cell(int adr) {
	return (unsigned char)(adr ^ (adr >> 8) ^ (adr >> 16) ^ 0x5a);
}

// the card in its RAM, halted; a pattern past the first 64K
static void card_ram(Computer* comp) {
	GSound* gs = comp->gs;
	for (int i = 0x10000; i < NGS_RAM_SIZE; i++) gs->mem->ramData[i] = cell(i);
	gsiowr(0x0f, NGS_NOROM | 0x30, gs);
	gs->mem->ramData[0] = 0xf3;		// DI: HALT
	gs->mem->ramData[1] = 0x76;
	gs->cpu->regPC = 0;
	gs_loop_forget(gs);
}

static void dma_adr(GSound* gs, int adr) {
	gsiowr(0x1c, (adr >> 16) & 0xff, gs);
	gsiowr(0x1d, (adr >> 8) & 0xff, gs);
	gsiowr(0x1e, adr & 0xff, gs);
}

static int dma_adr_back(GSound* gs) {
	return (gsiord(0x1c, gs) << 16) | (gsiord(0x1d, gs) << 8) | gsiord(0x1e, gs);
}

// on at adr, the host having read the card's state since
static void dma_on(Computer* comp, int adr) {
	int v;
	gsiowr(0x1b, GS_DMA_ZX, comp->gs);
	dma_adr(comp->gs, adr);
	gsiowr(0x1f, 0x80, comp->gs);
	gsRead(comp->gs, 0xbb, &v);
}

static void put(Computer* comp, int adr, const unsigned char* code, int len) {
	for (int i = 0; i < len; i++) memWr(comp->mem, adr + i, code[i]);
}

static int get(Computer* comp, int adr) {
	return memRd(comp->mem, adr) & 0xff;
}

// code at #8000, up to its HALT; the T it took
static int run(Computer* comp, int how, const unsigned char* code, int len) {
	long long was = comp->tickTotal;
	int ns;
	put(comp, ORG, code, len);
	comp->cpu->regPC = ORG;
	comp->cpu->flgHALT = 0;
	for (int i = 0; !comp->cpu->flgHALT && (i < 2000000); i++) {
		if ((how == BY_STEP) || (how == BY_MIX)) compExec(comp);
		else if ((how == BY_QUIET) || !comp_run_quiet(comp, &ns, NULL, 0)) comp_exec_quiet(comp);
		if (how == BY_MIX) gsFlushMix(comp->gs);
	}
	return (int)(comp->tickTotal - was);
}
#define RUN(comp, how, ...) run(comp, how, (const unsigned char[]){__VA_ARGS__}, sizeof((const unsigned char[]){__VA_ARGS__}))

// The card holds IORQGE on its ports (zxbus.v): #E6B3 is not the Pentagon 1024's #EFF7 too
static void ports_held(void) {
	printf("== neogs-iorqge\n");
	Computer* comp = machine(3.5);
	if (!compSetHardware(comp, "Pentagon1024SL")) {
		check("the Pentagon 1024 core", 0);
		return;
	}
	comp->hw->out(comp, 0xeff7, 0);
	comp->hw->out(comp, 0xe6b3, 0xe6);
	check("a byte to #B3: the card's alone", (comp->gs->pb3_zx == 0xe6) && (comp->pEFF7 == 0));
	comp->gs->enable = 0;
	comp->hw->out(comp, 0xe6b3, 0xe6);
	check("no card: the board's #EFF7 sees it", comp->pEFF7 == 0xe6);
	compDestroy(comp);
}

static void ports(void) {
	printf("== dma-ports\n");
	Computer* comp = machine(3.5);
	GSound* gs = comp->gs;
	check("reset: no module, its registers #FF", (gsiord(0x1b, gs) == 0) && (gsiord(0x1c, gs) == 0xff) && (gsiord(0x1f, gs) == 0xff));
	gsiowr(0x1f, 0x80, gs);
	check("no module: nothing turns on", !gs->dmaOn);
	gsiowr(0x1b, 0xf9, gs);
	check("DMA_MOD has 3 bits", gsiord(0x1b, gs) == 1);
	dma_adr(gs, 0xffaa55);
	check("the address has 22 bits", dma_adr_back(gs) == 0x3faa55);
	gsiowr(0x1f, 0xff, gs);
	check("DMA_CST: bit 7 alone", gsiord(0x1f, gs) == 0x80);
	gsiowr(0x1b, 2, gs);
	dma_adr(gs, 0);
	gsiowr(0x1f, 0, gs);
	check("the SD's module: the ZX's keeps on, its address too", gs->dmaOn && (gs->dmaAdr == 0x3faa55));
	gsWrite(gs, 0x33, 0x80);
	check("the card's reset: off, no module, the address kept", !gs->dmaOn && !gs->dmaMod && (gs->dmaAdr == 0x3faa55));
	compDestroy(comp);
}

static void bytes(void) {
	printf("== dma-bytes\n");
	Computer* comp = machine(3.5);
	GSound* gs = comp->gs;
	card_ram(comp);
	put(comp, 0x9000, (const unsigned char[4]){0}, 4);
	dma_on(comp, 0x012345);
	// LD A,(0): LD (#9000),A: LD A,(#3FFF): LD (#9001),A: LD HL,(#1234): LD (#9002),HL: HALT
	RUN(comp, BY_STEP, 0x3a, 0, 0, 0x32, 0, 0x90, 0x3a, 0xff, 0x3f, 0x32, 1, 0x90, 0x2a, 0x34, 0x12, 0x22, 2, 0x90, 0x76);
	check("the first read is the latch as it was", get(comp, 0x9000) == 0xff);
	check("then the bytes in turn, whatever the address", (get(comp, 0x9001) == cell(0x12345))
		&& (get(comp, 0x9002) == cell(0x12346)) && (get(comp, 0x9003) == cell(0x12347)));
	check("the address reads as it counts", dma_adr_back(gs) == 0x012349);
	dma_adr(gs, 0x20000);
	// LD A,(0): LD (#9000),A: LD A,(0): LD (#9001),A: HALT
	RUN(comp, BY_STEP, 0x3a, 0, 0, 0x32, 0, 0x90, 0x3a, 0, 0, 0x32, 1, 0x90, 0x76);
	check("a new address: one byte of the old block first", (get(comp, 0x9000) == cell(0x12348)) && (get(comp, 0x9001) == cell(0x20000)));
	dma_adr(gs, 0x030000);
	// LD HL,#55AA: LD (#0100),HL: LD A,#C3: LD (0),A: HALT
	RUN(comp, BY_STEP, 0x21, 0xaa, 0x55, 0x22, 0, 1, 0x3e, 0xc3, 0x32, 0, 0, 0x76);
	check("writes go to the card in turn", (gs->mem->ramData[0x30000] == 0xaa) && (gs->mem->ramData[0x30001] == 0x55)
		&& (gs->mem->ramData[0x30002] == 0xc3) && (dma_adr_back(gs) == 0x030003));
	check("the ROM is as it was", (get(comp, 0) == 0xe5) && (get(comp, 0x100) == 0xe5));
	dma_adr(gs, 0x1fffff);
	// LD A,(0): LD A,(0): LD (#9000),A: LD A,(0): LD (#9001),A: HALT
	RUN(comp, BY_STEP, 0x3a, 0, 0, 0x3a, 0, 0, 0x32, 0, 0x90, 0x3a, 0, 0, 0x32, 1, 0x90, 0x76);
	check("past 2M the RAM is the lower 2M again, the register counts on", (get(comp, 0x9000) == cell(0x1fffff))
		&& (get(comp, 0x9001) == gs->mem->ramData[0]) && (dma_adr_back(gs) == 0x200002));
	dma_adr(gs, 0x3fffff);
	RUN(comp, BY_STEP, 0x3a, 0, 0, 0x3a, 0, 0, 0x32, 0, 0x90, 0x76);
	check("the address wraps at 22 bits", dma_adr_back(gs) == 1);
	// LD A,(#4000): LD A,(#8000): LD (#4000),A: HALT
	RUN(comp, BY_STEP, 0x3a, 0, 0x40, 0x3a, 0, 0x80, 0x32, 0, 0x40, 0x76);
	check("#4000 and up are the machine's", dma_adr_back(gs) == 1);
	gsiowr(0x1f, 0, gs);
	RUN(comp, BY_STEP, 0x3a, 0, 0, 0x32, 0, 0x90, 0x76);
	check("off: the ROM again, the address stands", (get(comp, 0x9000) == 0xe5) && (dma_adr_back(gs) == 1));
	dma_on(comp, 0x40000);
	compReset(comp, RES_48);
	comp->cpu->flgIFF1 = comp->cpu->flgIFF2 = 0;
	RUN(comp, BY_STEP, 0x3a, 0, 0, 0x32, 0, 0x90, 0x76);
	check("the machine's reset: off", get(comp, 0x9000) == 0xe5);
	compDestroy(comp);
}

// an opcode fetch takes a byte as well: CALL 0 runs what the card gives
static void fetch(void) {
	printf("== dma-fetch\n");
	Computer* comp = machine(3.5);
	GSound* gs = comp->gs;
	card_ram(comp);
	gs->mem->ramData[0x50000] = 0x3e;		// LD A,#77: RET
	gs->mem->ramData[0x50001] = 0x77;
	gs->mem->ramData[0x50002] = 0xc9;
	dma_on(comp, 0x50000);
	// LD SP,#A000: LD A,(0): CALL 0: LD (#9000),A: HALT
	RUN(comp, BY_STEP, 0x31, 0, 0xa0, 0x3a, 0, 0, 0xcd, 0, 0, 0x32, 0, 0x90, 0x76);
	check("CALL 0 runs the card's bytes", (get(comp, 0x9000) == 0x77) && (dma_adr_back(gs) == 0x50004));
	compDestroy(comp);
}

// RAM paged at #0000: the ROM's select is not there, so a read is the machine's
static void ram_there(void) {
	printf("== dma-ram\n");
	Computer* comp = machine(3.5);
	GSound* gs = comp->gs;
	card_ram(comp);
	memSetBank(comp->mem, 0x00, MEM_RAM, 4, MEM_16K, NULL, NULL, NULL);
	comp->mem->ramData[4 << 14] = 0x42;
	dma_on(comp, 0x60000);
	RUN(comp, BY_STEP, 0x3a, 0, 0, 0x32, 0, 0x90, 0x76);
	check("a read is the RAM's, nothing taken", (get(comp, 0x9000) == 0x42) && (dma_adr_back(gs) == 0x60000));
	// LD A,#99: LD (1),A: HALT
	RUN(comp, BY_STEP, 0x3e, 0x99, 0x32, 1, 0, 0x76);
	check("a write goes to both", (comp->mem->ramData[(4 << 14) + 1] == 0x99) && (gs->mem->ramData[0x60000] == 0x99)
		&& (dma_adr_back(gs) == 0x60001));
	compDestroy(comp);
}

static int sums_alike(Computer* a, Computer* b) {
	npMach m;
	memset(&m, 0, sizeof(m));
	return np_checksum(a, &m) == np_checksum(b, &m);
}

// The card's own program: it waits for a command by the host, turns the DMA on, answers
// through the state's command bit; the host waits by the port, or by the clock alone.
// Stepped each way, and with the card flushed for the mix after every step or not.
static void both(double mhz, int clock) {
	static const unsigned char prog[] = {
		0xf3, 0xdb, 0x04, 0x1f, 0x30, 0xfb,		// DI; wait: IN A,(4): RRA: JR NC,wait
		0x3e, 0x01, 0xd3, 0x1b, 0x3e, 0x07, 0xd3, 0x1c,	// module 1, address #071234
		0x3e, 0x12, 0xd3, 0x1d, 0x3e, 0x34, 0xd3, 0x1e,
		0x3e, 0x80, 0xd3, 0x1f, 0xd3, 0x05, 0x18, 0xfe	// on, the command taken, JR $
	};
	static const unsigned char byPort[] = {
		0x3e, 0x40, 0xd3, 0xbb, 0xdb, 0xbb, 0x1f, 0x38, 0xfb,	// LD A,#40: OUT (#BB),A; wait
		0x3a, 0, 0, 0x21, 0, 0, 0x11, 0, 0x90, 0x01, 0, 2, 0xed, 0xb0,	// LD A,(0): LDIR 512
		0x31, 0, 0, 0xe1, 0xd1, 0x22, 0, 0x92, 0xed, 0x53, 2, 0x92, 0x76	// SP=0: POP HL: POP DE
	};
	static const unsigned char byClock[] = {
		0x3e, 0x40, 0xd3, 0xbb, 0x06, 0, 0x10, 0xfe, 0x00, 0x00, 0x00,	// ...B=0: DJNZ $: NOPs
		0x3a, 0, 0, 0x21, 0, 0, 0x11, 0, 0x90, 0x01, 0, 2, 0xed, 0xb0,
		0x31, 0, 0, 0xe1, 0xd1, 0x22, 0, 0x92, 0xed, 0x53, 2, 0x92, 0x76
	};
	Computer* c[BY_ALL];
	int t[BY_ALL], right = 1, alike = 1;
	for (int k = 0; k < BY_ALL; k++) {
		c[k] = machine(mhz);
		GSound* gs = c[k]->gs;
		card_ram(c[k]);
		memcpy(gs->mem->ramData, prog, sizeof(prog));
		t[k] = clock ? run(c[k], k, byClock, sizeof(byClock)) : run(c[k], k, byPort, sizeof(byPort));
		for (int i = 0; i < 512 + 4; i++)
			if (get(c[k], 0x9000 + i) != cell(0x71234 + i)) right = 0;
		gsFlush(gs);
		if ((t[k] != t[0]) || !sums_alike(c[k], c[0])) alike = 0;
	}
	printf("%g MHz, by the %s: %d T\n", mhz, clock ? "clock" : "port", t[0]);
	check("LDIR and POP read the card's block", right);
	check("the same by step, in a quiet run and under the mix", alike);
	for (int k = 0; k < BY_ALL; k++) compDestroy(c[k]);
}

// POP reads 3 T apart: at 3.5 MHz the byte is there, faster the card holds /WAIT
static long long popsBase = 0;	// the machine's clock at the start, ns
static long long popsReady = 0;	// a byte under way by it

static int pops(double mhz, int cfg, int on) {
	Computer* comp = machine(mhz);
	card_ram(comp);
	comp->nsBase += popsBase;
	gsiowr(0x0f, NGS_NOROM | cfg, comp->gs);
	if (on) dma_on(comp, 0x70000);
	comp->gs->dmaReady = comp->gs->dmaFree = popsReady;
	// LD SP,0: POP HL x 8: HALT
	int t = RUN(comp, BY_STEP, 0x31, 0, 0, 0xe1, 0xe1, 0xe1, 0xe1, 0xe1, 0xe1, 0xe1, 0xe1, 0x76);
	compDestroy(comp);
	return t;
}

static void waits(void) {
	printf("== dma-wait\n");
	check("3.5 MHz: none", (pops(3.5, 0x30, 1) == pops(3.5, 0x30, 0)) && (pops(3.5, 0x00, 1) == pops(3.5, 0x00, 0)));
	printf("8 POPs, T more: %d at 7 MHz, %d at 14 MHz\n", pops(7, 0x30, 1) - pops(7, 0x30, 0), pops(14, 0x30, 1) - pops(14, 0x30, 0));
	int t = pops(14, 0x30, 1);
	check("14 MHz: the card holds the Z80", t > pops(14, 0x30, 0));
	popsBase = 150000000000000LL;	// 41 hours
	check("the same after 41 hours", pops(14, 0x30, 1) == t);
	popsBase = 0;
	popsReady = 1LL << 40;		// the clock set back since
	check("no wait for a time far ahead", pops(14, 0x30, 1) == t);
	popsReady = 0;
}

// The card waits in a loop for a flag in its RAM, then counts: the flag the host writes is
// seen from its write on, not in the time the loop was owed
static void flag(void) {
	static const unsigned char code[] = {0xf3, 0x3a, 0, 1, 0xb7, 0x28, 0xfa, 0x23, 0x18, 0xfd};
	printf("== dma-flag\n");
	Computer* comp = machine(3.5);
	GSound* gs = comp->gs;
	card_ram(comp);
	memcpy(gs->mem->ramData, code, sizeof(code));
	gs->mem->ramData[0x100] = 0;
	gs->cpu->regHL = 0;
	dma_on(comp, 0x100);
	gs->dmaAdr = 0xff;
	// LD A,(0): LD B,0: DJNZ $: DJNZ $: LD A,1: LD (0),A: HALT, the read moving the address to the flag
	RUN(comp, BY_STEP, 0x3a, 0, 0, 0x06, 0, 0x10, 0xfe, 0x10, 0xfe, 0x3e, 1, 0x32, 0, 0, 0x76);
	gsFlush(gs);
	check("the flag is there", gs->mem->ramData[0x100] == 1);
	check("seen after its write", gs->cpu->regHL < 10);
	compDestroy(comp);
}

// the card's part of the sum and the host's CPU's: the ray of a machine just made is its own
static void card_part(void* user, const char* name, unsigned long long h) {
	unsigned long long* sum = (unsigned long long*)user;
	if (!strncmp(name, "GS", 2) || !strncmp(name, "CPU", 3)) *sum = (*sum ^ h) * 0x100000001b3ULL;
}

static int cards_alike(Computer* a, Computer* b) {
	npMach m;
	unsigned long long x = 0, y = 0;
	memset(&m, 0, sizeof(m));
	np_checksum_parts(a, &m, card_part, &x);
	np_checksum_parts(b, &m, card_part, &y);
	return x && (x == y);
}

// The card's CPU stands for the bytes no longer than they take, whatever the host's speed:
// 4K filled by PUSH, saved and loaded in the middle, goes on the same
static void fill(double mhz) {
	Computer* a = machine(mhz);
	Computer* b = machine(mhz);
	szxBuf file = {NULL, 0, 0, 0};
	card_ram(a);
	dma_on(a, 0x20000);
	// LD SP,#4000: LD HL,#1234: LD B,0; PUSH HL x 8: DJNZ: HALT
	static const unsigned char code[] = {0x31, 0, 0x40, 0x21, 0x34, 0x12, 0x06, 0,
		0xe5, 0xe5, 0xe5, 0xe5, 0xe5, 0xe5, 0xe5, 0xe5, 0x10, 0xf6, 0x76};
	put(a, ORG, code, sizeof(code));
	a->cpu->regPC = ORG;
	long long most = 0;
	int err = 0, n = 0;
	while (!a->cpu->flgHALT) {
		compExec(a);
		gsFlush(a->gs);
		if (-a->gs->due > most) most = -a->gs->due;
		if (++n == 1000) {
			err = (szx_build(a, &file) != ERR_OK) || file.fail || loadSZX_buf(b, file.data, file.len);
			err |= !cards_alike(a, b);
			b->cpu->flgHALT = 0;
		}
	}
	for (int i = 0; !err && !b->cpu->flgHALT && (i < 100000); i++) compExec(b);
	gsFlush(b->gs);
	printf("%g MHz: %s\n", mhz, (most < GS_INT_UNITS / 16) ? "no pile of time" : "TIME PILES UP");
	check("the RAM is filled", (a->gs->mem->ramData[0x20000] == 0x12) && (a->gs->mem->ramData[0x20fff] == 0x34));
	check("saved and loaded in the middle, the sums alike", !err && cards_alike(a, b));
	free(file.data);
	compDestroy(a);
	compDestroy(b);
}

// The machine's reset leaves the card as it is; a file's start does not leave it in place
// of the ROM. Another card has no DMA to look for. The card may be slow to turn it on
static void ends(void) {
	printf("== dma-ends\n");
	Computer* comp = machine(3.5);
	GSound* gs = comp->gs;
	card_ram(comp);
	gs->reset = 0;
	dma_on(comp, 0x81234);
	compUserReset(comp, RES_48);
	check("the user's reset leaves it on", gs_dma_on(gs));
	compReset(comp, RES_48);
	check("a loader's turns it off", !gs->dmaOn && !gs->dmaMod);
	dma_on(comp, 0x81234);
	gs->enable = 0;
	compReset(comp, RES_48);
	gs->enable = 1;
	check("so too with the card taken out", !gs->dmaOn && !gs->dmaMod);
	card_ram(comp);
	gsWrite(gs, 0xbb, 0);
	for (int i = 0; i < 40; i++) gs_dma_frame(gs);
	gsiowr(0x1b, GS_DMA_ZX, gs);
	dma_adr(gs, 0x81234);
	gsiowr(0x1f, 0x80, gs);
	RUN(comp, BY_QUIET, 0x3a, 0, 0, 0x3a, 0, 0, 0x32, 0, 0x90, 0x76);
	check("turned on 40 frames after the host's write", get(comp, 0x9000) == cell(0x81234));
	gs_set_model(gs, GS_ORIGINAL);
	check("the original card is not looked at", !gs_dma_look(gs));
	compDestroy(comp);
}

// a snapshot in the middle of a block, into a machine whose card did something else
static void snapshot(void) {
	printf("== dma-snapshot\n");
	Computer* a = machine(3.5);
	Computer* b = machine(3.5);
	szxBuf file = {NULL, 0, 0, 0};
	card_ram(a);
	RUN(a, BY_STEP, 0x76);
	RUN(b, BY_STEP, 0x76);
	dma_on(a, 0x81234);
	RUN(a, BY_STEP, 0x3a, 0, 0, 0x3a, 0, 0, 0x76);
	int err = (szx_build(a, &file) != ERR_OK) || file.fail || loadSZX_buf(b, file.data, file.len);
	check("taken and loaded", !err);
	check("the DMA as it was", b->gs->dmaOn && (b->gs->dmaMod == 1) && (b->gs->dmaAdr == 0x81236) && (b->gs->dmaLatch == cell(0x81235)));
	RUN(b, BY_STEP, 0x3a, 0, 0, 0x32, 0, 0x90, 0x3a, 0, 0, 0x32, 1, 0x90, 0x76);
	check("the block goes on", (get(b, 0x9000) == cell(0x81235)) && (get(b, 0x9001) == cell(0x81236)));
	// one from before the DMA was used, over a card with it on
	Computer* c = machine(3.5);
	file.len = 0;
	err = (szx_build(c, &file) != ERR_OK) || file.fail || loadSZX_buf(b, file.data, file.len);
	check("a snapshot without it turns it off", !err && !b->gs->dmaOn && !b->gs->dmaMod && !b->gs->dmaAdr && (b->gs->dmaLatch == 0xff));
	free(file.data);
	compDestroy(a);
	compDestroy(b);
	compDestroy(c);
}

int gs_dma_bench(void) {
	ports_held();
	ports();
	bytes();
	fetch();
	ram_there();
	printf("== dma-program\n");
	both(3.5, 0);
	both(3.5, 1);
	both(7, 0);
	both(14, 1);
	waits();
	flag();
	printf("== dma-fill\n");
	fill(3.5);
	fill(14);
	fill(28);
	fill(56);
	ends();
	snapshot();
	return failures;
}
