// Headless bench of fast disk access's ROM traps (disktrap.c): each ROM routine a trap
// cuts short runs twice from the same machine, fast disk access on both times - once as
// it is (dtrap_off), once trapped - and what it leaves must be the same: every register
// but R, the memory, the controller's registers and the disk. Only the time differs.
//
//	trdos	a Pentagon, TR-DOS 5.04T: the delays #3DFD and #3EA0, the first also with
//		interrupts on (TR-DOS's IM1 is EI/RET: fewer taken, the bytes under SP
//		aside all the same), a sector read through #3FD5, eight read by one
//		multi-sector command, a read through another port than #7F (its byte loop
//		left to the CPU), a sector written through #3FBA, a read with a port
//		breakpoint armed (no trap at all)
//	plus3	a +3, +3DOS ROM 2: the ms delay #201C, the motor's #2140, a Read Data's bytes
//		through #21C3
//	wait	the WD's byte budget under fast disk access: a Read Address and a Read Track
//		after half a second of the head loaded and idle, their first byte taken 100 ms
//		late - inside the revolution the CPU has, so no Lost Data
//
//	fdtrap-bench ROMDIR TMPDIR

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "cpu/Z80/z80.h"
#include "filetypes/filetypes.h"
#include "disktrap.h"

#define BACK	0x8000		// the routine's return: JR $ in RAM
#define BUF	0x9000

static int failures;
static const char* romdir;
static char trd[4096];

static void check(const char* name, int ok) {
	printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static int load_roms(Computer* comp, const char** names) {
	int n = 0;
	for (; *names; names++) {
		char path[4096];
		snprintf(path, sizeof(path), "%s/%s", romdir, *names);
		FILE* f = fopen(path, "rb");
		if (!f) {
			fprintf(stderr, "no rom '%s'\n", path);
			exit(1);
		}
		n += (int)fread(comp->mem->romData + n, 1, MEM_512K - n, f);
		fclose(f);
	}
	return n;
}

static const char* pen_roms[] = {"128p-0.rom", "128p-1.rom", "gluck.rom", "trdos.rom", NULL};
static const char* p3_roms[] = {"plus3-0.rom", "plus3-1.rom", "plus3-2.rom", "plus3-3.rom", NULL};

// the byte of track t, sector s (1..16), offset k
static unsigned char trd_byte(int t, int s, int k) {
	return (t * 29 + s * 13 + k * 7 + (k >> 5)) & 0xff;
}

static void make_trd(const char* path) {
	unsigned char* img = calloc(160, 0x1000);
	for (int t = 0; t < 160; t++)
		for (int s = 0; s < 16; s++)
			for (int k = 0; k < 256; k++)
				img[(t * 16 + s) * 256 + k] = trd_byte(t, s + 1, k);
	unsigned char* sys = img + 8 * 256;
	memset(sys, 0, 256);
	sys[0xe2] = 1;
	sys[0xe3] = 0x16;		// 80 DS
	sys[0xe5] = (2544) & 0xff;
	sys[0xe6] = 2544 >> 8;
	sys[0xe7] = 0x10;		// TR-DOS
	FILE* f = fopen(path, "wb");
	fwrite(img, 0x1000, 160, f);
	fclose(f);
	free(img);
}

static void run_frames(Computer* comp, int n) {
	int end = comp->vid->fcnt + n;
	while (comp->vid->fcnt < end)
		compExec(comp);
}

// A machine with fast disk access on, the disk in drive A, the door shut and the trap
// pages marked (a frame's end), the CPU in a JR $ at BACK with interrupts off
static Computer* machine(const char* hw, const char** roms, int dif) {
	Computer* comp = compCreate();
	if (!compSetHardware(comp, hw)) {
		fprintf(stderr, "no %s core\n", hw);
		exit(1);
	}
	memSetSize(comp->mem, MEM_128K, MEM_128K);
	int n = load_roms(comp, roms);
	memSetSize(comp->mem, MEM_128K, n);
	difSetHW(comp->dif, dif);
	compSetBaseFrq(comp, 3.5);
	xhost_time_fixed = 1759665600;
	comp_power_on(comp);
	compReset(comp, RES_128);
	comp_kbd_release(comp);
	fdcFlag |= FDC_FAST;
	if (trd_read(comp->dif->flp[0], trd) != ERR_OK) {
		fprintf(stderr, "can't read %s\n", trd);
		exit(1);
	}
	run_frames(comp, 100);
	CPU* cpu = comp->cpu;
	cpu->flgIFF1 = cpu->flgIFF2 = 0;
	memWr(comp->mem, BACK, 0x18);
	memWr(comp->mem, BACK + 1, 0xfe);
	cpu->regPC = BACK;
	cpu->regSP = 0xbf00;
	run_frames(comp, 2);
	return comp;
}

static void push(Computer* comp, int w) {
	CPU* cpu = comp->cpu;
	cpu->regSP -= 2;
	memWr(comp->mem, cpu->regSP, w & 0xff);
	memWr(comp->mem, cpu->regSP + 1, (w >> 8) & 0xff);
}

static void out(Computer* comp, int port, int val) {
	comp->cpu->iwr(port, val, comp->cpu->xptr);
}

// steps until PC is at stop, T counted
static long long run_to(Computer* comp, int stop) {
	long long t0 = comp->tickTotal;
	long long limit = t0 + 3500000LL * 30;
	do {
		compExec(comp);
	} while ((comp->cpu->regPC != stop) && (comp->tickTotal < limit));
	return (comp->cpu->regPC == stop) ? comp->tickTotal - t0 : -1;
}

// what a routine leaves: the registers but R, all of the RAM, the controller's own
typedef struct {
	CPU cpu;
	unsigned char* ram;
	int fdc[8];
	long long t;
	int ints;		// interrupts taken
} tEnd;

static void take(Computer* comp, tEnd* e, long long t) {
	e->cpu = *comp->cpu;
	e->ram = malloc(MEM_128K);
	memcpy(e->ram, comp->mem->ramData, MEM_128K);
	FDC* fdc = comp->dif->fdc;
	int k[8] = {fdc->trk, fdc->sec, fdc->data, fdc->state, fdc->idle, fdc->irq, fdc->drq, fdc->flp->trk};
	memcpy(e->fdc, k, sizeof(k));
	e->t = t;
	e->ints = comp->intTaken;
}

// A, F, BC DE HL and their pairs, IX IY SP PC WZ, AF', I, IM, IFF: all but R
static int same_regs(CPU* a, CPU* b) {
	for (int i = 1; i < 4; i++)
		if (a->regs[i].i != b->regs[i].i) return 0;
	for (int i = 4; i < 9; i++)
		if (a->regs[i].w != b->regs[i].w) return 0;
	return (z80_get_af(a) == z80_get_af(b)) && (a->regAFa == b->regAFa) && (a->regI == b->regI)
		&& (a->regIM == b->regIM) && (a->flgIFF1 == b->flgIFF1) && (a->flgIFF2 == b->flgIFF2);
}

// what the trapped run has to show against the run as it is
enum {
	SHORTER,	// less time, the same end
	INTS,		// less time, fewer interrupts, the same end but the bytes under SP they pushed
};

// The same routine set up by set(), run to stop with the trap off and on
static void compare(const char* name, Computer* (*set)(void), int stop, int mode) {
	tEnd e[2];
	for (int k = 0; k < 2; k++) {
		dtrap_off = 1;			// the machine up to the routine the same both times
		Computer* comp = set();
		comp->intTaken = 0;
		dtrap_off = !k;
		long long t = run_to(comp, stop);
		take(comp, &e[k], t);
		compDestroy(comp);
	}
	dtrap_off = 0;
	int regs = same_regs(&e[0].cpu, &e[1].cpu);
	int sp = e[0].cpu.regSP;
	int ram = 1;
	for (int i = 0; ram && (i < MEM_128K); i++)		// SP in #8000-#BFFF: bank 2, at its own offset
		ram = (e[0].ram[i] == e[1].ram[i]) || ((mode == INTS) && (i >= sp - 32) && (i < sp));
	int fdc = !memcmp(e[0].fdc, e[1].fdc, sizeof(e[0].fdc));
	printf("%s: as it is %lld T, trapped %lld T\n", name, e[0].t, e[1].t);
	check("  trapped shorter", (e[0].t > 0) && (e[1].t > 0) && (e[1].t < e[0].t));
	if (mode == INTS) {
		printf("  interrupts: as it is %d, trapped %d\n", e[0].ints, e[1].ints);
		check("  fewer interrupts", e[1].ints < e[0].ints);
	}
	check("  registers", regs);
	check(mode == INTS ? "  memory but under SP" : "  memory", ram);
	check("  controller", fdc);
	free(e[0].ram);
	free(e[1].ram);
}

// ---- TR-DOS

static Computer* pent(void) {
	Computer* comp = machine("Pentagon", pen_roms, DIF_BDI);
	out(comp, 0x7ffd, 0x10);		// 48 BASIC: #3Dxx pages TR-DOS in
	return comp;
}

// in TR-DOS through #3D2F (NOP, RET) to adr, and back to BACK
static void call_dos(Computer* comp, int adr) {
	push(comp, BACK);
	push(comp, adr);
	comp->cpu->regPC = 0x3d2f;
}

static Computer* tr_delay(void) {
	Computer* comp = pent();
	comp->cpu->regBC = 0x1234;
	comp->cpu->regAF = 0x5641;
	call_dos(comp, 0x3dfd);
	return comp;
}

static Computer* tr_delay_ei(void) {
	Computer* comp = tr_delay();
	comp->cpu->regIM = 1;
	comp->cpu->flgIFF1 = comp->cpu->flgIFF2 = 1;
	return comp;
}

static Computer* tr_ready(void) {
	Computer* comp = pent();
	comp->cpu->regAF = 0x00c3;
	call_dos(comp, 0x3ea0);
	return comp;
}

// the Beta's ports, DOS on
static void beta(Computer* comp, int port, int val) {
	difOut(comp->dif, port, val, 1);
}

static int beta_in(Computer* comp, int port) {
	int v = 0xff;
	difIn(comp->dif, port, &v, 1);
	return v;
}

// drive A, side 0, the head on track trk
static void beta_track(Computer* comp, int trk) {
	beta(comp, 0xff, 0x3c);
	beta(comp, 0x7f, trk);
	beta(comp, 0x1f, 0x18);		// seek, head loaded
	for (int i = 0; (i < 200) && !comp->dif->fdc->idle; i++) run_frames(comp, 1);
	beta_in(comp, 0x1f);
}

static Computer* tr_read(int com, int sec, int port) {
	Computer* comp = pent();
	beta_track(comp, 5);
	beta(comp, 0x5f, sec);
	beta(comp, 0x1f, com);
	CPU* cpu = comp->cpu;
	cpu->regHL = BUF;
	cpu->regC = port;
	cpu->regDE = 0;
	call_dos(comp, 0x3fd5);
	return comp;
}

static Computer* tr_read1(void) {
	return tr_read(0x80, 3, 0x7f);
}

static Computer* tr_read_5f(void) {
	return tr_read(0x80, 3, 0x5f);		// INI from the sector register: never the data
}

static Computer* tr_read8(void) {
	return tr_read(0x90, 9, 0x7f);		// m=1: 9 to 16, then RNF
}

static Computer* tr_write(void) {
	Computer* comp = pent();
	beta_track(comp, 7);
	for (int i = 0; i < 256; i++) memWr(comp->mem, BUF + i, (i * 3) ^ 0xa5);
	beta(comp, 0x5f, 4);
	beta(comp, 0x1f, 0xa0);
	CPU* cpu = comp->cpu;
	cpu->regHL = BUF;
	cpu->regC = 0x7f;
	cpu->regDE = 0;
	call_dos(comp, 0x3fba);
	return comp;
}

static void trdos(void) {
	printf("== trdos\n");
	compare("delay #3DFD", tr_delay, BACK, SHORTER);
	compare("delay #3DFD, interrupts on", tr_delay_ei, BACK, INTS);
	compare("ready #3EA0", tr_ready, BACK, SHORTER);
	compare("read a sector #3FD5", tr_read1, BACK, SHORTER);
	compare("read 9..16, one command", tr_read8, BACK, SHORTER);
	compare("read through #5F, not #7F (the retries' delays trapped)", tr_read_5f, BACK, SHORTER);
	compare("write a sector #3FBA", tr_write, BACK, SHORTER);
	// the Debugger watching (a port breakpoint may be set): no trap, the ROM's own time
	long long tw[2];
	for (int k = 0; k < 2; k++) {
		dtrap_off = 1;
		Computer* c = tr_read1();
		c->flgBRKIO = 1;
		dtrap_off = !k;
		tw[k] = run_to(c, BACK);
		compDestroy(c);
	}
	dtrap_off = 0;
	printf("read a sector, a port breakpoint armed: as it is %lld T, trapped %lld T\n", tw[0], tw[1]);
	check("  the ROM's own time", (tw[0] > 0) && (tw[1] == tw[0]));
	// what the write left on the disk, and the read got
	Computer* comp = tr_write();
	run_to(comp, BACK);
	unsigned char buf[256];
	int ok = diskGetSectorData(comp->dif->flp[0], 14, 4, buf, 256);
	for (int i = 0; ok && (i < 256); i++) ok = (buf[i] == (((i * 3) ^ 0xa5) & 0xff));
	check("  the sector on the disk", ok);
	compDestroy(comp);
	comp = tr_read8();
	run_to(comp, BACK);
	ok = 1;
	for (int i = 0; ok && (i < 8 * 256); i++)
		ok = (memRd(comp->mem, BUF + i) == trd_byte(10, 9 + (i >> 8), i & 0xff));
	check("  9..16 in memory", ok);
	compDestroy(comp);
}

// ---- the byte budget

// a command's first byte waits for the CPU for a revolution (fdc->hold); the time before
// the command - the head idle, the ID searched - is none of it
static void wd_late(const char* name, int com, int first) {
	Computer* comp = pent();
	beta_track(comp, 5);
	run_frames(comp, 25);			// half a second idle, the disk turning
	beta(comp, 0x1f, com);
	FDC* fdc = comp->dif->fdc;
	for (int i = 0; (i < 3500000) && !fdc->drq && !fdc->idle; i++) compExec(comp);
	long long t0 = comp->tickTotal;
	while (comp->tickTotal - t0 < 350000) compExec(comp);	// 100 ms, half a revolution
	int v = beta_in(comp, 0x7f);
	for (int n = 1; n < 6; n++) {		// the rest at once
		for (int i = 0; (i < 100000) && !fdc->drq && !fdc->idle; i++) compExec(comp);
		beta_in(comp, 0x7f);
	}
	int lost = fdc->state & 0x04;
	printf("%s: first byte #%02X, %s\n", name, v, lost ? "Lost Data" : "no Lost Data");
	check("  the first byte", v == first);
	check("  no Lost Data", !lost);
	compDestroy(comp);
}

static void wd_budget(void) {
	printf("== wait\n");
	wd_late("Read Address, the first byte 100 ms late", 0xc0, 5);	// the ID's track
	wd_late("Read Track, the first byte 100 ms late", 0xe0, 0x4e);	// the gap after the index
}

// ---- +3DOS

static Computer* p3(void) {
	Computer* comp = machine("Plus3", p3_roms, DIF_P3DOS);
	out(comp, 0x1ffd, 0x0c);		// ROM 2 (+3DOS), the motor on
	out(comp, 0x7ffd, 0x00);
	return comp;
}

static Computer* p3_msdelay(void) {
	Computer* comp = p3();
	comp->cpu->regAF = 0x1401;		// 20 ms
	comp->cpu->regHL = 0x7777;
	push(comp, BACK);
	comp->cpu->regPC = 0x201c;
	return comp;
}

static Computer* p3_spinup(void) {
	Computer* comp = p3();
	push(comp, BACK);
	push(comp, 0x1357);			// BC and AF of #212B
	push(comp, 0x2468);
	comp->cpu->regAF = 0x0681;		// 0.6 s
	comp->cpu->regPC = 0x2140;
	return comp;
}

// the uPD765's ports
static int u_msr(Computer* comp) {
	int v = 0xff;
	difIn(comp->dif, 0x2ffd, &v, 0);
	return v;
}

static void u_cmd(Computer* comp, const unsigned char* b, int n) {
	for (int i = 0; i < n; i++) {
		for (int w = 0; (w < 100000) && ((u_msr(comp) & 0xc0) != 0x80); w++) compExec(comp);
		difOut(comp->dif, 0x3ffd, b[i], 0);
	}
}

static void u_results(Computer* comp, int n) {
	for (int i = 0; i < n; i++) {
		for (int w = 0; (w < 100000) && ((u_msr(comp) & 0xc0) != 0xc0); w++) compExec(comp);
		int v = 0xff;
		difIn(comp->dif, 0x3ffd, &v, 0);
	}
}

static Computer* p3_rddata(void) {
	Computer* comp = p3();
	static const unsigned char seek[] = {0x0f, 0x00, 5};
	static const unsigned char sense[] = {0x08};
	u_cmd(comp, seek, 3);
	for (int i = 0; (i < 100) && (u_msr(comp) & 0x01); i++) run_frames(comp, 1);
	u_cmd(comp, sense, 1);
	u_results(comp, 2);
	// a TRD's sectors are 256-byte MFM ones: N 1, 3 to 6
	static const unsigned char rd[] = {0x46, 0x00, 5, 0, 3, 1, 6, 0x2a, 0xff};
	u_cmd(comp, rd, 9);
	CPU* cpu = comp->cpu;
	cpu->regBC = 0x2ffd;
	cpu->regDE = 0x2000;
	cpu->regHL = BUF;
	cpu->regPC = 0x21c9;
	return comp;
}

static void plus3(void) {
	printf("== plus3\n");
	compare("ms delay #201C", p3_msdelay, BACK, SHORTER);
	compare("motor #2140", p3_spinup, BACK, SHORTER);
	compare("Read Data #21C3", p3_rddata, 0x21d2, SHORTER);
	Computer* comp = p3_rddata();
	run_to(comp, 0x21d2);
	int ok = 1;
	for (int i = 0; ok && (i < 4 * 256); i++)
		ok = (memRd(comp->mem, BUF + i) == trd_byte(10, 3 + (i >> 8), i & 0xff));
	check("  3..6 in memory", ok);
	compDestroy(comp);
}

int main(int argc, char** argv) {
	if (argc < 3) {
		fprintf(stderr, "fdtrap-bench ROMDIR TMPDIR\n");
		return 2;
	}
	romdir = argv[1];
	snprintf(trd, sizeof(trd), "%s/fdtrap.trd", argv[2]);
	make_trd(trd);
	trdos();
	plus3();
	wd_budget();
	remove(trd);
	return failures ? 1 : 0;
}
