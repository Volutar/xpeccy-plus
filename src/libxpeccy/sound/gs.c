#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "gs.h"
#include "../cpu/Z80/z80.h"

// NeoGS: CKSEL1:0 of GSCFG0 -> the CPU clock (ports.inc C_24MHZ #00 .. C_10MHZ #30)
static const int ngsMHz[4] = {24, 12, 20, 10};

#define GS_UNITS_TICK(mhz)	(1000 * GS_UNITS_NS / (mhz))

// memory map

// the original card: ROM at #0000, RAM page 0 at #4000, and #8000-#FFFF from
// the page register - the ROM for 0, a 32K RAM page from 1 on
static void gs_map_original(GSound* gs) {
	int val = gs->rp0 & 0x1f;
	if (val == 0) {
		memSetBank(gs->mem, 0x80, MEM_ROM, 0, MEM_16K, NULL, NULL, NULL);
		memSetBank(gs->mem, 0xc0, MEM_ROM, 1, MEM_16K, NULL, NULL, NULL);
	} else {
		val--;
		memSetBank(gs->mem, 0x80, MEM_RAM, val << 1, MEM_16K, NULL, NULL, NULL);
		memSetBank(gs->mem, 0xc0, MEM_RAM, (val << 1) + 1, MEM_16K, NULL, NULL, NULL);
	}
}

static void gs_ro_wr(int adr, int val, void* data) {}

// NeoGS, as memmap.v: four 16K windows - page 0 at #0000, page 3 at #4000,
// #8000 and #C000 from MPAG and MPAGEX. With NOROM clear the flash is
// everywhere but #4000-#7FFF (page bits 4:0); else RAM (all 8 bits, 4M), and
// RAMRO keeps the pages with bits 6:1 clear from writes. Not modelled: the
// 2013 ports PG0-PG3 (#20-#23) and the timer with its INT ports (#0C-#0E),
// which no firmware of the card uses.
static void gs_map_neogs(GSound* gs) {
	const unsigned char pg[4] = {0, 3, gs->pg2, gs->pg3};
	int norom = gs->cfg0 & NGS_NOROM;
	int ro = (gs->cfg0 & NGS_RAMRO) && norom;
	for (int w = 0; w < 4; w++) {
		int h = pg[w];
		if (!norom && (w != 1)) {
			memSetBank(gs->mem, w << 6, MEM_ROM, h & 0x1f, MEM_16K, NULL, NULL, NULL);
		} else if (ro && !(h & 0x7e)) {
			memSetBank(gs->mem, w << 6, MEM_RAM, h, MEM_16K, memStdRd, gs_ro_wr, NULL);
		} else {
			memSetBank(gs->mem, w << 6, MEM_RAM, h, MEM_16K, NULL, NULL, NULL);
		}
	}
}

// moves when a channel's byte, a volume or GSCFG0 does: gsVolumeKept's answer is stale
static unsigned gsMixStamp = 1;

void gs_mix_moved(void) {
	gsMixStamp++;
}

void gs_remap(GSound* gs) {
	gsMixStamp++;		// a snapshot's loader ends here
	if (gs->model == GS_NEOGS) {
		gs->tickUnits = GS_UNITS_TICK(ngsMHz[(gs->cfg0 >> 4) & 3]);
		gs_map_neogs(gs);
	} else {
		gs->tickUnits = GS_UNITS_TICK(12);
		memSetBank(gs->mem, 0x00, MEM_ROM, 0, MEM_16K, NULL, NULL, NULL);
		memSetBank(gs->mem, 0x40, MEM_RAM, 0, MEM_16K, NULL, NULL, NULL);
		gs_map_original(gs);
	}
}

static int* gs_ch(GSound* gs, int n) {
	switch (n & 7) {
		case 0: return &gs->ch1;
		case 1: return &gs->ch2;
		case 2: return &gs->ch3;
		case 3: return &gs->ch4;
		case 4: return &gs->ch5;
		case 5: return &gs->ch6;
		case 6: return &gs->ch7;
	}
	return &gs->ch8;
}

// internal MEMRQ
int gsmemrd(int adr, int m1, void* ptr) {
	GSound* gs = (GSound*)ptr;
	adr &= 0xffff;
	unsigned char res = mem_rd_fast(gs->mem, adr) & 0xff;
	// a read at #6000-#7FFF latches the byte into a channel's DAC: A9:A8,
	// A10:A8 on a NeoGS in 8 channels (ports.v snd_addr)
	if ((adr & 0xe000) == 0x6000) {
		int eight = (gs->model == GS_NEOGS) && (gs->cfg0 & NGS_8CHANS);
		int* ch = gs_ch(gs, (adr >> 8) & (eight ? 7 : 3));
		if (*ch != res) gsMixStamp++;
		*ch = res;
		gs->lpDirty = 1;
	}
	return res;
}

void gsmemwr(int adr, int val, void* ptr) {
	GSound* gs = (GSound*)ptr;
	adr &= 0xffff;
	mem_wr_fast(gs->mem, adr, val & 0xff);
	gs->lpDirty = 1;
}

// internal IORQ

// DAMNPORT1 (#0A) and 2 (#0B), on a read and on a write: the data bit from
// bit 0 of the page at #8000, the command bit from bit 5 of a volume
static void gs_damn(GSound* gs, int port) {
	int bit;
	if (port == 0x0a) {
		bit = ((gs->model == GS_NEOGS) ? gs->pg2 : gs->rp0) & 1;
		if (bit) gs->pstate &= 0x7f; else gs->pstate |= 0x80;
	} else {
		bit = (gs->model == GS_NEOGS) ? gs->vol4b5 : ((gs->vol1 >> 5) & 1);
		if (bit) gs->pstate |= 1; else gs->pstate &= 0xfe;
	}
}

// the ports both cards have, #01-#0B
static int gs_port_rd(GSound* gs, int port) {
	switch (port) {
		case 0x01: return gs->pbb_zx;					// ZXCMD
		case 0x02: gs->pstate &= 0x7f; return gs->pb3_zx;		// ZXDATRD
		case 0x03: if (gs->model != GS_NEOGS) gs->pstate |= 0x80; break;
		case 0x04: return gs->pstate;					// ZXSTAT
		case 0x05: gs->pstate &= 0xfe; break;				// CLRCBIT
		case 0x0a:
		case 0x0b: gs_damn(gs, port); break;
	}
	return 0xff;
}

static void gs_port_wr(GSound* gs, int port, int val) {
	switch (port) {
		case 0x01: if (gs->model == GS_NEOGS) gs->led = (val & 1) ? 0 : 1; break;	// LEDCTR
		case 0x02: if (gs->model != GS_NEOGS) gs->pstate &= 0x7f; break;
		case 0x03: gs->pstate |= 0x80; gs->pb3_gs = val; break;		// ZXDATWR
		case 0x05: gs->pstate &= 0xfe; break;				// CLRCBIT
		case 0x06: gs->vol1 = val & 0x3f; gsMixStamp++; break;
		case 0x07: gs->vol2 = val & 0x3f; gsMixStamp++; break;
		case 0x08: gs->vol3 = val & 0x3f; gsMixStamp++; break;
		case 0x09: gs->vol4 = val & 0x3f; gs->vol4b5 = (val >> 5) & 1; gsMixStamp++; break;
		case 0x0a:
		case 0x0b: gs_damn(gs, port); break;
	}
}

// a read a loop may make and still change nothing (gs_loop_at): ZXCMD, ZXSTAT, the NeoGS's settings
static int gs_port_clean(GSound* gs, int port) {
	if (gs->model != GS_NEOGS) port &= 0x0f;
	else if (port & 0xc0) return 0;
	switch (port & 0x3f) {
		case 0x01: case 0x04: return 1;
		case 0x0f: case 0x11: case 0x12: case 0x1b: return gs->model == GS_NEOGS;
	}
	return 0;
}

// The registers of the DMA module DMA_MOD picks. The SD's and the MP3's are not modelled
static int gs_dma_port_rd(GSound* gs, int port) {
	if (gs->dmaMod != GS_DMA_ZX) return 0xff;
	switch (port) {
		case 0x1c: return (gs->dmaAdr >> 16) & 0x3f;
		case 0x1d: return (gs->dmaAdr >> 8) & 0xff;
		case 0x1e: return gs->dmaAdr & 0xff;
	}
	return gs->dmaOn ? 0x80 : 0x00;		// bits 6:0 undefined
}

static void gs_dma_port_wr(GSound* gs, int port, int val) {
	if (gs->dmaMod != GS_DMA_ZX) return;
	switch (port) {
		case 0x1c: gs->dmaAdr = (gs->dmaAdr & 0x00ffff) | ((val & 0x3f) << 16); break;
		case 0x1d: gs->dmaAdr = (gs->dmaAdr & 0x3f00ff) | (val << 8); break;
		case 0x1e: gs->dmaAdr = (gs->dmaAdr & 0x3fff00) | val; break;
		case 0x1f:
			gs->dmaOn = val >> 7;
			if (!gs->dmaOn) gs->dmaReady = 0;	// lets /WAIT go
			break;
	}
}

// The original card decodes A3:A0; the NeoGS #00-#3F (ports.v)
int gsiord(int port, void* ptr) {
	GSound* gs = (GSound*)ptr;
	if (!gs_port_clean(gs, port)) gs->lpDirty = 1;
	if (gs->model != GS_NEOGS) return gs_port_rd(gs, port & 0x0f);
	if (port & 0xc0) return 0xff;
	port &= 0x3f;
	switch (port) {
		case 0x0f: return gs->cfg0;					// GSCFG0
		case 0x11: return gs->sctrl;					// SCTRL
		// SSTAT: no card (detect and protect pulled up), the MP3 control SPI
		// idle, no data request from an MP3 chip
		case 0x12: return 0x0e;
		case 0x1b: return gs->dmaMod;					// DMA_MOD
		case 0x1c:							// DMA_HAD, MAD, LAD, CST
		case 0x1d:
		case 0x1e:
		case 0x1f: return gs_dma_port_rd(gs, port);
	}
	// SD and MP3 SPI read #FF: nothing drives MISO
	return (port <= 0x0b) ? gs_port_rd(gs, port) : 0xff;
}

void gsiowr(int port, int val, void* ptr) {
	GSound* gs = (GSound*)ptr;
	gs->lpDirty = 1;
	val &= 0xff;
	if (gs->model != GS_NEOGS) {
		port &= 0x0f;
		if (port == 0) {
			gs->rp0 = val;
			gs_map_original(gs);
		} else {
			gs_port_wr(gs, port, val);
		}
		return;
	}
	if (port & 0xc0) return;
	port &= 0x3f;
	switch (port) {
		case 0x00:							// MPAG
			gs->pg2 = (gs->cfg0 & NGS_EXPAG) ? ((val << 1) | (val >> 7)) : (val << 1);
			if (!(gs->cfg0 & NGS_EXPAG)) gs->pg3 = (val << 1) | 1;
			gs_map_neogs(gs);
			break;
		case 0x10:							// MPAGEX
			if (!(gs->cfg0 & NGS_EXPAG)) break;
			gs->pg3 = (val << 1) | (val >> 7);
			gs_map_neogs(gs);
			break;
		case 0x16: gs->vol5 = val & 0x3f; gsMixStamp++; break;
		case 0x17: gs->vol6 = val & 0x3f; gsMixStamp++; break;
		case 0x18: gs->vol7 = val & 0x3f; gsMixStamp++; break;
		case 0x19: gs->vol8 = val & 0x3f; gsMixStamp++; break;
		case 0x0f:							// GSCFG0
			gs->cfg0 = val;
			gs_remap(gs);
			break;
		case 0x1b: gs->dmaMod = val & 7; break;				// DMA_MOD
		case 0x1c:							// DMA_HAD, MAD, LAD, CST
		case 0x1d:
		case 0x1e:
		case 0x1f: gs_dma_port_wr(gs, port, val); break;
		case 0x11:							// SCTRL: bit 7 sets or clears the rest
			if (val & 0x80) gs->sctrl |= val & 0x3f;
			else gs->sctrl &= ~val & 0x3f;
			break;
		default:
			if (port <= 0x0b) gs_port_wr(gs, port, val);
			break;
	}
}

int gsintrq(void* ptr) {
	return 0xff;
}

// EXTERNAL

// What a reset line sets (ports.v rst_n): the CPU, and on the NeoGS GSCFG0
// (#30: the flash mapped, 10 MHz) and SCTRL (#0B: both chip selects up, the
// MP3 control at its first speed), the DMA off - the pages at #8000 and the
// DMA's address keep what they had.
static void gs_reset_hw(GSound* gs) {
	cpu_reset(gs->cpu);
	gs_loop_forget(gs);
	if (gs->model == GS_NEOGS) {
		gs->cfg0 = NGS_CFG0_RESET;
		gs->sctrl = NGS_SCTRL_RESET;
		gs->led = 1;
	}
	gs->dmaMod = 0;
	gs->dmaOn = 0;
	gs->dmaReady = 0;
	gs->dmaFree = 0;
	gs_remap(gs);
}

void gs_dma_clear(GSound* gs) {
	gs->dmaMod = 0;
	gs->dmaOn = 0;
	gs->dmaLatch = 0xff;
	gs->dmaAdr = 0;
	gs->dmaReady = 0;
	gs->dmaFree = 0;
	gs->dmaLook = 0;
}

void gs_rom_refresh(GSound* gs) {
	if (gs->model == GS_NEOGS) {
		memcpy(gs->mem->romData, gs->romNGS, NGS_ROM_SIZE);
		memSetSize(gs->mem, NGS_RAM_SIZE, NGS_ROM_SIZE);
	} else {
		memcpy(gs->mem->romData, gs->romGS, GS_ROM_SIZE);
		memSetSize(gs->mem, GS_RAM_SIZE, GS_ROM_SIZE);
	}
	gs_remap(gs);
	gs_loop_forget(gs);
}

// Another card, or a new flash in it, comes up as from the power: the time the
// old one was owed (a parked card's may be long) is not the new one's, and its
// INT divider starts at 0
void gs_set_model(GSound* gs, int model) {
	gs->model = (model == GS_NEOGS) ? GS_NEOGS : GS_ORIGINAL;
	gs->pg2 = 0;
	gs->pg3 = 1;
	gs->rp0 = 0;
	gs_rom_refresh(gs);
	gs_reset_hw(gs);
	gs->dmaLook = 0;
	gs->due = 0;
	gs->intDue = GS_INT_UNITS;
}

// The machine's power is the card's: its RAM comes up empty, the latches and
// the DACs at their power-on values, the CPU from its reset. gsCreate ends here.
void gs_power_on(GSound* gs) {
	memset(gs->mem->ramData, 0x00, sizeof(gs->mem->ramData));
	gs->pb3_gs = 0;
	gs->pb3_zx = 0;
	gs->pbb_zx = 0;
	gs->pstate = 0x7e;
	gs->vol1 = gs->vol2 = gs->vol3 = gs->vol4 = 0;
	gs->vol5 = gs->vol6 = gs->vol7 = gs->vol8 = 0;
	gs->ch1 = gs->ch2 = gs->ch3 = gs->ch4 = 0xff;
	gs->ch5 = gs->ch6 = gs->ch7 = gs->ch8 = 0xff;
	gs->vol4b5 = 0;
	gs->cfg0 = 0;
	gs->sctrl = NGS_SCTRL_RESET;
	gs->led = 0;
	gs_dma_clear(gs);
	gsMixStamp++;
	gs_set_model(gs, gs->model);
}

GSound* gsCreate() {
	GSound* res = (GSound*)malloc(sizeof(GSound));
	memset(res,0x00,sizeof(GSound));
	res->cpu = cpuCreate(CPU_Z80, gsmemrd, gsmemwr, gsiord, gsiowr, gsintrq, NULL, res);
	res->cpu->inten = 0;
	res->cpu->flgACK = 1;
	res->mem = memCreate();
	res->romGS = (unsigned char*)malloc(GS_ROM_SIZE);
	res->romNGS = (unsigned char*)malloc(NGS_ROM_SIZE);
	memset(res->romGS, 0xff, GS_ROM_SIZE);
	memset(res->romNGS, 0xff, NGS_ROM_SIZE);
	memSetSize(res->mem, GS_RAM_SIZE, GS_ROM_SIZE);
	res->model = GS_ORIGINAL;
	res->tickUnits = GS_UNITS_TICK(12);
	res->intDue = GS_INT_UNITS;
	res->lpHead = -1;
	memSetBank(res->mem, 0x00, MEM_ROM, 0, MEM_16K, NULL, NULL, NULL);
	memSetBank(res->mem, 0x40, MEM_RAM, 0, MEM_16K, NULL, NULL, NULL);
	memSetBank(res->mem, 0x80, MEM_RAM, 0, MEM_16K, NULL, NULL, NULL);
	memSetBank(res->mem, 0xc0, MEM_RAM, 1, MEM_16K, NULL, NULL, NULL);
	res->stereo = GS_12_34;
	res->sep = 75;		// the PSG's default
	gs_power_on(res);
	return res;
}

void gsDestroy(GSound* gs) {
	gsMixStamp++;		// another card may be made at this address
	cpuDestroy(gs->cpu);
	memDestroy(gs->mem);
	free(gs->romGS);
	free(gs->romNGS);
	free(gs);
}

// the time before the reset is the old program's: a parked card, or one run only
// once a frame in fast mode, may owe a lot of it
void gsReset(GSound* gs) {
	if (!gs->reset) return;
	gsFlush(gs);
	gs_reset_hw(gs);
}

void gsSync(GSound* gs, int ns) {
	if (!gs->enable) return;
	gs->due += (long long)ns * GS_UNITS_NS;
}

// The card's firmware waits in HALT. Halted with nothing it would take, the
// Z80 repeats one M1 cycle of 4 T - a read at PC+1, R counting, no other
// work - so all but the last of the cycles up to the next INT, or to the end
// of the time given, are counted at once; the last runs as ever, and leaves
// everything as the cycles one by one would.
static void gs_halt_skip(GSound* gs) {
	CPU* cpu = gs->cpu;
	if (!cpu->flgHALT || cpu_int_ready(cpu)) return;
	long long h = 4LL * gs->tickUnits;
	long long n = (gs->due + h - 1) / h;		// the cycles the time given holds
	long long ni = (gs->intDue + h - 1) / h;	// the cycles to the next INT
	if (ni < n) n = ni;
	if (n < 2) return;
	n--;
	gs->lpDirty = 1;		// a HALT is the halt skip's, not the loop skip's
	cpu->regR += (unsigned char)n;
	gs->due -= n * h;
	gs->intDue -= n * h;
}

void gs_loop_forget(GSound* gs) {
	gs->lpHead = -1;
	gs->lpPark = 0;
	gs->lpWait = 0;
	gs->lpBack = 0;
}

// Whole turns from the head counted at once, short of the next INT the turns
// could take; part of a turn is always left to run as ever.
static void gs_loop_skip(GSound* gs) {
	CPU* cpu = gs->cpu;
	long long turn = (long long)gs->lpLen * gs->tickUnits;
	long long lim = gs->due;
	if (gs->lpEi && (gs->intDue < lim)) lim = gs->intDue;
	if ((turn <= 0) || (lim <= turn)) return;
	long long k = (lim - 1) / turn;
	cpu->regR += (unsigned char)(k * gs->lpStep);
	gs->lpR = cpu->regR;			// the head's R, for the next turn's step
	gs->due -= k * turn;
	gs->intDue -= k * turn;
	if (gs->intDue <= 0) {
		gs->intDue += (-gs->intDue / GS_INT_UNITS + 1) * GS_INT_UNITS;
		cpu->intrq |= Z80_INT;
	}
}

_Static_assert(sizeof(((GSound*)0)->lpRegs) == sizeof(((CPU*)0)->regs), "lpRegs: the CPU's regs");
_Static_assert(sizeof(((GSound*)0)->lpFlags) == sizeof(((CPU*)0)->flags), "lpFlags: the CPU's flags");

// every register and flag as at the head, R aside
static int gs_loop_same(GSound* gs) {
	CPU* cpu = gs->cpu;
	size_t rOfs = (unsigned char*)&cpu->regR - (unsigned char*)cpu->regs;	// R's byte in regs
	unsigned char r = cpu->regR;
	cpu->regR = ((unsigned char*)gs->lpRegs)[rOfs];
	int same = !memcmp(cpu->regs, gs->lpRegs, sizeof(gs->lpRegs))
		&& !memcmp(cpu->flags, gs->lpFlags, sizeof(gs->lpFlags));
	cpu->regR = r;
	return same;
}

// the mix's flush may leave the CPU at the head: no INT the turns take falls in the time given
static int gs_park_ok(GSound* gs) {
	return !(gs->lpEi && (gs->due >= gs->intDue));
}

// A jump back or to itself: a loop's head. A clean turn (lpDirty) that brings back
// every register but R makes it a loop to count (state.md of gs-perf has the why).
// park: stop at the head (1 back) instead.
static int gs_loop_at(GSound* gs, int park) {
	CPU* cpu = gs->cpu;
	int pc = cpu->regPC;
	int found = 0;
	// a turn with EI anywhere takes an INT already asked for, DI at the head or not
	int ei = gs->lpIff || cpu->flgIFF1;
	int asked = (cpu->intrq & Z80_INT) && ei;
	if (gs->lpWait > 0) {
		gs->lpWait--;
		gs->lpHead = -1;
	} else if ((pc == gs->lpHead) && !gs->lpDirty && !asked && !cpu_int_ready(cpu) && gs_loop_same(gs)) {
		gs->lpLen = gs->lpT;
		gs->lpStep = cpu->regR - gs->lpR;
		gs->lpEi = ei;
		gs->lpBack = 0;
		found = 1;
	} else {
		// a head that fails is looked at less often after, up to every 32nd
		if (gs->lpHead >= 0) {
			gs->lpWait = gs->lpBack;
			gs->lpBack = gs->lpBack ? ((gs->lpBack < 16) ? gs->lpBack * 2 : 32) : 1;
		}
		gs->lpHead = -1;
		if (!gs->lpWait) {
			gs->lpHead = pc;
			memcpy(gs->lpRegs, cpu->regs, sizeof(gs->lpRegs));
			memcpy(gs->lpFlags, cpu->flags, sizeof(gs->lpFlags));
		}
	}
	gs->lpT = 0;
	gs->lpR = cpu->regR;
	gs->lpDirty = 0;
	gs->lpIff = 0;
	if (!found) return 0;
	if (park && gs_park_ok(gs)) {
		gs->lpPark = 1;
		return 1;
	}
	gs_loop_skip(gs);
	return 0;
}

// INT comes from the card's own divider at 37.5 kHz, whatever the CPU runs at.
// park: the mix's flush, which needs only the DAC levels a clean loop leaves alone
static void gs_run(GSound* gs, int park) {
	CPU* cpu = gs->cpu;
	if (gs->lpPark) {
		if (park && gs_park_ok(gs)) return;
		gs->lpPark = 0;
		gs_loop_skip(gs);
	}
	const opCode* ldar = &cpu->tabs->ed[0x5f];	// LD A,R and LD R,A: a turn that
	const opCode* ldra = &cpu->tabs->ed[0x4f];	// reads R, or sets it
	while (gs->due > 0) {
		gs_halt_skip(gs);
		if (cpu_int_ready(cpu)) gs->lpDirty = 1;
		if (cpu->flgIFF1) gs->lpIff = 1;
		int pc = cpu->regPC;
		int t = cpu_exec(cpu);
		long long u = (long long)t * gs->tickUnits;
		gs->due -= u;
		gs->intDue -= u;
		gs->lpT += t;
		if ((cpu->op == ldar) || (cpu->op == ldra)) gs->lpDirty = 1;
		while (gs->intDue <= 0) {
			gs->intDue += GS_INT_UNITS;
			cpu->intrq |= Z80_INT;
		}
		if ((cpu->regPC <= pc) && gs_loop_at(gs, park)) return;
	}
}

void gsFlush(GSound* gs) {
	if (!gs->enable) return;
	gs_run(gs, 0);
}

void gsFlushMix(GSound* gs) {
	if (!gs->enable) return;
	gs_run(gs, 1);
}

// A snapshot keeps less than an INT period of the time owed (szx_ext.c): a parked
// CPU's pile is run out first. Run out, it is where it would have been anyway.
void gsSettle(GSound* gs) {
	if (!gs->enable) return;
	if (gs->lpPark || (gs->due >= GS_INT_UNITS)) gs_run(gs, 0);
}

// ZX-DMA, the host's accesses (comp_gs_sync). A CPU parked in its loop stays there:
// a clean loop writes no port, so it turns no DMA on or off. With the DMA on the time it is
// owed runs out: that is from before the byte, which the loop may wait for, and its stall
void gs_dma_run(GSound* gs, int ns) {
	long long u = (long long)ns * GS_UNITS_NS;
	gs->due += u;
	gs_run(gs, 1);
	if (gs->dmaOn) gs_run(gs, 0);
	gs->due -= u;
}

// The host's accesses are looked at from its write to the card to GS_DMA_LOOK frame ends
// after, and while the DMA is on or chosen. The card may turn it on at any time: that is
// seen at an access looked at, a port read or a frame end - moments of the host's own,
// not the mix's flushes, so a netplay's sides see the same.
static void gs_dma_seen(GSound* gs) {
	if ((gs->dmaMod == GS_DMA_ZX) || gs->dmaOn) gs->dmaLook = GS_DMA_LOOK;
}

void gs_dma_frame(GSound* gs) {
	if (!gs->enable || (gs->model != GS_NEOGS)) return;
	gs_run(gs, 1);
	if (gs->dmaLook) gs->dmaLook--;
	gs_dma_seen(gs);
}

// Another program is put in by a file. The machine's reset does not reach the card (its
// ngs_promo.txt), and one left with the DMA on would stand in place of the ROM
void gs_dma_drop(GSound* gs) {
	if ((gs->dmaMod != GS_DMA_ZX) && !gs->dmaOn) return;	// a card taken out may come back
	gsFlush(gs);
	gs_reset_hw(gs);
}

// The byte's place in the RAM. The address counts on, and the CPU stands for t T: never
// longer than the byte takes, so a host of any speed leaves it no pile of time
static unsigned char* gs_dma_cell(GSound* gs, int t) {
	unsigned char* p = gs->mem->ramData + (gs->dmaAdr & GS_DMA_ADR_RAM);
	long long u = t * gs->tickUnits;
	gs->dmaAdr = (gs->dmaAdr + 1) & GS_DMA_ADR_REG;
	gs->due -= u;
	gs->intDue -= u;
	if (gs->intDue <= 0) {
		gs->intDue += GS_INT_UNITS;
		gs->cpu->intrq |= Z80_INT;
		gs_loop_forget(gs);
	}
	return p;
}

// a read gets what the read before it fetched, and fetches the next
int gs_dma_rd(GSound* gs) {
	int res = gs->dmaLatch;
	gs->dmaLatch = *gs_dma_cell(gs, GS_DMA_STALL);
	return res;
}

void gs_dma_wr(GSound* gs, int val, int more) {
	*gs_dma_cell(gs, more ? GS_DMA_MORE : GS_DMA_STALL) = val & 0xff;
	gs_loop_forget(gs);		// what the CPU reads has changed
}

// the host's side: #B3 data, #BB command and state; the NeoGS adds #33,
// GSCTR (write): #80 resets the card, #40 is its NMI, #20 toggles its LED

int gsCheck(GSound* gs, int adr) {
	if (!gs->enable) return 0;
	if ((adr & 0xf7) != 0xb3) return 0;	// bit3 is for register selection
	return 1;
}

static int gs_ctr(GSound* gs, int adr, int data) {
	if (!gs->enable || (gs->model != GS_NEOGS) || ((adr & 0xff) != 0x33)) return 0;
	gsFlush(gs);
	gs->dmaLook = GS_DMA_LOOK;
	if (data & 0x80) {
		gs_reset_hw(gs);
		gs->intDue = GS_INT_UNITS;
	}
	if (data & 0x40) {
		gs->cpu->intrq |= Z80_NMI;
		gs_loop_forget(gs);
	}
	if (data & 0x20) gs->led ^= 1;
	return 1;
}

int gsWrite(GSound* gs, int adr, int data) {
	if (gs_ctr(gs, adr, data)) return 1;
	if (!gsCheck(gs, adr)) return 0;
	gsFlush(gs);
	if (gs->model == GS_NEOGS) gs->dmaLook = GS_DMA_LOOK;
	if (adr & 8) {
		gs->pbb_zx = data & 0xff;
		gs->pstate |= 1;
	} else {
		gs->pb3_zx = data & 0xff;
		gs->pstate |= 0x80;		// set b7,state
	}
	gs_loop_forget(gs);		// what the CPU reads has changed
	return 1;
}

int gsRead(GSound* gs, int adr, int* dptr) {
	if (!gsCheck(gs, adr)) return 0;
	gsFlush(gs);
	gs_dma_seen(gs);
	if (adr & 8) {
		*dptr = gs->pstate;
	} else {
		*dptr = gs->pb3_gs;
		gs->pstate &= 0x7f;
		gs_loop_forget(gs);
	}
	return 1;
}

// mix

// One channel of the original card: the sample DAC's reference is the
// volume DAC's output, both against GND, so the level is code * vol and a
// volume change moves the mid level too.
static int gs_chan_original(int ch, int vol) {
	return ch * vol;
}

// NeoGS, sound_mulacc.v: the sample signed around #80 (or as it is, with
// INV7B), times the volume
static int gs_chan_neogs(GSound* gs, int ch, int vol) {
	int s = (gs->cfg0 & NGS_INV7B) ? (signed char)ch : (ch - 0x80);
	return s * vol;
}

// The original card: 1+2 left, 3+4 right, and each side's output reaches the
// other mixer's + input (22K against 6K8 to VIRTGND, that input's gain 2):
// solved for both sides, ~0.47 of the other side against 1 of its own. The
// sum is divided by 1.47, so all four at full are no louder than they were
// without the bleed.
static sndPair gs_mix_original(GSound* gs) {
	sndPair res;
	int l = (gs_chan_original(gs->ch1, gs->vol1) + gs_chan_original(gs->ch2, gs->vol2)) / 2;
	int r = (gs_chan_original(gs->ch3, gs->vol3) + gs_chan_original(gs->ch4, gs->vol4)) / 2;
	res.left = (l * 100 + r * 47) / 147;
	res.right = (r * 100 + l * 47) / 147;
	return res;
}

// NeoGS, sound_main.v: 8 channels 1,2,5,6 left and 3,4,7,8 right; panning 4
// channels, samples 1-4 with volumes 1,2,5,6 left and 3,4,7,8 right (the
// volume read at {chanptr[1], lrptr, chanptr[0]}); plain 4 channels, 1,2
// left and 3,4 right, each summed twice. A quarter of the 16-bit sum, so 4
// channels peak where the original card's do.
static sndPair gs_mix_neogs(GSound* gs) {
	sndPair res;
	int l, r;
	if (gs->cfg0 & NGS_8CHANS) {
		l = gs_chan_neogs(gs, gs->ch1, gs->vol1) + gs_chan_neogs(gs, gs->ch2, gs->vol2)
			+ gs_chan_neogs(gs, gs->ch5, gs->vol5) + gs_chan_neogs(gs, gs->ch6, gs->vol6);
		r = gs_chan_neogs(gs, gs->ch3, gs->vol3) + gs_chan_neogs(gs, gs->ch4, gs->vol4)
			+ gs_chan_neogs(gs, gs->ch7, gs->vol7) + gs_chan_neogs(gs, gs->ch8, gs->vol8);
	} else if (gs->cfg0 & NGS_PAN4CH) {
		l = gs_chan_neogs(gs, gs->ch1, gs->vol1) + gs_chan_neogs(gs, gs->ch2, gs->vol2)
			+ gs_chan_neogs(gs, gs->ch3, gs->vol5) + gs_chan_neogs(gs, gs->ch4, gs->vol6);
		r = gs_chan_neogs(gs, gs->ch1, gs->vol3) + gs_chan_neogs(gs, gs->ch2, gs->vol4)
			+ gs_chan_neogs(gs, gs->ch3, gs->vol7) + gs_chan_neogs(gs, gs->ch4, gs->vol8);
	} else {
		l = 2 * (gs_chan_neogs(gs, gs->ch1, gs->vol1) + gs_chan_neogs(gs, gs->ch2, gs->vol2));
		r = 2 * (gs_chan_neogs(gs, gs->ch3, gs->vol3) + gs_chan_neogs(gs, gs->ch4, gs->vol4));
	}
	res.left = l / 4;
	res.right = r / 4;
	return res;
}

// What reaches the ears is a listener's choice as the PSG's is: each side
// takes some of the other, the sum kept. 100 leaves the card's own output,
// mono is 0.
sndPair gsVolume(GSound* gs) {
	sndPair res = {0, 0};
	if (!gs->enable) return res;
	res = (gs->model == GS_NEOGS) ? gs_mix_neogs(gs) : gs_mix_original(gs);
	return snd_sep(res, (gs->stereo == GS_MONO) ? 0 : gs->sep);
}

// the listener's settings are not the card's writes: they are looked at each time
sndPair gsVolumeKept(GSound* gs, gsKept* k) {
	if ((k->gs == gs) && (k->stamp == gsMixStamp) && (k->cfg0 == gs->cfg0) && (k->sep == gs->sep)
			&& (k->stereo == gs->stereo) && (k->model == gs->model))
		return k->mix;
	k->mix = gsVolume(gs);
	k->gs = gs;
	k->stamp = gsMixStamp;
	k->cfg0 = gs->cfg0;
	k->sep = gs->sep;
	k->stereo = gs->stereo;
	k->model = gs->model;
	return k->mix;
}
