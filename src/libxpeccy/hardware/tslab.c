#include "hardware.h"
#include "../xlog.h"
#include "../cpu/Z80/z80.h"
#include "zx_step.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#define flgMEN	flag[0]		// 15AF[4] = FM_EN
#define flgVDOS	TSL_FLG_VDOS
#define flgLINT	TSL_FLG_LINT
#define flgDINT	TSL_FLG_DINT
#define flgWINT	TSL_FLG_WINT

#define regMADR	reg[16]		// 15AF[0..3] = MapAddr
#define dmaLen	reg[17]
#define dmaCnt	reg[18]
#define fmLow	reg[20]		// FMAPS: even byte waiting for its odd one
#define fddOpen	reg[21]		// FDDVirt b7: the disk ports answer outside DOS too

#define dmaSrc	xreg[0]
#define dmaDst	xreg[1]
#define frmHold	xreg[2].i	// dots of frame INT pulse held while VDOS runs

// Ram in window 0 without W0_WE (#21AF bit 1) reads but drops writes.
static void tslNoWr(int adr, int val, void* data) {}

void tslMapMem(Computer* comp) {
// bank0 maping taken from Unreal(TSConf)
	if (comp->flgVDOS) {
		memSetBank(comp->mem,0x00,MEM_RAM,0xff, MEM_16K,NULL,NULL,NULL);		// vdos on : ramFF in bank0
	} else {
		int pg = (comp->tsconf.p21af & 4) ? comp->tsconf.Page0 : (comp->tsconf.Page0 & 0xfc) | ((comp->flgROM) ? 1 : 0) | (comp->flgDOS ? 0 : 2);
		if (comp->tsconf.p21af & 8)
			memSetBank(comp->mem,0x00,MEM_RAM,pg, MEM_16K,NULL,(comp->tsconf.p21af & 2) ? NULL : tslNoWr,NULL);
		else
			memSetBank(comp->mem,0x00,MEM_ROM,pg, MEM_16K,NULL,NULL,NULL);
	}
}

// A .spg carries no palette - on hardware the loader's is still in CRAM - so seed the
// bank PALSEL points at after reset, as unreal's load_spec_colors() does. 0RRrrrGG gggBBbbb.
static const unsigned short tslSpecCols[16] = {
	0x0000, 0x0010, 0x4000, 0x4010, 0x0200, 0x0210, 0x4200, 0x4210,
	0x0000, 0x0018, 0x6000, 0x6018, 0x0300, 0x0318, 0x6300, 0x6318
};

void tslUpdatePal(Computer* comp);

void tslReset(Computer* comp) {
	unsigned char* cp = comp->vid->tsconf.cram + (0xf0 << 1);
	comp->vid->tsconf.scrPal = 0xf0;
	memset(comp->vid->tsconf.cram,0x00,0x200);
	for (int i = 0; i < 16; i++) {
		*cp++ = tslSpecCols[i] & 0xff;
		*cp++ = tslSpecCols[i] >> 8;
	}
	tslUpdatePal(comp);
	comp->flgROM = 0;
	comp->flgDOS = 0;
	comp->cmos.mode = 2;
	kbd_set_repeat(comp->keyb, 0);		// what the avr asks the ps/2 keyboard for
	comp->tsconf.p21af = 0x04;
	comp->tsconf.Page0 = 0;
	// #0FAF resets to 0 like every other TS register; white is a ROM's doing, not the machine's
	comp->vid->nextbrd = 0x00;

	comp->vid->tsconf.p00af = 0;
	comp->vid->tsconf.xOffset = 0;
	comp->vid->tsconf.yOffset = 0;
	comp->vid->tsconf.p07af = 0x0f;

	comp->vid->vidPage = 5;
	comp->vid->tsconf.T0XOffset = 0;
	comp->vid->tsconf.T0YOffset = 0;
	comp->vid->tsconf.T1XOffset = 0;
	comp->vid->tsconf.T1YOffset = 0;
	comp->vid->tsconf.tconfig = 0;
	comp->vid->tsconf.intLine = 0;
	comp->vid->tsconf.intInc = 0;
	comp->vid->tsconf.hsint = 2;		// HSINT resets to 1
	comp->vid->tsconf.lat.mask = 0;
	vid_set_int_pos(comp->vid, comp->vid->tsconf.hsint, 0);
	comp->vid->inten = 1;
	comp->flgLINT = 0;		// the ack latches are not cleared anywhere else
	comp->flgDINT = 0;
	comp->flgWINT = 0;		// the AVR's own state is not the Z80's to reset
	comp->flgVDOS = 0;
	comp->frmHold = 0;
	comp->flgMEN = 0;			// FMAPS off
	comp->tsconf.cacheConf = 0;
	memset(comp->tsconf.cache, 0, sizeof(comp->tsconf.cache));
	comp->tsconf.dma.act = 0;
	comp->tsconf.cpuDram = 0;		// these four are not used, but a file of an older build may bring them
	comp->tsconf.dma.free = 0;
	comp->tsconf.dma.frac = 0;
	comp->vid->tsconf.dramLoad = 0;
	memset(&comp->tsbus, 0, sizeof(comp->tsbus));
	memset(&comp->vid->tsbus, 0, sizeof(comp->vid->tsbus));
	comp->sdc->on = 1;
	for (int i = 0; i < 4; i++)		// FDDVirt = 0
		comp->dif->fdc->flop[i]->virt = 0;
	comp->fddOpen = 0;
	memSetBank(comp->mem, 0x40, MEM_RAM, 5, MEM_16K, NULL, NULL, NULL);
	memSetBank(comp->mem, 0x80, MEM_RAM, 2, MEM_16K, NULL, NULL, NULL);
	memSetBank(comp->mem, 0xc0, MEM_RAM, 0, MEM_16K, NULL, NULL, NULL);
	tsu_reset(comp->vid);
	comp->vid->tslKey = -1;		// vmode may have been set behind the ports' back
	tslUpdatePorts(comp->vid);
	tslMapMem(comp);
}

static const unsigned char tslCoLevs[32] = {
	0,11,21,32,42,53,64,74,
	85,95,106,117,127,138,148,159,
	170,180,191,201,212,223,233,244,
	255,255,255,255,255,255,255,255
};

static const unsigned char tsl5bLevs[32] = {
	0,8,16,24,32,41,49,57,
	65,74,82,90,98,106,115,123,
	131,139,148,156,164,172,180,189,
	197,205,213,222,230,238,246,255
};

// a CRAM word takes effect at once, from the dot the ray is on (video_out.v reads CRAM per dot)
static void tslUpdatePalEntry(Computer* comp, int i) {
	int col = (comp->vid->tsconf.cram[(i << 1) + 1] << 8) | (comp->vid->tsconf.cram[i << 1]);
	const unsigned char* tab = (col & 0x8000) ? tsl5bLevs : tslCoLevs;
	xColor xcol;
	xcol.r = tab[(col >> 10) & 0x1f];
	xcol.g = tab[(col >> 5) & 0x1f];
	xcol.b = tab[col  & 0x1f];
	vid_set_col(comp->vid, i, xcol);
}

void tslUpdatePal(Computer* comp) {
	for (int i = 0; i < 256; i++)
		tslUpdatePalEntry(comp, i);
}

// The cache (zmem.v): 256 words of RAM, one per A8..A1, tagged with page and A13..A9. A
// write to a cached word drops it.
static int ts_cache_tag(Computer* comp, int adr) {
	int bank = comp->mem->bank[(adr >> 8) & 0xff];
	if (bank < 0) return 0;
	return 0x8000 | (bank << 5) | ((adr >> 9) & 0x1f);
}

// cpu->t is after T2. The DRAM is asked in the middle of T1, at 14 MHz at T2's start (zmem.v
// cpu_req). Marked there by the middle of T2: tsbus.half is not looked at, and with either
// value of it that is a clock of the same dot
static void ts_cpu_ask(Computer* comp) {
	int half = (comp->cpu->t - res4) * 2 - ((comp->hwMul == 4) ? 1 : 3);
	tsu_cpu_mark(comp->vid, half * comp->nsPerTickFixed / 2);
}

// == the DRAM's cycles ==
// One a dot, four 28 MHz clocks c0..c3. arbiter.v gives it to the bitmap when it must have
// it, else to the cpu, the bitmap, the tiles and sprites, the DMA, in this order.

// 28 MHz clocks from the frame's start to h half ticks past the ray
static int ts_ray_clk(Computer* comp, int h) {
	Video* vid = comp->vid;
	long long p = vid->nsPerDotFixed;
	long long f = vid->nsDrawFixed + h * comp->nsPerTickFixed / 2;
	// the eighth: a dot is not a whole number of fixed ns; the 64: f may be a little below 0
	int q = (int)((f * 4 + 64 * p + p / 8) / p) - 64;
	return (vid->ray.y * vid->full.x + vid->ray.x) * 4 + q + comp->tsbus.half;
}

// ...and past cpu->t
static int ts_clk(Computer* comp, int h) {
	return ts_ray_clk(comp, (comp->cpu->t - res4) * 2 + h);
}

static inline int ts_t_clk(Computer* comp) {	// of one tick
	return (comp->hwMul == 4) ? 2 : (comp->hwMul == 2) ? 4 : 8;
}

// ticks as 28 MHz clocks, for the time between two of the cpu's cycles: it wraps
static inline unsigned ts_clk_cnt(Computer* comp, int t) {
	return (unsigned)t * ts_t_clk(comp) + comp->tsbus.half;
}

// the frame's clock less that count: inside an instruction, and after it
static unsigned ts_clk_off(Computer* comp) {
	return ts_clk(comp, 0) - ts_clk_cnt(comp, comp->tickCount + comp->cpu->t);
}

static unsigned ts_ray_off(Computer* comp) {
	return ts_ray_clk(comp, 0) - ts_clk_cnt(comp, comp->tickCount);
}

// the dot of the frame that clock is in
static int ts_clk_dot(Computer* comp, int clk) {
	int full = comp->vid->full.x * comp->vid->full.y;
	int d = clk >> 2;
	return (d < 0) ? d + full : (d >= full) ? d - full : d;
}

// The bitmap's fetch window at a dot: how far into it, -1 outside. *n: dots to its end, or
// to its start (no further than the line's end). Two lines are held, the one of the ray and
// the one before it: k is the latter for its own dots, else the former. A line not held is
// taken to be as that one, the bitmap on it by top and bot
static int ts_bmp_win(Video* vid, int x, int y, int* mode, int* n) {
	int cur = vid->tsbus.y & 1;
	int k = ((y == vid->tsbus.y) || ((y + 1) % vid->full.y != vid->tsbus.y)) ? cur : cur ^ 1;
	int on = ((y & 1) == k) ? vid->tsbus.on[k] : (y >= vid->tsbus.top) && (y < vid->tsbus.bot);
	int beg = vid->tsbus.beg[k];
	*mode = vid->tsbus.mode[k];
	if (on && (x < vid->tsbus.end[k])) {
		*n = (x < beg) ? beg - x : vid->tsbus.end[k] - x;
		return (x < beg) ? -1 : x - beg;
	}
	*n = vid->full.x - x;
	if (beg >= 0) return -1;
	// a wide window's next line starts on this one
	y = (y + 1) % vid->full.y;
	if ((y < vid->tsbus.top) || (y >= vid->tsbus.bot)) return -1;
	beg += vid->full.x;
	if (x < beg) *n = beg - x;
	return (x < beg) ? -1 : x - beg;
}

// w clocks more for the cpu at 14 MHz: it may stand half a tick past what cpu->t counts
static inline void ts_wait(Computer* comp, int w) {
	w += comp->tsbus.half;
	comp->cpu->t += w >> 1;
	comp->tsbus.half = w & 1;
}

// c0..c3 the cycle's T1 begins at, at 14 MHz; cpu->t is after T2. By the ray once, then by
// the count's parity
static inline int ts_phase(Computer* comp) {
	int c = ((comp->tickCount + comp->cpu->t) & 1) * 2 + 2 + comp->tsbus.half;
	if (!comp->tsbus.par) comp->tsbus.par = ((ts_clk(comp, -2) - c) & 2) ? 2 : 1;
	return (c + comp->tsbus.par * 2 - 2) & 3;
}

// At 14 MHz a write is not waited for, but its cycle may be the last one the bitmap leaves
// the cpu in a block, and then the cpu stands still over the rest of the block (zmem.v
// stall14_cyc, arbiter.v cpu_next). Only 256c is so tight: a block of 2, one for the cpu.
// A read right after the write goes on standing for its first clock only.
static void ts_wr_wait(Computer* comp) {
	int mode, n;
	int d = ts_clk_dot(comp, ts_clk(comp, -2));
	int x = ts_bmp_win(comp->vid, d % comp->vid->full.x, d / comp->vid->full.x, &mode, &n);
	if ((x < 0) || (x & 1) || (mode != 2)) return;
	if (!ts_phase(comp)) {
		comp->tsbus.owed = 1;
		comp->tsbus.owedAt = comp->tickCount + comp->cpu->t + 3;
	}
	ts_wait(comp, 4);
}

// A DRAM cycle for the cpu. When it asked is kept: a DMA in progress goes by it, and one that
// starts finds by the last ones what the tiles and sprites have had of their line. Not a
// HALT's, which fast mode runs past (comp_halt_skip).
static inline void ts_cpu_cycle(Computer* comp) {
	if (comp->vid->tsu.rec) ts_cpu_ask(comp);
	if (comp->cpu->flgHALT && !comp->tsconf.dma.act) return;
	int h = (comp->hwMul == 4) ? 2 : ts_t_clk(comp) * 3 / 2;	// clocks from there to cpu->t
	comp->tsbus.ask[comp->tsbus.nask++ & (TS_ASKS - 1)] = (int)(ts_clk_cnt(comp, comp->tickCount + comp->cpu->t) - h);
	if (comp->tsbus.nask < 2 * TS_ASKS) return;
	comp->tsbus.nask = TS_ASKS;
	comp->tsbus.dma.done = (comp->tsbus.dma.done > TS_ASKS) ? comp->tsbus.dma.done - TS_ASKS : 0;
}

// a write's wait partly given back to the read right after it, a ROM's too
static inline void ts_owed(Computer* comp, int hit) {
	int now = comp->tickCount + comp->cpu->t - 2;
	comp->tsbus.owed = 0;
	if (hit && (comp->hwMul == 4) && (now == comp->tsbus.owedAt)) ts_wait(comp, -3);
}

// At 14 MHz a read the cache cannot answer waits for the DRAM: an opcode's up to c2, 6 clocks
// from c0, another's a clock more (zmem.v)
static void ts_cache_rd(Computer* comp, int adr, int m1) {
	int tag = ts_cache_tag(comp, adr);
	unsigned short* c = &comp->tsconf.cache[(adr >> 1) & 0xff];
	int hit = !tag || ((*c == tag) && (comp->tsconf.cacheConf & (1 << ((adr >> 14) & 3))));
	if (comp->tsbus.owed) ts_owed(comp, hit);
	if (hit) return;
	*c = tag;
	ts_cpu_cycle(comp);
	if (comp->hwMul == 4) ts_wait(comp, (m1 ? 6 : 7) - ts_phase(comp));
}

// window 0 shut to writes (zmem.v ramwr_en): the DRAM is not asked, the word stays cached
static inline int ts_wr_shut(Computer* comp, int adr) {
	return (adr < 0x4000) && !(comp->tsconf.p21af & 0x02) && !comp->flgVDOS;
}

static void ts_cache_wr(Computer* comp, int adr) {
	int tag = ts_cache_tag(comp, adr);
	comp->tsbus.owed = 0;
	if (!tag || ts_wr_shut(comp, adr)) return;
	ts_cpu_cycle(comp);
	if ((comp->hwMul == 4) && (comp->vid->tsbus.mode[comp->vid->tsbus.y & 1] == 2)) ts_wr_wait(comp);
	unsigned short* c = &comp->tsconf.cache[(adr >> 1) & 0xff];
	if (*c == tag) *c = 0;
}

// Every opcode fetch from #3Dxx of the 48K ROM, and leaving VDOS, hold the cpu clock for
// one 7 MHz tact (zclock.v dos_stall): a whole tick at 3.5 and 7 MHz, two at 14
static void ts_dos_stall(Computer* comp) {
	comp->cpu->t += (comp->hwMul == 4) ? 2 : 1;
}

// TR-DOS on an M1 at adr (Beta Disk): left from above #4000 unless VDOS holds
// it, entered from #3Dxx of the BASIC ROM
static inline int ts_dos_leaves(Computer* comp, int adr) {
	return comp->flgDOS && (adr >= 0x4000) && !comp->flgVDOS;
}

static inline int ts_dos_enters(Computer* comp, int adr) {
	return ((adr & 0xff00) == 0x3d00) && comp->flgROM && !(comp->tsconf.p21af & 0x04);
}

int tsl_fetch_dos(Computer* comp, int adr) {
	if (comp->dif->type != DIF_BDI) return comp->flgDOS;
	return ts_dos_enters(comp, adr) || (comp->flgDOS && !ts_dos_leaves(comp, adr));
}

int tslMRd(Computer* comp, int adr, int m1) {
	if (m1 && (comp->dif->type == DIF_BDI)) {
		if (ts_dos_leaves(comp, adr)) {
			comp->flgDOS = 0;
			comp->hw->mapMem(comp);
		}
		if (ts_dos_enters(comp, adr)) {
			ts_dos_stall(comp);
			if (!comp->flgDOS) {
				comp->flgDOS = 1;
				comp->hw->mapMem(comp);
			}
		}
	}
	ts_cache_rd(comp, adr, m1);
	return mem_rd_fast(comp->mem, adr);
}

// What tslMRd() does with an M1 at adr, doing it again: nothing, where TR-DOS is
// neither entered nor left and the word is the cache's already (ts_cache_rd). A miss
// writes the tag at any clock and waits at 14 MHz; one in an uncached window writes the
// tag it holds again, which changes nothing but there. The DRAM cycles of a HALT's fetches
// are kept only while a DMA runs (ts_cpu_cycle), and none does; in a drawn frame they are
// the TSU's too (tsu_marks_due). Not while a write's wait may be given back (ts_owed).
static int ts_fetch_quiet(Computer* comp, int adr) {
	if (comp->tsbus.owed) return 0;
	if ((comp->dif->type == DIF_BDI) && (ts_dos_leaves(comp, adr) || ts_dos_enters(comp, adr))) return 0;
	int tag = ts_cache_tag(comp, adr);
	if (!tag) return 1;
	if (comp->tsconf.cache[(adr >> 1) & 0xff] != tag) return 0;
	return ((comp->hwMul != 4) && !tsu_marks_due(comp->vid)) || (comp->tsconf.cacheConf & (1 << ((adr >> 14) & 3)));
}

static void tslRegWr(Computer* comp, int reg, int val);

// zmaps.v: a[11:8] = 4 registers, a[11:9] = 0 CRAM, 1 SFILE, the rest nothing
static inline int ts_fm_part(Computer* comp, int adr) {
	if (!comp->flgMEN || (((adr & 0xf000) >> 12) != comp->regMADR)) return TS_FM_NONE;
	if ((adr & 0xf00) == 0x400) return TS_FM_REGS;
	if ((adr & 0xc00) == 0x000) return (adr & 0x200) ? TS_FM_SFILE : TS_FM_CRAM;
	return TS_FM_NONE;
}

// flag[]/reg[] mean other things on other boards
int ts_fmaps_part(Computer* comp, int adr) {
	if (comp->hw->id != HW_TSLAB) return TS_FM_NONE;
	return ts_fm_part(comp, adr & 0xffff);
}

void tslMWr(Computer* comp, int adr, int val) {
	int part = ts_fm_part(comp, adr);
	if (part == TS_FM_REGS) {
		tslRegWr(comp, adr & 0xff, val);
	} else if (part != TS_FM_NONE) {				// cram, sfile: a word on its odd byte (zmaps.v)
		unsigned char* ptr = (part == TS_FM_SFILE) ? comp->vid->tsconf.sfile : comp->vid->tsconf.cram;
		if (adr & 1) {
			ptr[adr & 0x1fe] = comp->fmLow;
			ptr[adr & 0x1ff] = val & 0xff;
			if (part == TS_FM_CRAM) tslUpdatePalEntry(comp, (adr & 0x1fe) >> 1);
		} else {
			comp->fmLow = val & 0xff;
		}
	}
	ts_cache_wr(comp, adr);
	mem_wr_fast(comp->mem, adr, val);
}

// VDOS takes the INT line away (zint.v): nothing is acknowledged, what is pending waits,
// and the frame pulse stops counting until VDOS is left.
static void ts_hold_frame(Computer* comp) {
	comp->frmHold = comp->vid->intFRAME;
	if (comp->frmHold) vid_set_int_frame(comp->vid, 0);
}

static void ts_set_vdos(Computer* comp, int on) {
	if (comp->flgVDOS == !!on) return;
	comp->flgVDOS = !!on;
	if (on) {
		ts_hold_frame(comp);
	} else {
		ts_dos_stall(comp);
		if (comp->frmHold) {
			vid_set_int_frame(comp->vid, comp->frmHold);
			comp->frmHold = 0;
			comp->cpu->intrq |= Z80_INT;
		}
	}
	tslMapMem(comp);
}

// in

// The disk ports answer in DOS, or anywhere with FDDVirt b7. A virtual drive only turns
// VDOS on from DOS; outside it the drive is just not there (zports.v).
static int ts_disk_open(Computer* comp) {
	return comp->flgBDI || comp->fddOpen;
}

int tsInFF(Computer* comp, int port) {
	int res = -1;
	if (!ts_disk_open(comp)) {
		res = zx_in_float(comp, port);
	} else if (comp->dif->fdc->flp->virt) {
		if (comp->flgBDI) ts_set_vdos(comp, 1);
	} else {
		difIn(comp->dif, port, &res, 1);
	}
	return res;
}

int tsInBDI(Computer* comp, int port) {
	int res = -1;
	if (comp->flgVDOS) {
		ts_set_vdos(comp, 0);
	} else {
		res = tsInFF(comp, port);
	}
	return res;
}

int tsIn57(Computer* comp, int port) {
	int res = sdcRead(comp->sdc);
//	printf("in #57(%.4X) = %.2X\n",port,res);
	return res;
}

// the card is taken as always in and writable (zports.v, as on BaseConf)
int tsIn77(Computer* comp, int port) {
	return 0x00;
}

int tsIn1F(Computer* comp, int port) {
	return comp->fddOpen ? tsInBDI(comp, port) : zx_in_joy(comp, port);
}

// the clock at #BFF7/#DFF7: #xxF7 is shut in DOS but open again in VDOS, where the
// clock needs no #EFF7 (zports.v)
static int ts_cmos_on(Computer* comp) {
	return (!comp->flgBDI || comp->flgVDOS) && ((comp->pEFF7 & 0x80) || comp->flgBDI);
}

int tsInBFF7(Computer* comp, int port) {
	int res = 0xff;
	if (ts_cmos_on(comp)) {
		res = evo_cmos_rd(comp);
	}
	return res;
}

// out

void tsOutBDI(Computer* comp, int port, int val) {
	if (!ts_disk_open(comp)) return;
	if (comp->flgVDOS) {
		ts_set_vdos(comp, 0);
	} else {
		if (comp->dif->fdc->flp->virt) {
			if (comp->flgBDI) ts_set_vdos(comp, 1);
		} else {
			difOut(comp->dif, port, val, 1);
		}
	}
}

void tsOutFF(Computer* comp, int port, int val) {
	if (!ts_disk_open(comp)) return;
	comp->dif->fdc->flp = comp->dif->fdc->flop[val & 3];
	if (comp->dif->fdc->flp->virt) {
		if (comp->flgBDI) ts_set_vdos(comp, 1);
	} else if (comp->flgVDOS) {
		// comp->dif->fdc->fptr = comp->dif->fdc->flop[val & 3];	// out VGSys[1:0]
	} else {
		difOut(comp->dif, port, val, 1);
	}
}

void tsOutFE(Computer* comp, int port, int val) {
	comp->vid->brdcol = ((comp->vid->tsconf.p07af & 0x0f) << 4) | (val & 7);	// PalSel's own bank (video_ports.v)
	comp->vid->nextbrd = comp->vid->brdcol;
	comp->beep->lev = (val & 0x10) ? 1 : 0;
	comp->tape->levRec = (val & 0x08) ? 1 : 0;
}

/*
void tsOutFB(Computer* comp, unsigned short port, unsigned char val) {
	sdrvOut(comp->sdrv, 0xfb, val);
}
*/

void tsOut57(Computer* comp, int port, int val) {
//	printf("out #57(%.4X),%.2X\n",port,val);
	sdcWrite(comp->sdc,val);
}

void tsOut77(Computer* comp, int port, int val) {
	comp->sdc->cs = (val & 2) ? 1 : 0;	// b1: 0 selects the card; b0 is the SPI mode, not power
}

// MemConfig b7..6 (LCK128) says what #7FFD pages: 00 512K, 01 128K, 11 1024K with D5 as a
// page bit instead of LOCK, and 10 picks 128K or 512K by the opcode that wrote it (zports.v)
void tsOut7FFD(Computer* comp, int port, int val) {
	if (comp->p7FFD & 0x20) return;
	int lck = (comp->tsconf.p21af >> 6) & 3;
	int num = val & 7;
	switch (lck) {
		case 0: num |= (val & 0xc0) >> 3; break;
		case 2:				// OUT (n),A is D3: 128K; OUT (C),r is ED 41..79: 512K
			if ((comp->cpu->com ^ (comp->cpu->com >> 1)) & 0x40)
				num |= (val & 0xc0) >> 3;
			break;
		case 3: num |= ((val & 0xc0) >> 3) | (val & 0x20); break;
	}
	// 1024K leaves the lock as it was
	comp->p7FFD = (lck == 3) ? ((val & ~0x20) | (comp->p7FFD & 0x20)) : (val & 0xff);
	comp->flgROM = (val & 0x10) ? 1 : 0;
	memSetBank(comp->mem,0xc0,MEM_RAM,num, MEM_16K,NULL,NULL,NULL);
	comp->vid->vidPage = (val & 8) ? 7 : 5;	// at once, over whatever waits
	comp->vid->tsconf.lat.mask &= ~TSL_LAT_VPAGE;
	tslMapMem(comp);
}

void tsOutBFF7(Computer* comp, int port, int val) {
	if (ts_cmos_on(comp))
		evo_cmos_wr(comp, val);
}

void tsOutDFF7(Computer* comp, int port, int val) {
	if (ts_cmos_on(comp))
		evo_cmos_adr(comp, val);
}

void tsOutEFF7(Computer* comp, int port, int val) {
	if (!comp->flgBDI)
		comp->pEFF7 = val & 0xff;
}

// xxaf

int tsIn00AF(Computer* comp, int port) {
	int res = comp->tsconf.pwr_up ? 0x40 : 0x00;	// b6: PWR_UP (1st run)
	comp->tsconf.pwr_up = 0;
	res |= 3;						// 11 : 5bit VDAC
	return res;
}

// the registers video_ports.v latches at the line start wait in tsconf.lat until then
#define TS_LAT(fld, bit, v) {comp->vid->tsconf.lat.fld = (v); comp->vid->tsconf.lat.mask |= (bit);}

void tsOut00AF(Computer* comp, int port, int val) TS_LAT(vconf, TSL_LAT_VCONF, val & 0xff)
void tsOut01AF(Computer* comp, int port, int val) TS_LAT(vpage, TSL_LAT_VPAGE, val & 0xff)
void tsOut02AF(Computer* comp, int port, int val) TS_LAT(gxl, TSL_LAT_GXL, val & 0xff)
void tsOut03AF(Computer* comp, int port, int val) TS_LAT(gxh, TSL_LAT_GXH, val & 1)

void tsOut04AF(Computer* comp, int port, int val) TS_LAT(gyl, TSL_LAT_GYL, val & 0xff)
void tsOut05AF(Computer* comp, int port, int val) TS_LAT(gyh, TSL_LAT_GYH, val & 1)

void tsOut06AF(Computer* comp, int port, int val) {comp->vid->tsconf.tconfig = val & 0xff;}
void tsOut07AF(Computer* comp, int port, int val) TS_LAT(palsel, TSL_LAT_PAL, val & 0xff)
void tsOut0FAF(Computer* comp, int port, int val) {comp->vid->nextbrd = val & 0xff;}

void tsOut10AF(Computer* comp, int port, int val) {
	comp->tsconf.Page0 = val & 0xff;
	tslMapMem(comp);
}

void tsOut11AF(Computer* comp, int port, int val) {memSetBank(comp->mem,0x40,MEM_RAM,val, MEM_16K,NULL,NULL,NULL);}
void tsOut12AF(Computer* comp, int port, int val) {memSetBank(comp->mem,0x80,MEM_RAM,val, MEM_16K,NULL,NULL,NULL);}
void tsOut13AF(Computer* comp, int port, int val) {memSetBank(comp->mem,0xc0,MEM_RAM,val, MEM_16K,NULL,NULL,NULL);}

int tsIn12AF(Computer* comp, int port) {return comp->mem->map[0x80].num >> 6;}
int tsIn13AF(Computer* comp, int port) {return comp->mem->map[0xc0].num >> 6;}

void tsOut15AF(Computer* comp, int port, int val) {
	comp->flgMEN = !!(val & 0x10);		// FM_EN
	comp->regMADR = val & 0x0f;
}

void tsOut16AF(Computer* comp, int port, int val) {comp->vid->tsconf.TMPage = val & 0xff;}
void tsOut17AF(Computer* comp, int port, int val) TS_LAT(t0g, TSL_LAT_T0G, val & 0xf8)
void tsOut18AF(Computer* comp, int port, int val) TS_LAT(t1g, TSL_LAT_T1G, val & 0xf8)
void tsOut19AF(Computer* comp, int port, int val) {comp->vid->tsconf.SGPage = val & 0xf8;}

void tsOut2BAF(Computer* comp, int port, int val) {comp->tsconf.cacheConf = val & 0x0f;}

static void ts_dma_now(Computer* comp, int clk);

// The cpu's clock is another: what was counted in its ticks is of no use. For whoever changes
// it, not inside compSetTurbo() and compSetHwTurbo(): a .szx and a netplay STATE set the clock
// by them too, after the counts made at it are in
void ts_bus_anew(Computer* comp) {
	comp->tsbus.half = 0;
	comp->tsbus.par = 0;
	comp->tsbus.owed = 0;
	comp->tsbus.nask = 0;
	comp->tsbus.dma.done = 0;
}

void tsOut20AF(Computer* comp, int port, int val) {
	comp->tsconf.cacheConf = (val & 4) ? 0x0f : 0x00;	// SysConfig b2 sets every window at once
	int mul = (val & 2) ? 4 : (val & 1) ? 2 : 1;
	if (mul != comp->hwMul) {
		if (comp->tsconf.dma.act) ts_dma_now(comp, ts_clk(comp, 0));
		ts_bus_anew(comp);
	}
	switch (val & 3) {
		case 0: compSetHwTurboLocked(comp, 1); break;
		case 1: compSetHwTurboLocked(comp, 2); break;
		case 2: compSetHwTurboLocked(comp, 4); break;	// normal
		case 3: compSetHwTurboLocked(comp, 4); break;	// overclock
	}
}

void tsOut21AF(Computer* comp, int port, int val) {
	comp->tsconf.p21af = val & 0xff;
	comp->p7FFD &= ~0x10;
	if (val & 1) comp->p7FFD |= 0x10;
	comp->flgROM = val & 1;
	tslMapMem(comp);
}

void tsOut22AF(Computer* comp, int port, int val) {
	// counted in dots from the start of the blanking, as ray.xb is (video_sync.v)
	comp->vid->tsconf.hsint = (val << 1);
	vid_set_int_pos(comp->vid, comp->vid->tsconf.hsint, comp->vid->intp.y);
}

void tsOut23AF(Computer* comp, int port, int val) {
	comp->vid->tsconf.ilinl = val & 0xff;
	vid_set_int_pos(comp->vid, comp->vid->intp.x, comp->vid->tsconf.intLine);
}

void tsOut24AF(Computer* comp, int port, int val) {
	comp->vid->tsconf.ilinh = val & 1;		// VSINT is 9 bits
	comp->vid->tsconf.intInc = (val >> 4) & 0x0f;
	vid_set_int_pos(comp->vid, comp->vid->intp.x, comp->vid->tsconf.intLine);
}

void tsOut26AF(Computer* comp, int port, int val) {
	comp->dmaLen = val & 0xff;
}

// DMAStatus, as it is when the cpu takes the byte: in the middle of T3, 7 half ticks on. Less
// a dot: the arbiter gives a dot's end away, the cycle is the next dot (arbiter.v curr_cycle)
// and dma_act falls with it (dma.v n_ctr)
int tsIn27AF(Computer* comp, int port) {
	if (!comp->tsconf.dma.act) return 0x00;
	ts_dma_now(comp, ts_clk(comp, 7) - 4);
	return comp->tsconf.dma.act ? 0x80 : 0x00;
}

// DMA as dma.v runs it. Addresses count 16-bit words over 21 bits, so 4 MB wraps round.
// With S_ALGN/D_ALGN an address wraps inside its 256/512 byte block during a burst, and
// each burst starts one block further on. The transfer is done at once.


static void ts_dma_adr_init(tsDmaAdr* a, xreg32* r, int algn, int asz) {
	int w = ((r->ih << 13) | ((r->w & 0x3ffe) >> 1)) & 0x1fffff;
	a->mask = algn ? (asz ? 0xff : 0x7f) : 0;
	a->base = w & ~a->mask;
	a->low = w & a->mask;
	a->pos = 0;
}

static int ts_dma_adr(tsDmaAdr* a) {
	return a->mask ? ((a->base | ((a->low + a->pos) & a->mask)) & 0x1fffff) : ((a->base + a->pos) & 0x1fffff);
}

static void ts_dma_burst_end(tsDmaAdr* a) {
	if (a->mask) {
		a->base += a->mask + 1;
		a->pos = 0;
	}
}

static void ts_dma_adr_store(tsDmaAdr* a, xreg32* r) {
	int w = ts_dma_adr(a);
	r->ih = (w >> 13) & 0xff;
	r->w = (w << 1) & 0x3ffe;
}

// The address registers are the addresses the transfer works on (dma.v): a program may set
// the next one up while a transfer still runs, and that transfer carries on from there.
static void ts_dma_set(Computer* comp, xreg32* r, tsDmaAdr* a, int byte, int val) {
	if (comp->tsconf.dma.act) ts_dma_adr_store(a, r);
	switch (byte) {
		case 0: r->l = val & 0xff; break;
		case 1: r->h = val & 0xff; break;
		default: r->ih = val & 0xff; break;
	}
	if (comp->tsconf.dma.act) ts_dma_adr_init(a, r, a->mask, comp->tsconf.dma.asz);
}

void tsOut1AAF(Computer* comp, int port, int val) {ts_dma_set(comp, &comp->dmaSrc, &comp->tsconf.dma.s, 0, val);}
void tsOut1BAF(Computer* comp, int port, int val) {ts_dma_set(comp, &comp->dmaSrc, &comp->tsconf.dma.s, 1, val);}
void tsOut1CAF(Computer* comp, int port, int val) {ts_dma_set(comp, &comp->dmaSrc, &comp->tsconf.dma.s, 2, val);}
void tsOut1DAF(Computer* comp, int port, int val) {ts_dma_set(comp, &comp->dmaDst, &comp->tsconf.dma.d, 0, val);}
void tsOut1EAF(Computer* comp, int port, int val) {ts_dma_set(comp, &comp->dmaDst, &comp->tsconf.dma.d, 1, val);}
void tsOut1FAF(Computer* comp, int port, int val) {ts_dma_set(comp, &comp->dmaDst, &comp->tsconf.dma.d, 2, val);}

static int ts_dma_rd(Computer* comp, int w) {
	unsigned char* p = comp->mem->ramData + (w << 1);
	return p[0] | (p[1] << 8);
}

static void ts_dma_wr(Computer* comp, int w, int val) {
	unsigned char* p = comp->mem->ramData + (w << 1);
	p[0] = val & 0xff;
	p[1] = (val >> 8) & 0xff;
}

// blitter: a source pixel that is not 0 goes over the destination (BLT1), or the two
// are added, saturating when D6 asks (BLT2); pixels are bytes with A_SZ, nibbles without
static int ts_blit(int src, int dst, int add, int sat, int asz) {
	int res = 0;
	int bits = asz ? 8 : 4;
	int m = (1 << bits) - 1;
	for (int sh = 0; sh < 16; sh += bits) {
		int s = (src >> sh) & m;
		int d = (dst >> sh) & m;
		int v;
		if (add) {
			v = s + d;
			if (v > m) v = sat ? m : (v & m);
		} else {
			v = s ? s : d;
		}
		res |= v << sh;
	}
	return res;
}

// The transfer runs on the DRAM cycles nobody else wants (arbiter.v: video, cpu, tiles and
// sprites come first), and on the device's own time for SPI and IDE: DRAM cycles a word takes,
// and dots the device takes, per W/R:DDEV
// W/R:DDEV that exist: ram, spi, ide, fill, add-blit, blit, and back, cram, sfile
#define TS_DMA_DEVS	0x3e5e
static const unsigned char tsDmaDram[16] = {0,2,1,1,1,0,3,0, 0,3,1,1,1,1,0,0};
static const unsigned char tsDmaDots[16] = {0,0,8,2,0,0,0,0, 0,0,8,2,0,0,0,0};

static void ts_dma_word(Computer* comp) {
	int dev = comp->tsconf.dma.dev;
	tsDmaAdr* s = &comp->tsconf.dma.s;
	tsDmaAdr* d = &comp->tsconf.dma.d;
	int data, w;
	switch (dev) {
		case 0x1:
			ts_dma_wr(comp, ts_dma_adr(d), ts_dma_rd(comp, ts_dma_adr(s)));
			break;
		case 0x9:
		case 0x6:
			w = ts_dma_adr(d);
			ts_dma_wr(comp, w, ts_blit(ts_dma_rd(comp, ts_dma_adr(s)), ts_dma_rd(comp, w), dev == 0x6, comp->tsconf.dma.sat, comp->tsconf.dma.asz));
			break;
		case 0x2:
			data = sdcRead(comp->sdc) & 0xff;
			data |= (sdcRead(comp->sdc) & 0xff) << 8;
			ts_dma_wr(comp, ts_dma_adr(d), data);
			break;
		case 0xa:
			data = ts_dma_rd(comp, ts_dma_adr(s));
			sdcWrite(comp->sdc, data & 0xff);
			sdcWrite(comp->sdc, (data >> 8) & 0xff);
			break;
		case 0x3:
			ts_dma_wr(comp, ts_dma_adr(d), ataRd(comp->ide->curDev, HDD_DATA));
			break;
		case 0xb:
			ataWr(comp->ide->curDev, HDD_DATA, ts_dma_rd(comp, ts_dma_adr(s)));
			break;
		case 0x4:
			ts_dma_wr(comp, ts_dma_adr(d), comp->tsconf.dma.data);
			break;
		case 0xc:
		case 0xd: {
			unsigned char* p = (dev == 0xc) ? comp->vid->tsconf.cram : comp->vid->tsconf.sfile;
			data = ts_dma_rd(comp, ts_dma_adr(s));
			w = (ts_dma_adr(d) & 0xff) << 1;
			p[w] = data & 0xff;
			p[w + 1] = (data >> 8) & 0xff;
			if (dev == 0xc) tslUpdatePalEntry(comp, w >> 1);
			break;
		}
	}
	// both addresses step on every word, whatever the device; a fill read its one
	if (dev != 0x4) s->pos++;
	d->pos++;
	if (++comp->tsconf.dma.word >= comp->tsconf.dma.len) {
		comp->tsconf.dma.word = 0;
		comp->tsconf.dma.len = comp->dmaLen + 1;	// DMALen is read again for every burst
		comp->tsconf.dma.bursts--;
		if (dev != 0x4) ts_dma_burst_end(s);
		ts_dma_burst_end(d);
	}
}

// the byte address a DMA source or destination register pair is set to: page, word in it
static int ts_dma_reg_adr(const xreg32* r) {
	return (r->ih << 14) | (r->w & 0x3ffe);
}

// the transfer running now in the debugger's list, NULL when none is
static tsDmaRec* ts_dma_rec_running(Computer* comp) {
	if (!comp->tsconf.dmalog.count) return NULL;
	tsDmaRec* r = &comp->tsconf.dmalog.rec[(comp->tsconf.dmalog.count - 1) % TS_DMALOG];
	return (r->dur < 0) ? r : NULL;
}

static void ts_dma_rec_end(Computer* comp, long long now, int cut) {
	tsDmaRec* r = ts_dma_rec_running(comp);
	if (!r) return;
	r->dur = (int)(now - r->start);
	r->cut = cut;
}

static void ts_dma_rec_start(Computer* comp, int val) {
	long long now = comp->tickTotal + comp->cpu->t;
	ts_dma_rec_end(comp, now, 1);
	tsDmaRec* r = &comp->tsconf.dmalog.rec[comp->tsconf.dmalog.count % TS_DMALOG];
	comp->tsconf.dmalog.count++;
	r->fcnt = comp->vid->fcnt;
	vid_settle(comp->vid);
	r->line = comp->vid->ray.y;
	r->dot = comp->vid->ray.x;
	r->ctrl = val & 0xff;
	r->src = ts_dma_reg_adr(&comp->dmaSrc);
	r->dst = ts_dma_reg_adr(&comp->dmaDst);
	r->len = comp->dmaLen + 1;
	r->num = comp->dmaCnt + 1;
	r->start = now;
	r->dur = -1;
	r->cut = 0;
}

static void ts_dma_end(Computer* comp) {
	ts_dma_rec_end(comp, comp->tickTotal, 0);	// synced after the instruction: T of its end
	comp->tsconf.dma.act = 0;
	ts_dma_adr_store(&comp->tsconf.dma.s, &comp->dmaSrc);
	ts_dma_adr_store(&comp->tsconf.dma.d, &comp->dmaDst);
	if (comp->vid->inten & 4) {
		comp->vid->intDMA = 1;
		comp->hw->irq(comp, IRQ_DMA);
	}
}

// n dots gone by with f of their DRAM cycles free: the tiles and sprites first, then the DMA
static inline void ts_bus_give(Computer* comp, int n, int f) {
	struct tsDma* m = &comp->tsconf.dma;
	int k = (comp->tsbus.dma.tsu < f) ? comp->tsbus.dma.tsu : f;
	comp->tsbus.dma.tsu -= k;
	if (!m->act) return;
	int devc = tsDmaDots[m->dev];
	comp->tsbus.dma.cyc += f - k;
	m->time += n;
	while ((comp->tsbus.dma.cyc >= comp->tsbus.dma.need) && (m->time >= devc)) {
		comp->tsbus.dma.cyc -= comp->tsbus.dma.need;
		comp->tsbus.dma.need = tsDmaDram[m->dev];
		m->time -= devc;
		ts_dma_word(comp);
		if (m->bursts <= 0) {
			ts_dma_end(comp);
			return;
		}
	}
	// what nobody took is not banked for later: DRAM cycles pass whether used or not
	if (comp->tsbus.dma.cyc > comp->tsbus.dma.need) comp->tsbus.dma.cyc = comp->tsbus.dma.need;
	if (m->time > devc) m->time = devc;
}

// The dot the cpu's cycle i was asked at, from the dot org. off: the frame's clock less
// ts_clk_cnt()
static inline int ts_ask_dot(Computer* comp, int i, unsigned off, int org) {
	return ((int)(comp->tsbus.ask[i & (TS_ASKS - 1)] + off) >> 2) - org;
}

// ...and of the first one not served
static inline int ts_ask_next(Computer* comp, unsigned off, int org) {
	return (comp->tsbus.dma.done != comp->tsbus.nask) ? ts_ask_dot(comp, comp->tsbus.dma.done, off, org) : INT_MAX;
}

// The DRAM cycles of the dots up to the clock clk given away (arbiter.v), whole stretches at
// once: a dot at a time only in a block of the bitmap's the cpu asks in
static void ts_dma_to(Computer* comp, int clk, unsigned off) {
	Video* vid = comp->vid;
	int full = vid->full.x * vid->full.y;
	int n = ts_clk_dot(comp, clk) - comp->tsbus.dma.at;
	if (n < -full / 2) n += full;
	else if (n > full / 2) n -= full;
	if (n <= 0) return;				// an IN has taken it further
	int x = comp->tsbus.dma.at % vid->full.x;
	int y = comp->tsbus.dma.at / vid->full.x;
	int gone = 0;
	int org = (clk >> 2) - n;
	if (comp->tsbus.dma.done < comp->tsbus.nask - TS_ASKS) comp->tsbus.dma.done = comp->tsbus.nask - TS_ASKS;
	int next = ts_ask_next(comp, off, org);
	while (gone < n) {
		int len = n - gone;
		int fr = 0;
		int ask = (next == INT_MAX) ? len : next - gone;
		int got = 0;				// the cpu has its cycle
		if (x == vid->tsbus.tsBeg) comp->tsbus.dma.tsu = vid->tsbus.tsu[y & 1];
		else if ((x < vid->tsbus.tsBeg) && (len > vid->tsbus.tsBeg - x)) len = vid->tsbus.tsBeg - x;
		if (!comp->tsbus.dma.blk) {
			int mode, m;
			int in = ts_bmp_win(vid, x, y, &mode, &m);
			if (len > m) len = m;
			if (ask < len) len = (ask > 0) ? ask : 0;
			if (in < 0) {
				fr = len;
				if (!len) {
					len = 1;
					got = 1;
				}
			} else if (len >= tsuBlk[mode]) {
				int k = len / tsuBlk[mode];
				len = k * tsuBlk[mode];
				fr = len - k * tsuBlkNeed[mode];
			} else {
				comp->tsbus.dma.blk = tsuBlk[mode];
				comp->tsbus.dma.vid = tsuBlkNeed[mode];
			}
		}
		if (comp->tsbus.dma.blk) {
			len = 1;
			if (comp->tsbus.dma.vid && ((comp->tsbus.dma.vid == comp->tsbus.dma.blk) || (ask > 0))) comp->tsbus.dma.vid--;
			else if (ask <= 0) got = 1;
			else fr = 1;
			comp->tsbus.dma.blk--;
		}
		if (got) {
			comp->tsbus.dma.done++;
			next = ts_ask_next(comp, off, org);
		}
		ts_bus_give(comp, len, fr);
		gone += len;
		x += len;
		if (x >= vid->full.x) {
			x = 0;
			if (++y >= vid->full.y) y = 0;
		}
	}
	comp->tsbus.dma.at = y * vid->full.x + x;
}

// the DMA up to clk inside an instruction, whose end ts_dma_end() took the T count for
static void ts_dma_now(Computer* comp, int clk) {
	ts_dma_to(comp, clk, ts_clk_off(comp));
	if (!comp->tsconf.dma.act)
		comp->tsconf.dmalog.rec[(comp->tsconf.dmalog.count - 1) % TS_DMALOG].dur += comp->cpu->t;
}

// The DRAM is followed from here on, for a transfer that asks for it first at clk: from two
// line starts back, for the bitmap's block and the tiles and sprites to stand as they do
// after what the cpu had
static void ts_bus_start(Computer* comp, int clk, unsigned off) {
	Video* vid = comp->vid;
	int dot = ts_clk_dot(comp, clk);
	int act = comp->tsconf.dma.act;
	comp->tsconf.dma.act = 0;
	memset(&comp->tsbus.dma, 0, sizeof(comp->tsbus.dma));
	comp->tsbus.dma.at = dot - dot % vid->full.x - vid->full.x;
	if (comp->tsbus.dma.at < 0) comp->tsbus.dma.at += vid->full.x * vid->full.y;
	int n = dot - comp->tsbus.dma.at;
	if (n < 0) n += vid->full.x * vid->full.y;
	int i = (comp->tsbus.nask > TS_ASKS) ? comp->tsbus.nask - TS_ASKS : 0;
	for (; i < comp->tsbus.nask; i++) {		// the older ones are of no use
		int d = ts_ask_dot(comp, i, off, (clk >> 2) - n);
		if ((d >= 0) && (d <= n)) break;
	}
	comp->tsbus.dma.done = i;
	ts_dma_to(comp, clk, off);
	comp->tsbus.dma.need = tsDmaDram[comp->tsconf.dma.dev];
	comp->tsconf.dma.act = act;
}

static inline int ts_ray_dot_clk(Computer* comp) {
	Video* vid = comp->vid;
	return (vid->ray.y * vid->full.x + vid->ray.x + vid_lazy_dots(vid)) << 2;
}

// A transfer in progress: a device it runs and counts as the ports set them (DMALen, DMANum
// + 1), or none - a start sets them all again; its banked time what a run leaves
void ts_dma_snap_check(Computer* comp) {
	struct tsDma* d = &comp->tsconf.dma;
	if (d->act && ((d->dev > 15) || !((TS_DMA_DEVS >> d->dev) & 1) || (d->len < 1) || (d->len > 0xff + 1)
			|| (d->bursts < 0) || (d->bursts > 0xff + 1) || (d->word < 0) || (d->word >= d->len)))
		d->act = 0;
	d->free = 0;					// these three kept for the size, an older .szx has them
	d->frac = 0;
	comp->tsconf.cpuDram = 0;
	if (d->act && ((d->time < 0) || (d->time > tsDmaDots[d->dev]))) d->time = 0;
}

// ...and where it stands among the DRAM's cycles, once the ray is where the file has it. An
// older .szx has none of it: writes do not wait until the next line, the DMA goes on from the
// ray. A file with no ray (0) leaves nothing to count from
void ts_bus_snap_check(Computer* comp, int ray) {
	struct tsDma* d = &comp->tsconf.dma;
	Video* vid = comp->vid;
	vid->tsconf.dramLoad = 0;			// kept for the size
	if (!ray) {
		memset(&comp->tsbus, 0, sizeof(comp->tsbus));
		memset(&vid->tsbus, 0, sizeof(vid->tsbus));
		d->act = 0;
		return;
	}
	int bad = (vid->tsbus.y < 0) || (vid->tsbus.y >= vid->full.y) || (vid->tsbus.tsBeg < 0) || (vid->tsbus.tsBeg >= vid->full.x);
	for (int i = 0; i < 2; i++)
		bad |= (vid->tsbus.beg[i] < -vid->full.x) || (vid->tsbus.beg[i] > vid->full.x) || (vid->tsbus.end[i] < 0)
			|| (vid->tsbus.end[i] > vid->full.x * 2) || (vid->tsbus.tsu[i] < 0) || (vid->tsbus.tsu[i] > 0x10000)
			|| (vid->tsbus.mode[i] < 0) || (vid->tsbus.mode[i] > 3);
	if (bad) memset(&vid->tsbus, 0, sizeof(vid->tsbus));
	comp->tsbus.half &= 1;
	if ((comp->tsbus.par < 0) || (comp->tsbus.par > 2)) comp->tsbus.par = 0;
	if ((comp->tsbus.nask < 0) || (comp->tsbus.nask >= 2 * TS_ASKS)) comp->tsbus.nask = 0;
	if (!d->act) return;
	bad = (comp->tsbus.dma.at < 0) || (comp->tsbus.dma.at >= vid->full.x * vid->full.y) || (comp->tsbus.dma.blk < 0) || (comp->tsbus.dma.blk > 8)
		|| (comp->tsbus.dma.vid < 0) || (comp->tsbus.dma.vid > 8) || (comp->tsbus.dma.tsu < 0) || (comp->tsbus.dma.tsu > 0x10000)
		|| (comp->tsbus.dma.need < 1) || (comp->tsbus.dma.need > 4) || (comp->tsbus.dma.cyc < 0) || (comp->tsbus.dma.cyc > comp->tsbus.dma.need)
		|| (comp->tsbus.dma.done < 0) || (comp->tsbus.dma.done > comp->tsbus.nask);
	if (bad) ts_bus_start(comp, ts_ray_dot_clk(comp), ts_ray_off(comp));	// an older file: need is 0
}

void ts_sync(Computer* comp, int ns) {
	zx_sync_in(comp, ns);
	if (comp->zifi->on && zifi_irq_live(comp->zifi, comp->vid->inten)) zifi_step(comp);
	if (comp->tsconf.dma.act)
		ts_dma_to(comp, ts_ray_dot_clk(comp), (comp->tsbus.dma.done < comp->tsbus.nask) ? ts_ray_off(comp) : 0);
}

// DMACtrl: a write starts the transfer, again if one is running (dma.v). The pins are latched
// h half ticks past cpu->t, dma_act is up a clock later (zsignals.v iorq_s, mreq_s)
static void ts_dma_ctrl(Computer* comp, int val, int h) {
	int asz = (val & 0x08) ? 1 : 0;
	int dev = ((val & 0x80) >> 4) | (val & 0x07);
	if (!((TS_DMA_DEVS >> dev) & 1)) {
		xlog(XLG_HW, XLL_DEBUG, "0x27AF: unsupported src-dst: %.2X", val & 0x87);
		return;
	}
	ts_dma_rec_start(comp, val);
	comp->tsconf.dma.dev = dev;
	comp->tsconf.dma.asz = asz;
	comp->tsconf.dma.sat = (val & 0x40) ? 1 : 0;
	comp->tsconf.dma.len = comp->dmaLen + 1;
	comp->tsconf.dma.bursts = comp->dmaCnt + 1;
	comp->tsconf.dma.word = 0;
	comp->tsconf.dma.time = 0;
	ts_dma_adr_init(&comp->tsconf.dma.s, &comp->dmaSrc, val & 0x20, asz);
	ts_dma_adr_init(&comp->tsconf.dma.d, &comp->dmaDst, val & 0x10, asz);
	if (dev == 0x4) {			// fill: one word read, then written all over
		comp->tsconf.dma.data = ts_dma_rd(comp, ts_dma_adr(&comp->tsconf.dma.s));
		comp->tsconf.dma.s.pos++;
	}
	ts_bus_start(comp, ts_clk(comp, h) + 1, ts_clk_off(comp));
	if (dev == 0x4) comp->tsbus.dma.need++;	// ...which takes a DRAM cycle too
	comp->tsconf.dma.act = 1;
}

// IORQ falls in T2 and is latched at the start of Tw; cpu->t is before T1
void tsOut27AF(Computer* comp, int port, int val) {ts_dma_ctrl(comp, val, 4);}

void tsOut28AF(Computer* comp, int port, int val) {
	comp->dmaCnt = val & 0xff;
}

void tsOut29AF(Computer* comp, int port, int val) {
	// comp->tsconf.FDDVirt = val;
	comp->dif->fdc->flop[0]->virt = (val & 0x01) ? 1 : 0;
	comp->dif->fdc->flop[1]->virt = (val & 0x02) ? 1 : 0;
	comp->dif->fdc->flop[2]->virt = (val & 0x04) ? 1 : 0;
	comp->dif->fdc->flop[3]->virt = (val & 0x08) ? 1 : 0;
	comp->fddOpen = (val & 0x80) ? 1 : 0;
}

void tsOut2AAF(Computer* comp, int port, int val) {
	comp->vid->inten = val & 0xff;
	// masking a source drops what it already has pending, the ack latch included: a stale
	// flgLINT/flgDINT makes the next ack hand over the vector of an interrupt just masked
	if (~val & 1) vid_set_int_frame(comp->vid, 0);
	if (~val & 2) {
		comp->vid->intLINE = 0;
		comp->flgLINT = 0;
	}
	if (~val & 4) {
		comp->vid->intDMA = 0;
		comp->flgDINT = 0;
	}
	if (~val & 8) comp->flgWINT = 0;
}

// #xxEF, the AVR's ports (zifi.c): WAIT until it answers over SPI (zwait.v), the frame INT's count standing meanwhile (zint.v)
static int tsAvrWait = 0;	// in that WAIT now...
static int tsAvrInt = 0;	// ...and the frame INT began in it

static int ts_int_dots(Computer* comp) {	// the frame pulse: 32 CPU clocks at whatever speed (zint.v)
	return (int)((32 * comp->nsPerTickFixed + comp->vid->nsPerDotFixed - 1) / comp->vid->nsPerDotFixed);
}

static int ts_avr_reg(Computer* comp, int port) {
	Video* vid = comp->vid;
	int w = (int)(((long long)zifi_wait_ns() * NS_FIXED_ONE + comp->nsPerTickFixed / 2) / comp->nsPerTickFixed);
	vid_settle(vid);
	int left = vid->intFRAME;
	int len = vid->intlen;
	int base = res4;
	tsAvrWait = 1;
	tsAvrInt = 0;
	comp->cpu->t += w;
	comp_vid_to_lazy(comp, base + w);
	vid_settle(vid);
	tsAvrWait = 0;
	if (!comp->flgVDOS && !comp->rzx.play && (tsAvrInt || (left > 0))) {	// a recording's INTs are its own
		vid_set_int_frame(vid, tsAvrInt ? ts_int_dots(comp) : left);
		if (!tsAvrInt) vid->intlen = len;
		comp->cpu->intrq |= Z80_INT;
	}
	// five bits of the address reach the AVR (slavespi.v): the data register, #C0 + the low nibble, the 16550
	int hi = (port >> 8) & 0xff;
	if ((hi < 0xc0) || ((hi & 0xf8) == 0xf0)) return 0x00;
	return (hi < 0xf0) ? (0xc0 | (hi & 0x0f)) : hi;
}

int tsInEF(Computer* comp, int port) {
	if (!comp->zifi->on) return zx_in_float(comp, port);
	return zifi_rd(comp, ts_avr_reg(comp, port));
}

void tsOutEF(Computer* comp, int port, int val) {
	if (comp->zifi->on) zifi_wr(comp, ts_avr_reg(comp, port), val);
}

void tsOut40AF(Computer* comp, int port, int val) TS_LAT(t0xl, TSL_LAT_T0XL, val & 0xff)
void tsOut41AF(Computer* comp, int port, int val) TS_LAT(t0xh, TSL_LAT_T0XH, val & 1)
void tsOut42AF(Computer* comp, int port, int val) {comp->vid->tsconf.t0yl = val & 0xff;}
void tsOut43AF(Computer* comp, int port, int val) {comp->vid->tsconf.t0yh = val & 1;}
void tsOut44AF(Computer* comp, int port, int val) TS_LAT(t1xl, TSL_LAT_T1XL, val & 0xff)
void tsOut45AF(Computer* comp, int port, int val) TS_LAT(t1xh, TSL_LAT_T1XH, val & 1)
void tsOut46AF(Computer* comp, int port, int val) {comp->vid->tsconf.t1yl = val & 0xff;}
void tsOut47AF(Computer* comp, int port, int val) {comp->vid->tsconf.t1yh = val & 1;}

// catch

static xPort tsPortMap[] = {
	// xxaf
	{0xffff,0x00af,2,2,2,tsIn00AF,	tsOut00AF},
	{0xffff,0x01af,2,2,2,NULL,	tsOut01AF},
	{0xffff,0x02af,2,2,2,NULL,	tsOut02AF},
	{0xffff,0x03af,2,2,2,NULL,	tsOut03AF},
	{0xffff,0x04af,2,2,2,NULL,	tsOut04AF},
	{0xffff,0x05af,2,2,2,NULL,	tsOut05AF},
	{0xffff,0x06af,2,2,2,NULL,	tsOut06AF},
	{0xffff,0x07af,2,2,2,NULL,	tsOut07AF},
	{0xffff,0x0faf,2,2,2,NULL,	tsOut0FAF},

	{0xffff,0x10af,2,2,2,NULL,	tsOut10AF},
	{0xffff,0x11af,2,2,2,NULL,	tsOut11AF},
	{0xffff,0x12af,2,2,2,tsIn12AF,	tsOut12AF},
	{0xffff,0x13af,2,2,2,tsIn13AF,	tsOut13AF},

	{0xffff,0x15af,2,2,2,NULL,	tsOut15AF},
	{0xffff,0x16af,2,2,2,NULL,	tsOut16AF},
	{0xffff,0x17af,2,2,2,NULL,	tsOut17AF},
	{0xffff,0x18af,2,2,2,NULL,	tsOut18AF},
	{0xffff,0x19af,2,2,2,NULL,	tsOut19AF},

	{0xffff,0x1aaf,2,2,2,NULL,	tsOut1AAF},
	{0xffff,0x1baf,2,2,2,NULL,	tsOut1BAF},
	{0xffff,0x1caf,2,2,2,NULL,	tsOut1CAF},
	{0xffff,0x1daf,2,2,2,NULL,	tsOut1DAF},
	{0xffff,0x1eaf,2,2,2,NULL,	tsOut1EAF},
	{0xffff,0x1faf,2,2,2,NULL,	tsOut1FAF},

	{0xffff,0x20af,2,2,2,NULL,	tsOut20AF},
	{0xffff,0x21af,2,2,2,NULL,	tsOut21AF},
	{0xffff,0x22af,2,2,2,NULL,	tsOut22AF},
	{0xffff,0x23af,2,2,2,NULL,	tsOut23AF},
	{0xffff,0x24af,2,2,2,NULL,	tsOut24AF},
	// {0xffff,0x25af,2,2,2,NULL,	NULL},		// INTVECT (obsolete)

	{0xffff,0x26af,2,2,2,NULL,	tsOut26AF},
	{0xffff,0x27af,2,2,2,tsIn27AF,	tsOut27AF},

	{0xffff,0x28af,2,2,2,NULL,	tsOut28AF},
	{0xffff,0x29af,2,2,2,NULL,	tsOut29AF},
	{0xffff,0x2aaf,2,2,2,NULL,	tsOut2AAF},
	{0xffff,0x2baf,2,2,2,NULL,	tsOut2BAF},	// cache config

	{0xffff,0x40af,2,2,2,NULL,	tsOut40AF},
	{0xffff,0x41af,2,2,2,NULL,	tsOut41AF},
	{0xffff,0x42af,2,2,2,NULL,	tsOut42AF},
	{0xffff,0x43af,2,2,2,NULL,	tsOut43AF},
	{0xffff,0x44af,2,2,2,NULL,	tsOut44AF},
	{0xffff,0x45af,2,2,2,NULL,	tsOut45AF},
	{0xffff,0x46af,2,2,2,NULL,	tsOut46AF},
	{0xffff,0x47af,2,2,2,NULL,	tsOut47AF},
	// dos or not: only the joystick gives way to the disk; #xxF7 sorts itself out
	{0x00f7,0x00fe,2,2,2,xInFE,	tsOutFE},	// fe
	{0x00ff,0x0057,2,2,2,tsIn57,	tsOut57},	// 57
	{0x00ff,0x0077,2,2,2,tsIn77,	tsOut77},	// 77
	{0x00ff,0x00ef,2,2,2,tsInEF,	tsOutEF},	// ef: the AVR, with ZiFi fitted
	{0x00ff,0x001f,0,2,2,tsIn1F,	NULL},
//	{0x00ff,0x00fb,0,2,2,NULL,	tsOutFB},	// fb
	{0x10ff,0xeff7,2,2,2,NULL,	tsOutEFF7},	// eff7
	{0x20ff,0xdff7,2,2,2,NULL,	tsOutDFF7},	// dff7
	{0x40ff,0xbff7,2,2,2,tsInBFF7,	tsOutBFF7},	// bff7
	{0x80ff,0x7ffd,2,2,2,NULL,	tsOut7FFD},	// 7ffd
	{0xc0ff,0xbffd,2,2,2,NULL,	xOutBFFD},	// bffd
	{0xc0ff,0xfffd,2,2,2,xInFFFD,	xOutFFFD},	// fffd
	{0xffff,0xfadf,2,2,2,xInFADF,	NULL},		// fadf
	{0xffff,0xfbdf,2,2,2,xInFBDF,	NULL},		// fbdf
	{0xffff,0xffdf,2,2,2,xInFFDF,	NULL},		// ffdf
	// the disk: in DOS, or with FDDVirt b7
	{0x009f,0x001f,2,2,2,tsInBDI,	tsOutBDI},	// 1f,3f,5f,7f
	{0x00ff,0x00ff,2,2,2,tsInFF,	tsOutFF},	// ff

	{0x0000,0x0000,2,2,2,zx_in_float,	NULL},
};

// FMAPS register window: writing a byte there is the same as out to the matching #xxAF port
static void tslRegWr(Computer* comp, int reg, int val) {
	comp_run_io(comp);		// the ports, through memory
	if (reg == 0x27) ts_dma_ctrl(comp, val, -2);	// MREQ falls in T1, latched at the start of T2: cpu->t is after it
	else hwOut(tsPortMap, comp, (reg << 8) | 0xaf, val, 1);
}

// At 14 MHz the cpu drops to 3.5 MHz for a tick on the ports outside the FPGA - the AY,
// and the WD1793 whenever it answers (zclock.v): 4 ticks of its own
static void ts_io_stall(Computer* comp, int port) {
	if (comp->hwMul != 4) return;
	if ((((port & 0x80ff) == 0x80fd)) || (((port & 0x9f) == 0x1f) && (comp->flgBDI || comp->fddOpen)))
		comp->cpu->t += 4;
}

void tslOut(Computer* comp, int port, int val) {
	ts_io_stall(comp, port);
	if (zx_dev_wr(comp, port, val) == IDE_HELD) return;
	hwOut(tsPortMap, comp, port, val, 1);
}

int tslIn(Computer* comp, int port) {
	int res = -1;
	ts_io_stall(comp, port);
	if (zx_dev_rd(comp, port, &res)) return res;
	res = hwIn(tsPortMap, comp, port);
	return  res;
}

// for the debugger

// VPage as written (vpage_r in video_ports.v): #01AF waits in the latch until the
// line start, #7FFD sets it at once
static int ts_vpage_reg(Computer* comp) {
	Video* vid = comp->vid;
	return (vid->tsconf.lat.mask & TSL_LAT_VPAGE) ? vid->tsconf.lat.vpage : vid->vidPage;
}

void ts_get_regs(Computer* comp, tsRegs* r) {
	Video* vid = comp->vid;
	r->vconf = vid->tsconf.p00af;
	r->vpage = vid->vidPage;
	r->gxoffs = vid->tsconf.xOffset & 0x1ff;
	r->gyoffs = vid->tsconf.yOffset & 0x1ff;
	r->palsel = vid->tsconf.p07af;
	r->border = vid->nextbrd;
	r->tsconf = vid->tsconf.tconfig;
	r->tmpage = vid->tsconf.TMPage;
	r->t0gpage = vid->tsconf.T0GPage;
	r->t1gpage = vid->tsconf.T1GPage;
	r->sgpage = vid->tsconf.SGPage;
	r->t0xoffs = vid->tsconf.T0XOffset & 0x1ff;
	r->t0yoffs = vid->tsconf.T0YOffset & 0x1ff;
	r->t1xoffs = vid->tsconf.T1XOffset & 0x1ff;
	r->t1yoffs = vid->tsconf.T1YOffset & 0x1ff;
	r->page[0] = comp->tsconf.Page0;
	for (int i = 1; i < 4; i++)
		r->page[i] = comp->mem->map[i << 6].num >> 6;
	r->memconf = comp->tsconf.p21af;
	r->fmaddr = comp->regMADR;
	r->fmen = comp->flgMEN;
	r->cacheconf = comp->tsconf.cacheConf;
	r->fddvirt = comp->fddOpen ? 0x80 : 0x00;
	for (int i = 0; i < 4; i++)
		if (comp->dif->fdc->flop[i]->virt) r->fddvirt |= 1 << i;
	r->clock = (comp->hwMul >= 4) ? 2 : (comp->hwMul >= 2) ? 1 : 0;
	r->intmask = vid->inten;
	r->hsint = vid->tsconf.hsint >> 1;
	r->vsint = vid->tsconf.intLine;
	r->vsinc = vid->tsconf.intInc;
	r->dmasrc = ts_dma_reg_adr(&comp->dmaSrc);
	r->dmadst = ts_dma_reg_adr(&comp->dmaDst);
	r->dmalen = comp->dmaLen;
	r->dmanum = comp->dmaCnt;
	unsigned n = comp->tsconf.dmalog.count;
	r->dmactrl = n ? comp->tsconf.dmalog.rec[(n - 1) % TS_DMALOG].ctrl : -1;
	r->dmaact = comp->tsconf.dma.act;
	r->dmaCurSrc = r->dmaCurDst = -1;
	r->dmaBurst = r->dmaBursts = r->dmaWord = r->dmaWords = 0;
	tsDmaRec* run = ts_dma_rec_running(comp);
	if (comp->tsconf.dma.act && run) {
		r->dmaCurSrc = ts_dma_adr(&comp->tsconf.dma.s) << 1;
		r->dmaCurDst = ts_dma_adr(&comp->tsconf.dma.d) << 1;
		r->dmaBursts = run->num;		// as started: DMANum may have been written since
		r->dmaBurst = run->num - comp->tsconf.dma.bursts + 1;
		r->dmaWords = comp->tsconf.dma.len;
		r->dmaWord = comp->tsconf.dma.word;
	}
	unsigned short m = vid->tsconf.lat.mask;
	r->lat = m;
	r->latVconf = (m & TSL_LAT_VCONF) ? vid->tsconf.lat.vconf : r->vconf;
	r->latVpage = ts_vpage_reg(comp);
	r->latGx = (((m & TSL_LAT_GXH) ? vid->tsconf.lat.gxh : vid->tsconf.soxh) & 1) << 8
		| ((m & TSL_LAT_GXL) ? vid->tsconf.lat.gxl : vid->tsconf.soxl);
	r->latGy = (((m & TSL_LAT_GYH) ? vid->tsconf.lat.gyh : vid->tsconf.soyh) & 1) << 8
		| ((m & TSL_LAT_GYL) ? vid->tsconf.lat.gyl : vid->tsconf.soyl);
	r->latPal = (m & TSL_LAT_PAL) ? vid->tsconf.lat.palsel : r->palsel;
	r->latT0x = (((m & TSL_LAT_T0XH) ? vid->tsconf.lat.t0xh : vid->tsconf.t0xh) & 1) << 8
		| ((m & TSL_LAT_T0XL) ? vid->tsconf.lat.t0xl : vid->tsconf.t0xl);
	r->latT1x = (((m & TSL_LAT_T1XH) ? vid->tsconf.lat.t1xh : vid->tsconf.t1xh) & 1) << 8
		| ((m & TSL_LAT_T1XL) ? vid->tsconf.lat.t1xl : vid->tsconf.t1xl);
	r->latT0g = (m & TSL_LAT_T0G) ? vid->tsconf.lat.t0g : r->t0gpage;
	r->latT1g = (m & TSL_LAT_T1G) ? vid->tsconf.lat.t1g : r->t1gpage;
}

// fast mode's run on (hwQuiet): not with a DMA running, which every step's end moves on
static int ts_quiet_ok(Computer* comp) {
	// an interrupt of the AVR's may come any time
	if (comp->flgWINT || (comp->zifi->on && zifi_irq_live(comp->zifi, comp->vid->inten))) return 0;
	return !comp->tsconf.dma.act;
}

static const hwQuiet ts_quiet = {HWQ_ACK_TS, ts_quiet_ok, NULL, zx_devs_sync, ts_fetch_quiet, 1};

// irq

void ts_irq(Computer* comp, int t) {
	switch(t) {
		case IRQ_VID_INT:
			zx_irq(comp, t);
			if (tsAvrWait && comp->vid->intFRAME) tsAvrInt = 1;
			if (comp->vid->intFRAME)
				vid_set_int_frame(comp->vid, ts_int_dots(comp));
			if (comp->vid->tsconf.intInc) {		// video_ports.v: past line 319 it wraps by 320
				int v = comp->vid->tsconf.intLine + comp->vid->tsconf.intInc;
				if ((v >> 6) == 5) v &= 0x3f;
				comp->vid->tsconf.intLine = v & 0x1ff;
				vid_set_int_pos(comp->vid, comp->vid->intp.x, comp->vid->tsconf.intLine);
			}
			if (comp->flgVDOS)
				ts_hold_frame(comp);
			break;
		case IRQ_VID_IEND:
			if (!comp->flgLINT && !comp->flgDINT && !comp->flgWINT) {
				comp->cpu->intrq &= ~Z80_INT;	// reset cpu int line if there is no other ints
			}
			break;
		case IRQ_VID_LINE:			// line int (tsconf) FD
			comp->flgLINT = 1;
			comp->cpu->intrq |= Z80_INT;
			comp->vid->intLINE = 0;
			break;
		case IRQ_DMA:				// dma int (tsconf) FB
			comp->flgDINT = 1;
			comp->cpu->intrq |= Z80_INT;
			comp->vid->intDMA = 0;		// reset on vector request
			break;
		// a wait port's int (the AVR) F9: latched only while enabled; none of its own while a recording plays
		case IRQ_WTP:
			if ((comp->vid->inten & 8) && !comp->rzx.play) {
				static unsigned told = 0;	// the recording it was said for
				if (rzx_recording && (told != rzx_recording)) {
					// as bytes into the Next's UART: an RZX holds what the CPU reads, not when the AVR asks
					told = rzx_recording;
					comp->msg = (char*)" ZiFi interrupt: this RZX will not replay it ";
					xlog(XLG_HW, XLL_WARN, "rzx: a ZiFi interrupt while recording: the recording will not play back the same");
				}
				comp->flgWINT = 1;
				comp->cpu->intrq |= Z80_INT;
			}
			break;
		case IRQ_NMI:				// the NMI line is tied off on TSConf (top.v)
			break;
		default:
			zx_irq(comp, t);
			break;
	}
}

int ts_ack(Computer* comp) {
	if (comp->vid->intFRAME) {		// frame int have highest priority
		comp->intVector = 0xff;
		// taken is gone: the rest of the pulse must not hand it over again
		vid_set_int_frame(comp->vid, 0);
	} else if (comp->flgLINT) {		// line int
		comp->flgLINT = 0;
		comp->intVector = 0xfd;
	} else if (comp->flgDINT) {		// dma int
		comp->flgDINT = 0;
		comp->intVector = 0xfb;
	} else if (comp->flgWINT) {		// wait ports, the last in line
		comp->flgWINT = 0;
		comp->intVector = 0xf9;
	}
	return comp->intVector & 0xff;
}

// the enabled sources, driven (zint.v), the one ts_ack takes next first
static int ts_int_vecs(Computer* comp, xIntVec* vec) {
	static const xIntVec src[4] = {{"frame", 0xff, 1}, {"line", 0xfd, 1}, {"DMA", 0xfb, 1}, {"wait port", 0xf9, 1}};
	int wait = comp->vid->intFRAME ? 0 : comp->flgLINT ? 1 : comp->flgDINT ? 2 : comp->flgWINT ? 3 : -1;
	int n = 0;
	if (wait >= 0) vec[n++] = src[wait];
	for (int i = 0; i < 4; i++)
		if ((i != wait) && (comp->vid->inten & (1 << i))) vec[n++] = src[i];
	return n;
}

// keys

void xt_press(Keyboard*, keyEntry*);
void xt_release(Keyboard*, keyEntry*);

void ts_keyp(Computer* comp, keyEntry* ent) {
	zx_keyp(comp, ent);
	xt_press(comp->keyb, ent);
}

void ts_keyr(Computer* comp, keyEntry* ent) {
	zx_keyr(comp, ent);
	xt_release(comp->keyb, ent);
}

// tsconf
xPortDsc zx_port_tab_ts[] = {
	{0x7ffd, REG_BYTE, offsetof(Computer, p7FFD)},
	{0xeff7, REG_BYTE, offsetof(Computer, pEFF7)},
	{0x01af, REG_BYTE, 0, ts_vpage_reg},
	{0x21af, REG_BYTE, offsetof(Computer, tsconf.p21af)},
	{-1, 0, 0}
};

// The power comes on: PWR_UP (#00AF b6) tells TS-BIOS so, once; SFILE, block RAM
// in the FPGA, holds nothing (CRAM and the cache are tslReset's)
static void tsl_power(Computer* comp) {
	comp->tsconf.pwr_up = 1;
	zifi_power(comp);		// the AVR starts with the board
	memset(comp->vid->tsconf.sfile, 0x00, sizeof(comp->vid->tsconf.sfile));
}

HardWare tsl_hw_core = {HW_TSLAB,"TSConf","ZX Evolution (TSConf)",MEM_4M,1.0,NULL,zx_port_tab_ts,
			zx_init,tslMapMem,tslOut,tslIn,tslMRd,tslMWr,ts_irq,ts_ack,tslReset,ts_sync,ts_keyp,ts_keyr,zx_vol,
			NULL,NULL,&ts_quiet, .power = tsl_power, .sndtake = zx_snd_take, .sndmix = zx_mix, .intvecs = ts_int_vecs, .intLag = 2};
