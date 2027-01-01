#include <stddef.h>

#include "filetypes.h"
#include "szx.h"
#include "../xlog.h"
#include "../cpu/Z80/z80.h"
#include "../sound/saa1099.h"
#include "../sound/gs.h"
#include "../sound/soundrive.h"
#include "../hdd.h"
#include "../xstate.h"
#include "../xhash.h"
#include "../sdcard.h"
#include "../nvram.h"
#include "../trdosboot.h"

void gsiowr(int, int, void*);		// sound/gs.c: the GS cpu's own ports

// What a zx-state file has no block for, kept in the creator block's own data,
// which the spec leaves to the program that wrote it: a tag, then records shaped
// like the file's blocks - a 4-byte id, a 32-bit length and the bytes. A record
// holds named fields: a length-prefixed key, a 16-bit length and the bytes as
// they are in memory. A field is taken only when this build has one of that
// name and size, so a file of an older or newer build loads what still fits and
// leaves the rest as the standard blocks set it.

static const char szx_ext_tag[8] = {'X','p','e','c','c','y','+',0};

typedef struct {
	const char* key;
	size_t off;
	size_t size;
} szxField;

#define FLD(type, f)		{#f, offsetof(type, f), sizeof(((type*)0)->f)}
#define FLDRAW(key, off, sz)	{key, off, sz}
#define FLDEND			{NULL, 0, 0}

// set while szx_ext_print() has the records written: what they are made of goes into it, not
// what they hold
static unsigned long long* ext_print = NULL;
static unsigned ext_print_id;		// the record being written
static void ext_print_field(const szxField*);

static void fld_put(szxBuf* d, const void* base, const szxField* tab) {
	for (; tab->key; tab++) {
		size_t k = strlen(tab->key);
		if (ext_print) ext_print_field(tab);
		sb_byte(d, (int)k);
		sb_put(d, tab->key, k);
		sb_word(d, (int)tab->size);
		sb_put(d, (const unsigned char*)base + tab->off, tab->size);
	}
}

// what the record has of tab, into base; 1 if anything at all was taken
static int fld_get(void* base, const szxField* tab, const unsigned char* p, size_t n) {
	size_t pos = 0;
	int got = 0;
	while (pos < n) {
		size_t k = p[pos++];
		if (pos + k + 2 > n) break;
		const char* key = (const char*)(p + pos);
		pos += k;
		size_t len = rd_word(p + pos);
		pos += 2;
		if (pos + len > n) break;
		const szxField* f = tab;
		while (f->key && ((strlen(f->key) != k) || memcmp(f->key, key, k))) f++;
		if (f->key && (f->size == len)) {
			memcpy((unsigned char*)base + f->off, p + pos, len);
			got = 1;
		} else if (f->key) {
			xlog(XLG_FILE, XLL_DEBUG, "szx: field %.*s is %u bytes here, %u in the file: skipped",
				(int)k, key, (unsigned)f->size, (unsigned)len);
		}
		pos += len;
	}
	return got;
}

static int ext_raw_ver(unsigned id);

static void rec_begin(szxBuf* b, unsigned id, size_t* mark) {
	if (ext_print) {
		const int ver = ext_raw_ver(id);
		ext_print_id = id;
		*ext_print = x_mix64(*ext_print, &id, 4);
		if (ver) *ext_print = x_mix64(*ext_print, &ver, 4);
	}
	sb_dword(b, id);
	*mark = b->len;
	sb_dword(b, 0);
}

static void rec_end(szxBuf* b, size_t mark) {
	if (b->fail) return;
	unsigned n = (unsigned)(b->len - mark - 4);
	if (ext_print) *ext_print = x_mix64(*ext_print, &n, 4);
	b->data[mark] = n & 0xff;
	b->data[mark + 1] = (n >> 8) & 0xff;
	b->data[mark + 2] = (n >> 16) & 0xff;
	b->data[mark + 3] = (n >> 24) & 0xff;
}

static void rec_fields2(szxBuf* b, unsigned id, const void* base, const szxField* tab, const szxField* more) {
	size_t mark;
	if (!base) return;
	rec_begin(b, id, &mark);
	fld_put(b, base, tab);
	if (more) fld_put(b, base, more);
	rec_end(b, mark);
}

static void rec_fields(szxBuf* b, unsigned id, const void* base, const szxField* tab) {
	rec_fields2(b, id, base, tab, NULL);
}

// --- the tables ---

// the cpu: its whole register file, and the flags that are state rather than
// what the machine's settings make of it (contention, snow, the debugger's)
static const szxField fld_cpu[] = {
	FLD(CPU, regs),
	FLD(CPU, flags),
	FLD(CPU, intrq),
	FLD(CPU, inten),
	FLDEND
};
static const int cpu_state_flags[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 51, 58, 59, 60, 62, -1};

static const szxField fld_comp[] = {
	FLD(Computer, hwMul),
	FLD(Computer, intVector),
	FLD(Computer, earV),
	FLD(Computer, earTick),
	FLD(Computer, earDead),
	FLD(Computer, fbusLast),
	FLD(Computer, fbusTick),
	FLD(Computer, snowBad),
	FLD(Computer, frmCount),
	FLD(Computer, tickCount),
	FLD(Computer, frmtCount),
	FLD(Computer, hCount),
	FLD(Computer, waitDebt),
	FLD(Computer, waitPaid),
	FLD(Computer, fCount),
	FLD(Computer, flag),
	FLD(Computer, sysflag),
	FLD(Computer, reg),
	FLD(Computer, xreg),
	FLD(Computer, cmos),
	FLD(Computer, tsconf),
	FLDEND
};
static const szxField fld_comp_ts[] = {		// ...on a TSConf
	FLD(Computer, tsbus),
	FLDEND
};
// the machine's own flags, not the debugger's or the settings' - nor the NMI button's (4);
// 26 is the Robik's port 15 latch
static const int comp_state_flags[] = {11, 12, 13, 14, 15, 20, 26, -1};

static const szxField fld_vid[] = {
	FLDRAW("bits1", 12, 4),		// intLINE..vbrd
	FLD(Video, intFRAME),
	FLD(Video, intlen),
	FLD(Video, nsDrawFixed),
	FLD(Video, nsOwedFixed),
	FLD(Video, nsCalmFixed),
	FLD(Video, time),
	FLD(Video, flash),
	FLD(Video, vidPage),
	FLD(Video, brdcol),
	FLD(Video, nextbrd),
	FLD(Video, inten),
	FLD(Video, vmode),
	FLD(Video, fcnt),
	FLD(Video, atrbyte),
	FLD(Video, fntbyte),
	FLD(Video, snowLow),
	FLD(Video, snowBank),
	FLD(Video, intp),
	FLD(Video, intsize),
	FLD(Video, scrsize),
	FLD(Video, idx),
	FLD(Video, tsconf),
	FLD(Video, line),		// the line TSConf's layers are drawn into, half done mid-line
	FLD(Video, linb),
	FLD(Video, rbInkL),
	FLD(Video, rbPapL),
	FLDEND
};
static const szxField fld_vid_ts[] = {
	FLD(Video, tsbus),
	FLDEND
};
// a palette is the machine's only where its own ports write it: elsewhere it is
// the one the user picked for the program
static const szxField fld_vid_pal[] = {
	FLD(Video, pal),
	FLD(Video, gpal),
	FLD(Video, bpal),
	FLDEND
};

static const szxField fld_chip[] = {
	FLDRAW("bits", 0, 4),		// coarse, blk_fm
	FLD(aymChip, wait),
	FLD(aymChip, chanA),
	FLD(aymChip, chanB),
	FLD(aymChip, chanC),
	FLD(aymChip, chanN),
	FLD(aymChip, chanE),
	FLD(aymChip, eForm),
	FLD(aymChip, tickAcc),
	FLD(aymChip, pendNs),
	FLD(aymChip, curReg),
	FLD(aymChip, reg),
	FLDEND
};

static const szxField fld_ts[] = {
	FLDRAW("bits", 0, 4),		// mute_l, mute_r, r_stat
	FLDEND
};

static const szxField fld_beep[] = {
	FLDRAW("bits", 0, 4),		// lev, mic
	FLD(bitChan, val),
	FLD(bitChan, lo),
	FLD(bitChan, hi),
	FLD(bitChan, step),
	FLD(bitChan, perH),
	FLD(bitChan, perL),
	FLD(bitChan, pcount),
	FLDEND
};

static const szxField fld_saa[] = {
	FLDRAW("bits", 0, 4),		// enabled (the setting), off
	FLD(saaChip, time),
	FLD(saaChip, curReg),
	FLD(saaChip, chan),
	FLD(saaChip, noiz),
	FLD(saaChip, env),
	FLDEND
};

static const szxField fld_sdrv[] = {
	FLD(SDrive, chan),
	FLDEND
};

static const szxField fld_fdc[] = {
	FLDRAW("bits", 4, 4),		// irq, drq, dir, mr, block, side, step, mfm, idle, crchi, slow
	FLD(FDC, trk),
	FLD(FDC, sec),
	FLD(FDC, data),
	FLD(FDC, com),
	FLD(FDC, state),
	FLD(FDC, tmp),
	FLD(FDC, wdata),
	FLD(FDC, tdata),
	FLD(FDC, bytedelay),
	FLD(FDC, crc),
	FLD(FDC, fcrc),
	FLD(FDC, buf),
	FLD(FDC, fmode),
	FLD(FDC, cnt),
	FLD(FDC, wait),
	FLD(FDC, tns),
	FLD(FDC, hold),
	FLDRAW("drdy", offsetof(FDC, xcnt), sizeof(int)),	// the key of the field it was
	FLD(FDC, pos),
	FLDRAW("bits2", offsetof(FDC, hlt) - 4, 4),	// dma, intr
	FLD(FDC, hlt),
	FLD(FDC, hut),
	FLD(FDC, srt),
	FLD(FDC, comBuf),
	FLD(FDC, comCnt),
	FLD(FDC, comPos),
	FLD(FDC, resBuf),
	FLD(FDC, resCnt),
	FLD(FDC, resPos),
	FLD(FDC, xfer),
	FLD(FDC, sr0),
	FLD(FDC, sr1),
	FLD(FDC, sr2),
	FLD(FDC, sr3),
	FLD(FDC, scnt),
	FLDEND
};

static const szxField fld_dif[] = {
	FLDRAW("bits", 0, 4),		// doors
	FLD(DiskIF, sys),
	FLDEND
};

// a drive's head, motor and where the disk has turned to; what is in it is the
// medium's, not the snapshot's
#define FLP_BITS2	8		// rd, wr's word: the record's and the checksum's
static const szxField fld_flp[] = {
	FLDRAW("bits", 0, 4),		// motor, virt, door, changed, index
	FLD(Floppy, dwait),
	FLDRAW("bits2", FLP_BITS2, 4),	// rd, wr
	FLD(Floppy, trk),
	FLD(Floppy, field),
	FLD(Floppy, pos),
	FLD(Floppy, revs),
	FLDEND
};

static const szxField fld_ide[] = {
	FLD(IDE, bus),
	FLD(IDE, hiTrig),
	FLD(IDE, smuc.sys),
	FLD(IDE, smuc.fdd),
	FLD(IDE, flag),
	FLD(IDE, reg),
	FLDEND
};

// the selected device (curDev), a pointer, as a flag: 1 the slave; a file with none has the master
static const szxField fld_ide_sel[] = {
	FLDRAW("slave", 0, 1),
	FLDEND
};

static const szxField fld_ata[] = {
	FLDRAW("bits", 0, 4),		// idle, standby, sleep, dma, inten, intrq
	FLD(ATADev, lba),
	FLD(ATADev, buf),
	FLD(ATADev, reg),
	FLDEND
};

static const szxField fld_sdc[] = {
	FLDRAW("bits", 0, 4),		// on, cs, acmd, checkCrc, cont, lock, busy, idle
	FLD(SDCard, state),
	FLD(SDCard, argCnt),
	FLD(SDCard, arg),
	FLD(SDCard, respCnt),
	FLD(SDCard, respPos),
	FLD(SDCard, resp),
	FLD(SDCard, blkSize),
	FLD(SDCard, addr),
	FLD(SDCard, buf),
	FLD(SDCard, out),		// a spec card's: what goes out next, and busy
	FLD(SDCard, busyLeft),
	FLDEND
};

// a divMMC: what DMMC has not (the automapper, the SPI engine, the EEPROM's cycle).
// Its times are taken as offsets from the moment of the file (ext_div_times)
typedef struct {
	int conmem;
	int mapram;
	int bank;
	int mapcond;
	int automap;
	int cs;
	long long spiEnd;
	int spiRes;
	int spiLat;
	int nmiLine;
	int eeWrite;
	DivEE ee;
} extDiv;

static const szxField fld_div[] = {
	FLD(extDiv, conmem),
	FLD(extDiv, mapram),
	FLD(extDiv, bank),
	FLD(extDiv, mapcond),
	FLD(extDiv, automap),
	FLD(extDiv, cs),
	FLD(extDiv, spiEnd),
	FLD(extDiv, spiRes),
	FLD(extDiv, spiLat),
	FLD(extDiv, nmiLine),
	FLD(extDiv, eeWrite),
	FLD(extDiv, ee),
	FLDEND
};

static const szxField fld_nv[] = {
	FLD(nvRam, state),
	FLD(nvRam, adr),
	FLD(nvRam, datain),
	FLD(nvRam, dataout),
	FLD(nvRam, bitsin),
	FLD(nvRam, bitsout),
	FLDRAW("bits", offsetof(nvRam, bitsout) + 4, 4),	// sda, scl, out, outz
	FLD(nvRam, mem),
	FLDEND
};

static const szxField fld_gs[] = {
	FLDRAW("bits", 0, 4),		// enable (the setting), reset
	FLD(GSound, pb3_gs),
	FLD(GSound, pb3_zx),
	FLD(GSound, pbb_zx),
	FLD(GSound, rp0),
	FLD(GSound, pstate),
	FLD(GSound, vol1),
	FLD(GSound, vol2),
	FLD(GSound, vol3),
	FLD(GSound, vol4),
	FLD(GSound, ch1),
	FLD(GSound, ch2),
	FLD(GSound, ch3),
	FLD(GSound, ch4),
	FLD(GSound, model),
	FLD(GSound, cfg0),
	FLD(GSound, pg2),
	FLD(GSound, pg3),
	FLD(GSound, vol4b5),
	FLD(GSound, sctrl),
	FLD(GSound, led),
	FLD(GSound, vol5),
	FLD(GSound, vol6),
	FLD(GSound, vol7),
	FLD(GSound, vol8),
	FLD(GSound, ch5),
	FLD(GSound, ch6),
	FLD(GSound, ch7),
	FLD(GSound, ch8),
	FLD(GSound, due),
	FLD(GSound, intDue),
	FLDEND
};

// a NeoGS's ZX-DMA, a record of its own: a sum has it only once it was used, a file while it is looked for too
static const szxField fld_gsdma[] = {
	FLD(GSound, dmaMod),
	FLD(GSound, dmaOn),
	FLD(GSound, dmaLatch),
	FLD(GSound, dmaAdr),
	FLD(GSound, dmaReady),		// from the file's moment, dmaFree too
	FLD(GSound, dmaFree),
	FLD(GSound, dmaLook),
	FLDEND
};

// the tape as it plays: where it is, how far into the pulse, and what its
// automatics have seen; the image itself is the medium's
static const szxField fld_tape[] = {
	FLDRAW("bits", 0, 4),		// on, rec, isData, wait, blkChange, newBlock
	FLD(Tape, levRec),
	FLDRAW("bits2", offsetof(Tape, speed) + 4, 4),	// armed .. flash
	FLD(Tape, detectLastTick),
	FLD(Tape, detectLastPc),
	FLD(Tape, detectRegs),
	FLD(Tape, detectReads),
	FLD(Tape, looseReads),
	FLD(Tape, detectAlien),
	FLDRAW("bits3", offsetof(Tape, detectAlien) + 4, 4),	// alien
	FLD(Tape, paused),
	FLD(Tape, portReads),
	FLD(Tape, loaderReads),
	FLD(Tape, ldBase),
	FLD(Tape, ldDir),
	FLD(Tape, ldBlock),
	FLD(Tape, earBlock),
	FLD(Tape, inPc),
	FLD(Tape, inFrame),
	FLD(Tape, inUse),
	FLD(Tape, tickAcc),
	FLD(Tape, nsLazy),
	FLD(Tape, nsCalm),
	FLD(Tape, volPlay),
	FLD(Tape, block),
	FLD(Tape, pos),
	FLD(Tape, sigLen),
	FLDEND
};

// the tape's state as a snapshot has it, from one Tape to another of the same image
void szx_tape_copy(Tape* dst, const Tape* src) {
	for (const szxField* f = fld_tape; f->key; f++)
		memcpy((unsigned char*)dst + f->off, (const unsigned char*)src + f->off, f->size);
}

// The ZX Spectrum Next: the whole board (xNextState), part by part. Every member of
// xNextState goes here, or a snapshot leaves it as the reset before the load set it.
static const szxField fld_next[] = {
	FLD(xNextState, powered),
	FLD(xNextState, firmware),
	FLD(xNextState, nr),
	FLD(xNextState, timing),
	FLD(xNextState, hz60),
	FLD(xNextState, speed),
	FLD(xNextState, contDis),
	FLD(xNextState, speedPend),
	FLD(xNextState, speedT),
	FLD(xNextState, speedOld),
	FLD(xNextState, speedEdge),
	FLD(xNextState, speedC),
	FLD(xNextState, speedX),
	FLD(xNextState, dmaFree),
	FLD(xNextState, powerFrame),
	FLD(xNextState, frameBase),
	FLD(xNextState, pulseE),
	FLD(xNextState, irqDead),
	FLD(xNextState, dmaIntDead),
	FLD(xNextState, refT),
	FLD(xNextState, refC),
	FLD(xNextState, copWake),
	FLD(xNextState, copPc),
	FLD(xNextState, copDout),
	FLD(xNextState, copLast),
	FLD(xNextState, copT),
	FLD(xNextState, copQ),
	FLD(xNextState, copN),
	FLD(xNextState, dma),
	FLD(xNextState, nrsel),
	FLD(xNextState, mmu),
	FLD(xNextState, p7ffd),
	FLD(xNextState, pdffd),
	FLD(xNextState, p1ffd),
	FLD(xNextState, peff7),
	FLD(xNextState, p1ffdMtr),
	FLD(xNextState, p123b),
	FLD(xNextState, l2ofs),
	FLD(xNextState, pe3),
	FLD(xNextState, dmHeld),
	FLD(xNextState, dmNext),
	FLD(xNextState, dmMap),
	FLD(xNextState, dmButton),
	FLD(xNextState, pff),
	FLD(xNextState, pfe),
	FLD(xNextState, pe7),
	FLD(xNextState, spiMiso),
	FLD(xNextState, spiOld),
	FLD(xNextState, spiT),
	FLD(xNextState, spiDma),
	FLD(xNextState, ulapSel),
	FLD(xNextState, ulapMode),
	FLD(xNextState, resetType),
	FLD(xNextState, configMode),
	FLD(xNextState, vmode),
	FLD(xNextState, lastSram),
	FLD(xNextState, lane),
	FLD(xNextState, laneT),
	FLD(xNextState, busRomcs),
	FLD(xNextState, palPhase),
	FLD(xNextState, pal44),
	FLD(xNextState, clipIdx),
	FLD(xNextState, clip),
	FLD(xNextState, coppAdr),
	FLD(xNextState, coppStored),
	FLD(xNextState, coppMem),
	FLD(xNextState, pal),
	FLD(xNextState, eff05),
	FLD(xNextState, eff09),
	FLD(xNextState, holds),
	FLD(xNextState, holdC),
	FLD(xNextState, holdD),
	FLD(xNextState, holdHead),
	FLD(xNextState, cuOffset),
	FLD(xNextState, vcLine0),
	FLD(xNextState, cvcLine0),
	FLD(xNextState, wvcLast),
	FLD(xNextState, vsyncCount),
	FLD(xNextState, pulseN),
	FLD(xNextState, lineChk),
	FLD(xNextState, expbusEff),
	FLD(xNextState, irq),
	FLD(xNextState, ctc),
	FLD(xNextState, snd),
	FLD(xNextState, shadow),
	FLD(xNextState, p3fb),
	FLD(xNextState, nrLastW),
	FLD(xNextState, memChg0),
	FLD(xNextState, memChg1),
	FLD(xNextState, inVid),
	FLD(xNextState, copLog),
	FLD(xNextState, copLogHead),
	FLD(xNextState, spr),
	FLD(xNextState, v),
	FLD(xNextState, inp),
	FLD(xNextState, i2cScl),
	FLD(xNextState, i2cSda),
	FLD(xNextState, uart),
	FLD(xNextState, uartSel),
	FLDEND
};

// ...and what only the KS3 has
static const szxField fld_next_ks3[] = {
	FLD(xNextState, ddma),
	FLDEND
};

// The machine's clock: what comp_ns() counts from, so that the ns every device is
// handed after a load fall where they fell before it (the double they are worked out
// in rounds by the distance from the base). The Next's times count from when the
// machine was made (CLK_28 edges, T) too. And whether the firmware's hand-off is still
// to come: a snapshot right after a power-on (an RZX started there) has it ahead
static const szxField fld_nclk[] = {
	FLD(Computer, tickTotal),
	FLD(Computer, nsBase),
	FLD(Computer, nsBaseTick),
	FLDRAW("boot", offsetof(Computer, flgBOOT), sizeof(bool)),
	FLDEND
};

// The time short of a whole dot, which the steps leave apart from nsDrawFixed (the
// drawing's): a file without it reads it as that (ext_vid). And whether it takes the
// ticks as whole dots: a raster change clears that (vid_set_dot_ns) until the clock's
// rate is worked out again, which the Next's board does not do by itself
static const szxField fld_vclk[] = {
	FLD(Video, clkFixed),
	FLD(Video, tickWhole),
	FLDEND
};

// the Next's clock chip, its battery side too, as COMP carries an Evo's CMOS
static const szxField fld_rtc[] = {
	FLD(DS1307, reg),
	FLD(DS1307, ofs),
	FLD(DS1307, frozen),
	FLD(DS1307, dow),
	FLD(DS1307, halted),
	FLD(DS1307, scl),
	FLD(DS1307, sda),
	FLD(DS1307, out),
	FLD(DS1307, st),
	FLD(DS1307, phase),
	FLD(DS1307, bits),
	FLD(DS1307, sr),
	FLD(DS1307, ack),
	FLD(DS1307, ptr),
	FLDEND
};

// --- what goes in, and the tape and drives held back for the program ---

// ids of the records
#define XR_MACH	BID('M','A','C','H')
#define XR_RAMS	BID('R','A','M','S')	// the RAM's size, of a core that pages by it (the Robik)
#define XR_CPU	BID('C','P','U',' ')
#define XR_COMP	BID('C','O','M','P')
#define XR_VID	BID('V','I','D',' ')
#define XR_MAP	BID('M','A','P',' ')	// what each 256-byte page of the cpu's space holds
#define XR_PAL	BID('P','A','L',' ')
#define XR_RAY	BID('R','A','Y',' ')
#define XR_TS	BID('T','S',' ',' ')
#define XR_CHIP	BID('C','H','P','0')	// ..3, the last byte is the chip
#define XR_FM	BID('F','M',' ','0')	// ..3
#define XR_BEEP	BID('B','E','E','P')
#define XR_SAA	BID('S','A','A',' ')
#define XR_SDRV	BID('S','D','R','V')
#define XR_DIF	BID('D','I','F',' ')
#define XR_FDC	BID('F','D','C',' ')
#define XR_FDCP	BID('F','D','C','P')	// the command in progress: its plan, and where in it
#define XR_FDCI	BID('F','D','C','I')	// a Format's IDs taken so far: C H R N each
#define XR_FLP	BID('F','L','P','0')	// ..3
#define XR_IDE	BID('I','D','E',' ')
#define XR_ATA	BID('A','T','A','0')	// master, 1 slave
#define XR_SMNV	BID('S','M','N','V')	// SMUC's nvram
#define XR_SDC	BID('S','D','C',' ')
#define XR_DIV	BID('D','I','V',' ')
#define XR_DCD	BID('D','C','D','0')	// 1, a divMMC's cards
#define XR_ZC	BID('Z','C',' ',' ')	// a Z-Controller's SD port
#define XR_GS	BID('G','S','X',' ')
#define XR_TAPE	BID('T','A','P','E')
#define XR_GSCPU	BID('G','S','C','P')
#define XR_GSDMA	BID('G','S','D','M')	// a NeoGS's ZX-DMA
#define XR_GSRAM	BID('G','S','R','X')	// a 32K page past what the GS block holds
#define XR_TRDB	BID('T','R','D','B')	// TR-DOS's boot of a disk that has none, under way (ext_boot_save)
#define XR_LINK	BID('L','I','N','K')	// a carried image's name: kind, drive, the name
#define XR_FRGN	BID('F','R','G','N')	// a medium's name came with a file from elsewhere: kind, drive, 1 when that gave none
#define XR_NEXT	BID('N','E','X','T')	// the ZX Spectrum Next's board
#define XR_NCLK	BID('N','C','L','K')	// ...the clock its times count by
#define XR_RTC	BID('R','T','C',' ')	// ...and its clock chip
#define XR_VCLK	BID('V','C','L','K')	// ...and the video clock's fraction of a dot
#define XR_ESP	BID('E','S','P',' ')	// ...and its ESP-01, the program's (szx_esp_save); the Evo's too
#define XR_ZIFI	BID('Z','I','F','I')	// the ZX Evo's ZiFi, before its ESP-01
#define XR_SDCD	BID('S','D','C','D')	// ...and the card it runs from (szx_card)

static void ext_gs_save(szxBuf*, Computer*);

// the record's fields, out of the board and back (DivMMC itself carries 520K of
// memory: never a copy of it on the stack)
static void ext_div_get(extDiv* r, const DivMMC* div) {
	r->conmem = div->conmem;
	r->mapram = div->mapram;
	r->bank = div->bank;
	r->mapcond = div->mapcond;
	r->automap = div->automap;
	r->cs = div->cs;
	r->spiEnd = div->spiEnd;
	r->spiRes = div->spiRes;
	r->spiLat = div->spiLat;
	r->nmiLine = div->nmiLine;
	r->eeWrite = div->eeWrite;
	r->ee = div->ee;
}

// The moment of the file, which the times below count from: a file is written and read
// between two steps, where the last step's T are in the counts already and cpu->t still
// holds them (as zifi_now() leaves them out outside an IN or OUT)
static long long ext_ns(Computer* comp) {
	int t = comp->cpu->t;
	comp->cpu->t = 0;
	long long ns = comp_ns(comp);
	comp->cpu->t = t;
	return ns;
}

// a Z-Controller's SD port; its card is the slot's (SDC). spiEnd as an offset from
// the moment of the file, as the divMMC's
static const szxField fld_zc[] = {
	FLD(ZCtrl, cfg),
	FLD(ZCtrl, tx),
	FLD(ZCtrl, rx),
	FLD(ZCtrl, lat),
	FLD(ZCtrl, spiEnd),
	FLDEND
};

// the Evo's ZiFi; its times, and the module's in the ESP record after it, count by zifi_now(): clk is that at the file
static const szxField fld_zifi_clk[] = {
	FLDRAW("clk", 0, sizeof(long long)),
	FLDEND
};

// ...and how far that is from the machine's own ns, which NCLK puts back exactly
static const szxField fld_zifi_off[] = {
	FLDRAW("off", 0, sizeof(long long)),
	FLDEND
};

static const szxField fld_zifi[] = {
	FLD(xZifi, sel),
	FLD(xZifi, imr),
	FLD(xZifi, isr),
	FLD(xZifi, api),
	FLD(xZifi, err),
	FLD(xZifi, zibtr),
	FLD(xZifi, zitor),
	FLD(xZifi, ribtr),
	FLD(xZifi, ritor),
	FLD(xZifi, dll),
	FLD(xZifi, dlm),
	FLD(xZifi, ier),
	FLD(xZifi, lcr),
	FLD(xZifi, mcr),
	FLD(xZifi, scr),
	FLD(xZifi, pass),
	FLD(xZifi, ztx),
	FLD(xZifi, rx),
	FLD(xZifi, rxHd),
	FLD(xZifi, rxTl),
	FLD(xZifi, rxLast),
	FLD(xZifi, hq),
	FLD(xZifi, hqHead),
	FLD(xZifi, hqN),
	FLD(xZifi, farBit),
	FLD(xZifi, farFrame),
	FLD(xZifi, feedAt),
	FLD(xZifi, lineFree),
	FLD(xZifi, sch),
	FLD(xZifi, schHead),
	FLD(xZifi, schN),
	FLD(xZifi, schLv),
	FLD(xZifi, lin),
	FLD(xZifi, inFrame),
	FLD(xZifi, bit),
	FLD(xZifi, shift),
	FLD(xZifi, t0),
	FLD(xZifi, rtx),
	FLD(xZifi, rsBit),
	FLD(xZifi, rsBits),
	FLD(xZifi, rsTxc),
	FLDEND
};

static int ext_zifi(Computer* comp, const unsigned char* p, size_t n) {
	xZifi* z = comp->zifi;
	long long clk, off;
	// not fitted here, or no clock to read its times by: as a file without it
	if (!z->on || !fld_get(&clk, fld_zifi_clk, p, n)) return 0;
	fld_get(z, fld_zifi, p, n);
	zifi_loaded(comp);
	// the offset as saved, if it is the one clk gives to a few ns (worked out again it may
	// land a ns off); else as near as the machine's clock gives
	const long long calc = clk - (zifi_now(comp) - z->off);
	if (fld_get(&off, fld_zifi_off, p, n) && (off >= calc - 4) && (off <= calc + 4)) z->off = off;
	else z->off = calc;
	return 1;
}

static void ext_zc(Computer* comp, const unsigned char* p, size_t n) {
	ZCtrl* zc = comp->zc;
	if (!zc->on) {
		szx_note(SZN_ZC);
		return;
	}
	zc->spiEnd -= ext_ns(comp);
	fld_get(zc, fld_zc, p, n);
	zc->spiEnd += ext_ns(comp);
}

// the times moved by d: the file holds them as offsets from its own moment
// (an EEPROM time of 0 stays 0: no cycle)
static void ext_div_times(extDiv* r, long long d) {
	if (r->ee.loadEnd) r->ee.loadEnd += d;
	if (r->ee.busyEnd) r->ee.busyEnd += d;
	r->spiEnd += d;
}

static void ext_div(Computer* comp, const unsigned char* p, size_t n) {
	DivMMC* div = comp->div;
	if (!div->model) return;
	extDiv r;
	ext_div_get(&r, div);
	ext_div_times(&r, -ext_ns(comp));	// what a field the file lacks reads as
	fld_get(&r, fld_div, p, n);
	ext_div_times(&r, ext_ns(comp));
	div->conmem = r.conmem;
	div->mapram = r.mapram;
	div->bank = r.bank & 0x3f;	// six bits, as port #E3 takes them: a negative one mapped before the RAM
	div->mapcond = r.mapcond;
	div->automap = r.automap;
	div->cs = r.cs;
	div->card[0]->cs = div->cs & 1;
	div->card[1]->cs = (div->cs >> 1) & 1;
	div->spiEnd = r.spiEnd;
	div->spiRes = r.spiRes;
	div->spiLat = r.spiLat;
	div->nmiLine = r.nmiLine;
	div->eeWrite = r.eeWrite;
	div->ee = r.ee;
	// the EEPROM's command step and its bytes latched, as the chip counts them
	if ((div->ee.seq < 0) || (div->ee.seq > 5)) div->ee.seq = 0;
	if ((div->ee.n < 0) || (div->ee.n > 64)) div->ee.n = 0;
	div_map(div);
}
static void ext_gs_ram(GSound*, const unsigned char*, size_t);

static int ext_chip_index(TSound* ts, aymChip* chip) {
	int i;
	for (i = 0; i < 4; i++)
		if (ts_chip(ts, i) == chip) return i;
	return 0;
}

// n of a numbered record (CHP0..3 and the like), -1 when id is not one of base's
static int xr_slot(unsigned id, unsigned base, int count) {
	int n = (int)(id >> 24) - '0';
	return (((id ^ base) & 0x00ffffff) || (n < 0) || (n >= count)) ? -1 : n;
}

// a machine the spec has no id for: its palette is its own
static int ext_own_palette(Computer* comp) {
	switch (comp->hw->id) {
		case HW_ATM1:
		case HW_ATM2:
		case HW_PENTEVO:
		case HW_TSLAB:
		case HW_PROFI:
		case HW_PHOENIX:
			return 1;
	}
	return 0;
}

int szx_ext_can_save(Computer* comp) {
	return comp && comp->hw && (comp->hw->id != HW_NULL) && (comp->hw->id != HW_DUMMY);
}

static int ext_is_next(Computer* comp) {
	return (comp->hw->id == HW_ZXNEXT) && comp->next && comp->rtc;
}

static void ext_put_string(szxBuf* d, const char* s) {
	sb_put(d, s, strlen(s) + 1);
}

// The Next's card: the path, a folder or not, the print of its directories, and the
// folders of programs from elsewhere put on it (a pinned node of the root: its name and
// its host folder, or the program's file when that went alone). NextZXOS keeps what it
// read of the card in memory, so the card matters to the state; it is far too big to go
// in the file.
static szxCard szxCardLast;

const szxCard* szx_card(void) {
	return &szxCardLast;
}

static int ext_card_plain = 0;

void szx_set_plain_card(int on) {
	ext_card_plain = on;
}

// a host path of the card's; only its last part when szx_set_plain_card() says so
static void ext_put_host(szxBuf* d, const char* path) {
	if (ext_card_plain) {
		const char* p;
		for (p = path; *p; p++)
			if ((*p == '/') || (*p == '\\')) path = p + 1;
	}
	ext_put_string(d, path);
}

static void ext_card_save(szxBuf* b, Computer* comp) {
	SDCard* sdc = comp->sdc;
	size_t mark;
	int i;
	if (!sdc || !sdc->image) return;
	if (sdc->mem) return;		// a netplay host's card held in memory: its name is no file
	unsigned long long print = sdc_dir_print(sdc);
	rec_begin(b, XR_SDCD, &mark);
	sb_byte(b, (sdc->vfat ? 1 : 0) | SZX_CARD_CONTENT | ((sdc->vfat && sdc->vfat->own) ? SZX_CARD_OWN : 0)
		| ((sdc->vfat && sdc->vfat->baseFirst) ? SZX_CARD_BASE : 0));
	sb_dword(b, 0);			// the old print's place: 0, which a build of before compares with nothing
	sb_dword(b, 0);
	ext_put_host(b, sdc->image);
	int pins = 0;
	vFat* vf = sdc->vfat;
	for (i = vf ? vf->node[0].child : -1; i >= 0; i = vf->node[i].next)
		if (vf->node[i].pinned && vf->node[i].hroot && !vf->node[i].dead && (pins < SZX_PINS)) pins++;
	sb_byte(b, pins);
	for (i = vf ? vf->node[0].child : -1; (i >= 0) && pins; i = vf->node[i].next) {
		if (!vf->node[i].pinned || !vf->node[i].hroot || vf->node[i].dead) continue;
		ext_put_string(b, vf->node[i].name);
		// one with only the program's file of its folder is named by that file
		int f = vfat_pin_file(vf, i);
		if ((f >= 0) && vf->node[f].hname) {
			size_t len = strlen(vf->node[i].hroot) + strlen(vf->node[f].hname) + 2;
			char* host = (char*)malloc(len);
			if (host) {
				snprintf(host, len, "%s/%s", vf->node[i].hroot, vf->node[f].hname);
				ext_put_host(b, host);
				free(host);
			} else {
				ext_put_host(b, vf->node[i].hroot);
			}
		} else {
			ext_put_host(b, vf->node[i].hroot);
		}
		pins--;
	}
	sb_dword(b, (unsigned)(print & 0xffffffffu));	// the print of what it holds, after all
	sb_dword(b, (unsigned)(print >> 32));
	rec_end(b, mark);
}

// a string of the record at *pos into dst, cut to its room; 0 when the record ends first
static int ext_get_string(const unsigned char* p, size_t n, size_t* pos, char* dst, size_t room) {
	size_t a = strnlen((const char*)p + *pos, n - *pos);
	if (*pos + a >= n) return 0;
	snprintf(dst, room, "%s", (const char*)p + *pos);
	*pos += a + 1;
	return 1;
}

static void ext_card_load(szxCard* c, const unsigned char* p, size_t n) {
	size_t pos = 9;
	memset(c, 0, sizeof(*c));
	if (n < 10) return;
	c->folder = p[0] & 1;
	c->own = (p[0] & SZX_CARD_OWN) ? 1 : 0;
	c->baseFirst = (p[0] & SZX_CARD_BASE) ? 1 : 0;
	// the qword at 1 is the old print (the directories' bytes, layout and all): not compared
	if (!ext_get_string(p, n, &pos, c->path, sizeof(c->path)) || (pos >= n)) return;
	int pins = p[pos++];
	for (int i = 0; (i < pins) && (i < SZX_PINS); i++) {
		if (!ext_get_string(p, n, &pos, c->pin[i].name, sizeof(c->pin[i].name))) break;
		if (!ext_get_string(p, n, &pos, c->pin[i].host, sizeof(c->pin[i].host))) break;
		c->pins = i + 1;
	}
	if ((p[0] & SZX_CARD_CONTENT) && (c->pins == pins) && (pos + 8 <= n))
		c->print = rd_dword(p + pos) | ((unsigned long long)rd_dword(p + pos + 4) << 32);
	c->on = 1;
}

static const char* szx_mac_id = "";

void szx_set_machine(const char* id) {
	szx_mac_id = id ? id : "";
}

// set while szx_ext_sum() has the records written: nothing that names the host, and
// nothing taken from the sound thread. A record made otherwise under it goes into
// ext_rec_unlike(), or a guest's npl_untaken names it at every STATE
static int ext_for_sum = 0;

// a sum's tape: the host's left out (the window's list and set, its saves, fast loading's quiet)
static void ext_tape_for_sum(Tape* t) {
	t->newBlock = 0;
	t->inSet = 0;
	t->wantNext = 0;
	t->changed = 0;
	t->mute = 0;
}

// [1: TR-DOS reads on for a boot it did not find]{[drive][sectors][cylinder][left 4][twice 4]
// [the sectors' bytes]}: the boot files the drives show in place of the disk (flp_boot_show)
static void ext_boot_save(szxBuf* b, Computer* comp) {
	DiskIF* dif = comp->dif;
	size_t mark;
	int any = (dif->bootAsk == TDB_ASK_BOOT);
	for (int i = 0; i < 4; i++) any |= flp_boot_shown(dif->flp[i]);
	if (!any && !ext_print) return;
	rec_begin(b, XR_TRDB, &mark);
	if (!ext_print) sb_byte(b, dif->bootAsk == TDB_ASK_BOOT);
	for (int i = 0; !ext_print && (i < 4); i++) {
		Floppy* flp = dif->flp[i];
		if (!flp_boot_shown(flp)) continue;
		sb_byte(b, i);
		sb_byte(b, flp->bootSecs);
		sb_byte(b, flp->bootCyl);
		sb_dword(b, flp->bootLeft);
		sb_dword(b, flp->bootTwice);
		for (int k = 0; k < flp->bootSecs; k++)
			sb_put(b, flp_boot_sector(flp, k), 256);
	}
	rec_end(b, mark);
}

// ...the disks in and the drives as the file has them
static void ext_boot_load(Computer* comp, const unsigned char* p, size_t n) {
	DiskIF* dif = comp->dif;
	size_t pos = 1;
	if ((dif->type != DIF_BDI) || (n < 1)) return;
	dif->bootAsk = p[0] ? TDB_ASK_BOOT : TDB_ASK_NONE;
	while (pos + 11 <= n) {
		const unsigned char* q = p + pos;
		const size_t len = (size_t)q[1] * 256;
		if ((q[0] > 3) || (len > n - pos - 11)) break;
		if (!flp_boot_put(dif->flp[q[0]], q + 11, q[1], q[2], rd_dword(q + 3), rd_dword(q + 7)))
			xlog(XLG_FILE, XLL_INFO, "szx: the boot file shown in drive %c does not go beside its disk", 'A' + q[0]);
		pos += 11 + len;
	}
	tdb_loaded(comp);
}

void szx_ext_save(szxBuf* b, Computer* comp) {
	size_t mark;
	int i;
	if (xstate_fm_back && !ext_for_sum) xstate_fm_back(comp);	// a YM2203's fm, from the copy that made the sound
	sb_put(b, szx_ext_tag, sizeof(szx_ext_tag));
	// the Next's picture walks the counted dots with the board's state: done before
	// any of it is taken (VID below does the same for every machine)
	if (ext_is_next(comp)) {
		vid_unlazy(comp->vid);
		nxv_settle(comp);		// a still frame's FLASH count, up to the ray
	}

	rec_begin(b, XR_MACH, &mark);
	ext_put_string(b, comp->hw->name);
	ext_put_string(b, ext_for_sum ? "" : szx_mac_id);	// a sum: the machine, not what the last save was told
	rec_end(b, mark);
	if (comp->hw->id == HW_ROBIK) {		// 48 or 128 KB: the paging comes with the size
		rec_begin(b, XR_RAMS, &mark);
		sb_dword(b, (unsigned)comp->mem->ramSize);
		rec_end(b, mark);
	}

	rec_fields(b, XR_CPU, comp->cpu, fld_cpu);
	int ts = comp->hw->id == HW_TSLAB;
	rec_fields2(b, XR_COMP, comp, fld_comp, ts ? fld_comp_ts : NULL);
	// after COMP, which sets the turbo (and so the clock's rate) on a load; before
	// VID, which the board's raster layout would undo
	if (ext_is_next(comp))
		rec_fields2(b, XR_NEXT, comp->next, fld_next, comp->next->ks3 ? fld_next_ks3 : NULL);
	rec_fields(b, XR_NCLK, comp, fld_nclk);
	if (ext_is_next(comp)) {
		rec_fields(b, XR_RTC, comp->rtc, fld_rtc);
		if (!ext_for_sum) ext_card_save(b, comp);
	}
	// The pager's own map: a core rebuilds it from its ports, but not every
	// core keeps every window in a port (TSConf's #11AF..#13AF write it alone)
	rec_begin(b, XR_MAP, &mark);
	for (i = 0; i < 256; i++) {
		sb_byte(b, comp->mem->map[i].type);
		sb_dword(b, (unsigned)comp->mem->map[i].num);
	}
	rec_end(b, mark);
	vid_unlazy(comp->vid);			// the dots an undrawn frame only counted, walked
	rec_fields2(b, XR_VID, comp->vid, fld_vid, ts ? fld_vid_ts : NULL);
	rec_fields(b, XR_VCLK, comp->vid, fld_vclk);	// after VID, which settles it
	if (ext_own_palette(comp))
		rec_fields(b, XR_PAL, comp->vid, fld_vid_pal);
	// where the ray is, as dots past the INT: the counters and pointers are
	// worked out from it again, the way a load at a T does it
	rec_begin(b, XR_RAY, &mark);
	sb_dword(b, (unsigned)vid_ray_dots(comp->vid));
	rec_end(b, mark);

	rec_begin(b, XR_TS, &mark);
	fld_put(b, comp->ts, fld_ts);
	sb_byte(b, ext_chip_index(comp->ts, comp->ts->curChip));
	rec_end(b, mark);
	if (!ext_for_sum) ts_state_capture(comp->ts);	// a sum takes no fm blob
	for (i = 0; i < 4; i++) {
		aymChip* chip = ts_chip(comp->ts, i);
		void* fm = NULL;
		int fmsize;
		if (!chip || (chip->type == SND_NONE)) continue;
		// the meter's peak and the mute are the debugger's, not the chip's
		aymChip tmp = *chip;
		aymChan* ch[5] = {&tmp.chanA, &tmp.chanB, &tmp.chanC, &tmp.chanN, &tmp.chanE};
		int k;
		for (k = 0; k < 5; k++) {
			ch[k]->levpk = 0;
			ch[k]->mute = 0;
		}
		rec_fields(b, XR_CHIP + ((unsigned)i << 24), &tmp, fld_chip);
		fmsize = ts_state_range(comp->ts, i, &fm);
		if (fm && (fmsize > 0) && !ext_for_sum) {
			rec_begin(b, XR_FM + ((unsigned)i << 24), &mark);
			sb_dword(b, (unsigned)fmsize);
			sb_put(b, fm, fmsize);
			rec_end(b, mark);
		} else if (ext_for_sum && (chip->type == SND_YM2203)) {
			// a sum: what the machine reads of the fm, not its sound (the sound thread's)
			const void* part = NULL;
			fmsize = ym2203_sum_part(chip, &part);
			if (fmsize > 0) {
				rec_begin(b, XR_FM + ((unsigned)i << 24), &mark);
				sb_put(b, part, fmsize);
				rec_end(b, mark);
			}
		}
	}
	rec_fields(b, XR_BEEP, comp->beep, fld_beep);
	if (comp->saa && comp->saa->enabled)
		rec_fields(b, XR_SAA, comp->saa, fld_saa);
	if (comp->sdrv && (comp->sdrv->type != SDRV_NONE))
		rec_fields(b, XR_SDRV, comp->sdrv, fld_sdrv);
	if (comp->dif && (comp->dif->type != DIF_NONE)) {
		rec_fields(b, XR_DIF, comp->dif, fld_dif);
		rec_fields(b, XR_FDC, comp->dif->fdc, fld_fdc);
		rec_begin(b, XR_FDCP, &mark);
		sb_dword(b, (unsigned)dif_plan_id(comp->dif));
		sb_byte(b, (comp->dif->fdc->idle ? 1 : 0) | (comp->dif->fdc->seekend ? 2 : 0));
		int sel = 0;
		while ((sel < 3) && (comp->dif->fdc->flp != comp->dif->fdc->flop[sel])) sel++;
		sb_byte(b, sel);			// the drive selected, by the controller's numbering
		sb_byte(b, UPD_PLANS);
		sb_byte(b, VG_PLANS);
		rec_end(b, mark);
		FDC* fdc = comp->dif->fdc;
		int nid = (comp->dif->type == DIF_P3DOS) ? upd_format_ids(fdc) : 0;
		if (ext_print) nid = 0;			// as many as a Format has taken, 4 bytes each
		if ((nid > 0) || (ext_print && (comp->dif->type == DIF_P3DOS))) {
			rec_begin(b, XR_FDCI, &mark);
			for (i = 0; i < nid; i++) {
				sb_byte(b, fdc->slst[i].trk);
				sb_byte(b, fdc->slst[i].head);
				sb_byte(b, fdc->slst[i].sec);
				sb_byte(b, fdc->slst[i].sz);
			}
			rec_end(b, mark);
		}
		for (i = 0; i < 4; i++)
			if (comp->dif->flp[i]->fitted)
				rec_fields(b, XR_FLP + ((unsigned)i << 24), comp->dif->flp[i], fld_flp);
		if (comp->dif->type == DIF_BDI) ext_boot_save(b, comp);
	}
	if (comp->ide && (comp->ide->type != IDE_NONE)) {
		unsigned char slave = (comp->ide->curDev == comp->ide->slave);
		rec_begin(b, XR_IDE, &mark);
		fld_put(b, comp->ide, fld_ide);
		fld_put(b, &slave, fld_ide_sel);
		rec_end(b, mark);
		rec_fields(b, XR_ATA, comp->ide->master, fld_ata);
		rec_fields(b, XR_ATA + (1u << 24), comp->ide->slave, fld_ata);
		if (comp->ide->smuc.nv)
			rec_fields(b, XR_SMNV, comp->ide->smuc.nv, fld_nv);
	}
	if (comp->sdc)
		rec_fields(b, XR_SDC, comp->sdc, fld_sdc);
	if (comp->div->model) {
		extDiv r;
		ext_div_get(&r, comp->div);
		ext_div_times(&r, -ext_ns(comp));
		rec_fields(b, XR_DIV, &r, fld_div);
		for (i = 0; i < 2; i++)
			rec_fields(b, XR_DCD + ((unsigned)i << 24), comp->div->card[i], fld_sdc);
	}
	if (comp->zc->on) {
		ZCtrl zc = *comp->zc;
		zc.spiEnd -= ext_ns(comp);
		rec_fields(b, XR_ZC, &zc, fld_zc);
	}
	if (comp->gs && comp->gs->enable)
		ext_gs_save(b, comp);
	// one recorded onto no tape yet: a session's alone (tape_pack)
	if (comp->tape && (ext_print || comp->tape->blkCount || (comp->tape->rec && (ext_for_sum || ext_card_plain)))) {
		Tape tape = *comp->tape;
		tape.blkChange = 0;		// the window's to clear, not the tape's
		if (ext_for_sum) ext_tape_for_sum(&tape);
		rec_fields(b, XR_TAPE, &tape, fld_tape);
	}
	// what the carried images were called, for putting them back under their names
	for (i = 0; !ext_for_sum && (i < 5); i++) {
		int kind = !i ? SZX_MED_TAPE : (comp->dif && (comp->dif->type == DIF_P3DOS)) ? SZX_MED_PLUS3 : SZX_MED_BETA;
		const char* link = szx_carried_link(kind, i - 1);
		if (!link) continue;
		rec_begin(b, XR_LINK, &mark);
		sb_byte(b, kind);
		sb_byte(b, i ? i - 1 : 0);
		sb_put(b, link, strlen(link));
		rec_end(b, mark);
	}
	// ...and those a file from elsewhere named: saved through the Save dialog after a load too
	for (i = 0; !ext_for_sum && (i < 5); i++) {
		int kind = !i ? SZX_MED_TAPE : (comp->dif && (comp->dif->type == DIF_P3DOS)) ? SZX_MED_PLUS3 : SZX_MED_BETA;
		if (!szx_foreign_of(kind, i - 1)) continue;
		rec_begin(b, XR_FRGN, &mark);
		sb_byte(b, kind);
		sb_byte(b, i ? i - 1 : 0);
		if (szx_nameless_of(kind, i - 1)) sb_byte(b, 1);
		rec_end(b, mark);
	}
	if (comp->zifi->on) {
		long long clk = zifi_now(comp);
		rec_begin(b, XR_ZIFI, &mark);
		fld_put(b, &clk, fld_zifi_clk);
		fld_put(b, &comp->zifi->off, fld_zifi_off);
		fld_put(b, comp->zifi, fld_zifi);
		rec_end(b, mark);
	}
	// the ESP-01 last: its times are the board's, put back by NCLK (the Next) or ZIFI before it is read
	if ((ext_is_next(comp) || comp->zifi->on) && szx_esp_save && !ext_for_sum) {
		rec_begin(b, XR_ESP, &mark);
		szx_esp_save(comp, b);
		rec_end(b, mark);
	}
}

// The bits of the video's first word that are the picture's or the host's: the still
// frame's (fast_picture_frame), an undrawn frame (frame skip), the Debugger's drawing
static unsigned sum_vid_host(void) {
	static unsigned mask = 0;
	if (!mask) {
		Video v;
		memset(&v, 0, sizeof(v));
		v.still = 1;
		v.stillOk = 1;
		v.stillBreak = 1;
		v.nodraw = 1;
		v.debug = 1;
		v.tail = 1;		// the dark rest of a picture the Debugger opened in
		v.upd = 1;		// the window's to take, at its own pace
		memcpy(&mask, (const unsigned char*)&v + fld_vid[0].off, 4);	// "bits1"
	}
	return mask;
}

// rd, wr of a drive's second word: the drive's light, which the window puts out at its
// own pace
static unsigned sum_flp_light(void) {
	static unsigned mask = 0;
	if (!mask) {
		Floppy f;
		memset(&f, 0, sizeof(f));
		f.rd = 1;
		f.wr = 1;
		memcpy(&mask, (const unsigned char*)&f + FLP_BITS2, 4);
	}
	return mask;
}

// changed of a drive's first word, a tape's second: the medium unsaved since it was read,
// a fact about the host's file (a guest without the file has its copy from the snapshot
// as unsaved), never read by the machine
static unsigned sum_flp_file(void) {
	static unsigned mask = 0;
	if (!mask) {
		Floppy f;
		memset(&f, 0, sizeof(f));
		f.changed = 1;
		memcpy(&mask, (const unsigned char*)&f, 4);
	}
	return mask;
}

static unsigned sum_tape_file(void) {
	static unsigned mask = 0;
	if (!mask) {
		Tape t;
		memset(&t, 0, sizeof(t));
		t.changed = 1;
		memcpy(&mask, (const unsigned char*)&t + offsetof(Tape, speed) + 4, 4);
	}
	return mask;
}

// fm_stale: who made the fm (snd_fm_lite), not the machine - a guest's waiting seed has it 0
static unsigned sum_chip_stale(void) {
	static unsigned mask = 0;
	if (!mask) {
		aymChip c;
		memset(&c, 0, sizeof(c));
		c.fm_stale = 1;
		memcpy(&mask, (const unsigned char*)&c, 4);
	}
	return mask;
}

// Fields of the records a netplay checksum leaves out, each with why: with a mask, only
// those bits of the field's first word; else len bytes from off
static const struct {
	unsigned id;
	const char* key;
	unsigned (*mask)(void);
	size_t off, len;
} sum_skip[] = {
	{XR_VID, "bits1", sum_vid_host, 0, 0},
	// the picture, never read by the machine (a TSConf layer the Debugger hides changes it)
	{XR_VID, "tsconf", NULL, offsetof(Video, tsconf.tsNext) - offsetof(Video, tsconf), sizeof(((Video*)0)->tsconf.tsNext)},
	{XR_VID, "tsconf", NULL, offsetof(Video, tsconf.hide) - offsetof(Video, tsconf), offsetof(Video, tsconf.layNext) - offsetof(Video, tsconf.hide)},
	{XR_VID, "line", NULL, 0, sizeof(((Video*)0)->line)},
	{XR_VID, "linb", NULL, 0, sizeof(((Video*)0)->linb)},
	{XR_FLP + (0u << 24), "bits2", sum_flp_light, 0, 0},
	{XR_FLP + (1u << 24), "bits2", sum_flp_light, 0, 0},
	{XR_FLP + (2u << 24), "bits2", sum_flp_light, 0, 0},
	{XR_FLP + (3u << 24), "bits2", sum_flp_light, 0, 0},
	{XR_FLP + (0u << 24), "bits", sum_flp_file, 0, 0},
	{XR_FLP + (1u << 24), "bits", sum_flp_file, 0, 0},
	{XR_FLP + (2u << 24), "bits", sum_flp_file, 0, 0},
	{XR_FLP + (3u << 24), "bits", sum_flp_file, 0, 0},
	{XR_TAPE, "bits2", sum_tape_file, 0, 0},
	{XR_CHIP + (0u << 24), "bits", sum_chip_stale, 0, 0},
	{XR_CHIP + (1u << 24), "bits", sum_chip_stale, 0, 0},
	{XR_CHIP + (2u << 24), "bits", sum_chip_stale, 0, 0},
	{XR_CHIP + (3u << 24), "bits", sum_chip_stale, 0, 0},
	// the Debugger's flags: a hit, a step, the memory map, what of its breakpoints there is to
	// look for, the heat map
	{XR_COMP, "sysflag", NULL, 0, 3},	// flgBRK, flgDBG, flgMAP
	{XR_COMP, "sysflag", NULL, 10, 1},	// flgIBRK
	{XR_COMP, "sysflag", NULL, 16, 2},	// flgHEAT, flgCOND
	{XR_COMP, "sysflag", NULL, 20, 2},	// flgBRKPRE, flgBRKMEM
	{XR_COMP, "sysflag", NULL, 23, 1},	// flgBRKIO
	// the Debugger's list of TSConf's DMAs: each start is tickTotal, the process's count
	{XR_COMP, "tsconf", NULL, offsetof(Computer, tsconf.dmalog) - offsetof(Computer, tsconf), sizeof(((Computer*)0)->tsconf.dmalog)},
	// the Z80's F, a copy of flags[] made when someone reads AF (the Debugger, on one side)
	{XR_CPU, "regs", NULL, offsetof(xreg32, l), 1},
	{XR_GSCPU, "regs", NULL, offsetof(xreg32, l), 1},
	// the Debugger's Step Out: a RET it counts down to stops the emulation, not the machine
	{XR_CPU, "regs", NULL, 63 * sizeof(xreg32) + offsetof(xreg32, ih), sizeof(((xreg32*)0)->ih)},
	{XR_CPU, "flags", NULL, 56, 1},
	{XR_GSCPU, "regs", NULL, 63 * sizeof(xreg32) + offsetof(xreg32, ih), sizeof(((xreg32*)0)->ih)},
	{XR_GSCPU, "flags", NULL, 56, 1},
	// flgNMIOK, flgINTOK: the recorder's. compExec() clears the main CPU's; the GS's stays from its
	// first INT on, and no load takes it (cpu_state_flags)
	{XR_CPU, "flags", NULL, 52, 2},
	{XR_GSCPU, "flags", NULL, 52, 2},
	// the DACs' queue as played and the copper run so far move with this side's sound rate
	{XR_NEXT, "snd", NULL, offsetof(xNextState, snd.out) - offsetof(xNextState, snd),
		sizeof(((xNextState*)0)->snd) - (offsetof(xNextState, snd.out) - offsetof(xNextState, snd))},
	{XR_NEXT, "copT", NULL, 0, sizeof(((xNextState*)0)->copT)},
	{0, NULL, NULL, 0, 0}
};

// A record of bytes with no names: the print sees its length alone, so a change of what they
// mean raises its number here. 0: a record of fields
static int ext_raw_ver(unsigned id) {
	switch (id) {
		case XR_RAMS: case XR_MAP: case XR_RAY:
		case XR_TS:		// the chip after the fields
		case XR_FDCP: case XR_FDCI: case XR_TRDB:
			return 1;
	}
	return (xr_slot(id, XR_FM, 4) >= 0) ? 1 : 0;
}

// a field's name and size into the print, and what of it the sum leaves out
static void ext_print_field(const szxField* f) {
	unsigned long long h = x_mix64(*ext_print, f->key, strlen(f->key) + 1);
	unsigned size = (unsigned)f->size;
	h = x_mix64(h, &size, 4);
	for (int i = 0; sum_skip[i].key; i++) {
		if ((sum_skip[i].id != ext_print_id) || strcmp(sum_skip[i].key, f->key)) continue;
		unsigned w[3] = {sum_skip[i].mask ? sum_skip[i].mask() : 0, (unsigned)sum_skip[i].off, (unsigned)sum_skip[i].len};
		h = x_mix64(h, w, sizeof(w));
	}
	*ext_print = h;
}

// a field into the sum, what sum_skip leaves out of it zeroed (a field is under 64K)
static unsigned long long sum_field(unsigned long long h, unsigned id, const unsigned char* key, size_t k, const unsigned char* val, size_t len) {
	static unsigned char buf[0x10000];
	const unsigned char* src = val;
	for (int i = 0; sum_skip[i].key; i++) {
		if ((sum_skip[i].id != id) || (strlen(sum_skip[i].key) != k) || memcmp(sum_skip[i].key, key, k)) continue;
		if (src == val) {
			memcpy(buf, val, len);
			src = buf;
		}
		if (sum_skip[i].mask) {
			if (len < 4) continue;
			unsigned w;
			memcpy(&w, buf, 4);
			w &= ~sum_skip[i].mask();
			memcpy(buf, &w, 4);
		} else if (sum_skip[i].off + sum_skip[i].len <= len) {
			memset(buf + sum_skip[i].off, 0, sum_skip[i].len);
		}
	}
	return x_mix64(h, src, len);
}

// a name's letter for a log: printable, or '?'
static char sum_part_char(unsigned char c) {
	return ((c >= 0x20) && (c < 0x7f)) ? (char)c : '?';
}

// a record's letters as a name, its trailing blanks gone
static void sum_part_name(unsigned id, char* out) {
	int n = 0;
	for (int i = 0; i < 4; i++) {
		const unsigned char c = (id >> (i * 8)) & 0xff;
		out[i] = sum_part_char(c);
		if (c != ' ') n = i + 1;
	}
	out[n] = 0;
}

static int ext_next(const unsigned char* ext, size_t len, size_t* pos, unsigned* id, const unsigned char** p, size_t* n);
static const unsigned char* ext_of_file(const unsigned char* file, size_t len, size_t* extlen);

// a record's fields (or its raw bytes) into the hash, each into part besides
static unsigned long long ext_sum_rec(unsigned long long h, int at, unsigned id, const unsigned char* p, size_t n, szxSumPart part, void* user) {
	const unsigned long long seed = X_MIX_SEED;
	char rec[5] = "";
	h = x_mix64(h, (const unsigned char*)&id, 4);
	if (part) sum_part_name(id, rec);
	// a record of fields, or of raw bytes (MAP, RAY, TS's chip index, FDCP...): both
	// walk as fields where they parse, the raw ones whole
	size_t q = 0;
	int fields = 1;
	while (q < n) {
		size_t k = p[q];
		if ((q + 1 + k + 2 > n) || (q + 1 + k + 2 + rd_word(p + q + 1 + k) > n)) {
			fields = 0;
			break;
		}
		q += 1 + k + 2 + rd_word(p + q + 1 + k);
	}
	if (!fields || (q != n)) {
		h = x_mix64(h, p, n);
		if (part) part(user, at, rec, "", x_mix64(seed, p, n));
		return h;
	}
	for (q = 0; q < n;) {
		size_t k = p[q];
		size_t len = rd_word(p + q + 1 + k);
		const unsigned char* val = p + q + 1 + k + 2;
		h = x_mix64(h, p + q, 1 + k + 2);
		h = sum_field(h, id, p + q + 1, k, val, len);
		if (part) {
			char key[256];
			for (size_t i = 0; i < k; i++)
				key[i] = sum_part_char(p[q + 1 + i]);
			key[k] = 0;
			part(user, at, rec, key, sum_field(seed, id, p + q + 1, k, val, len));
		}
		q += 1 + k + 2 + len;
	}
	return h;
}

// a record a file and a sum make otherwise: the machine's name, the card, the ESP, the fm
// (a blob or the sum's part of it), carried names, the GS's RAM past 512K and its
// DMA (the times; no record at all while it is only looked for)
static int ext_rec_unlike(unsigned id) {
	return (id == XR_MACH) || (id == XR_SDCD) || (id == XR_ESP) || (id == XR_LINK) || (id == XR_FRGN)
		|| (id == XR_GSRAM) || (id == XR_GSDMA) || (xr_slot(id, XR_FM, 4) >= 0);
}

// the machine's records as a sum makes them, walked; fileLike: those a file makes otherwise left out
static unsigned long long ext_sum_walk(Computer* comp, unsigned long long h, szxSumPart part, void* user, int fileLike) {
	static szxBuf b = {NULL, 0, 0, 0};
	int recs = 0;
	b.len = 0;
	b.fail = 0;
	ext_for_sum = 1;
	szx_ext_save(&b, comp);
	ext_for_sum = 0;
	if (b.fail) return h ^ 0xfa11;
	size_t pos = sizeof(szx_ext_tag);
	unsigned id;
	const unsigned char* p;
	size_t n;
	while (ext_next(b.data, b.len, &pos, &id, &p, &n))
		if (!fileLike || !ext_rec_unlike(id)) h = ext_sum_rec(h, recs++, id, p, n, part, user);
	return h;
}

// The records as a file has them, field by field into the hash, less the host's (see
// ext_for_sum, sum_skip). The RAM is the caller's, the GS's past 512K too
unsigned long long szx_ext_sum(Computer* comp, unsigned long long h, szxSumPart part, void* user) {
	return ext_sum_walk(comp, h, part, user, 0);
}

unsigned long long szx_ext_print(Computer* comp) {
	static szxBuf b = {NULL, 0, 0, 0};
	unsigned long long h = X_MIX_SEED;
	b.len = 0;
	b.fail = 0;
	ext_for_sum = 1;
	ext_print = &h;
	szx_ext_save(&b, comp);
	ext_print = NULL;
	ext_for_sum = 0;
	return h;
}

void szx_ext_sum_own(Computer* comp, szxSumPart part, void* user) {
	ext_sum_walk(comp, 0, part, user, 1);
}

void szx_ext_sum_file(Computer* comp, const unsigned char* file, size_t len, szxSumPart part, void* user) {
	size_t extlen;
	const unsigned char* ext = ext_of_file(file, len, &extlen);
	if (!ext) return;
	static szxBuf b = {NULL, 0, 0, 0};
	size_t pos = 0;
	unsigned id;
	const unsigned char* p;
	size_t n;
	int recs = 0;
	while (ext_next(ext, extlen, &pos, &id, &p, &n)) {
		if (ext_rec_unlike(id)) continue;
		if (id == XR_TAPE) {		// as a sum makes it
			Tape tape = *comp->tape;
			fld_get(&tape, fld_tape, p, n);
			ext_tape_for_sum(&tape);
			b.len = 0;
			b.fail = 0;
			rec_fields(&b, XR_TAPE, &tape, fld_tape);
			if (b.fail || (b.len < 8)) continue;
			p = b.data + 8;
			n = b.len - 8;
		}
		ext_sum_rec(0, recs++, id, p, n, part, user);
	}
}

void (*szx_esp_save)(Computer*, szxBuf*) = NULL;
void (*szx_esp_load)(Computer*, const unsigned char*, size_t) = NULL;

// --- reading ---

// the records of the creator data, one at a time; 0 at the end
static int ext_next(const unsigned char* ext, size_t len, size_t* pos, unsigned* id, const unsigned char** p, size_t* n) {
	if (*pos + 8 > len) return 0;
	*id = rd_dword(ext + *pos);
	*n = rd_dword(ext + *pos + 4);
	*p = ext + *pos + 8;
	if (*n > len - *pos - 8) return 0;
	*pos += 8 + *n;
	return 1;
}

int szx_ext_card_on(const unsigned char* ext, size_t len) {
	size_t pos = 0;
	unsigned id;
	const unsigned char* p;
	size_t n;
	int on = 0;
	while (ext_next(ext, len, &pos, &id, &p, &n)) {
		if (id != XR_SDCD) continue;
		szxCard* c = (szxCard*)malloc(sizeof(szxCard));
		if (!c) return 1;		// not read: taken as named
		ext_card_load(c, p, n);
		on = c->on;
		free(c);
	}
	return on;
}

// the creator data of a file in memory, NULL when it is no file of ours. Only
// the head of a file may be there: MACH comes first, and that is what is read.
static const unsigned char* ext_of_file(const unsigned char* file, size_t len, size_t* extlen) {
	if ((len < 16 + 36) || memcmp(file, "ZXST", 4)) return NULL;
	if (rd_dword(file + 8) != BID('C','R','T','R')) return NULL;
	size_t n = rd_dword(file + 12);
	if (n > len - 16) n = len - 16;
	if (n < 36) return NULL;
	return szx_ext_find(file + 16 + 36, n - 36, extlen);
}

// the core's name and the machine's id, out of a MACH record
static void ext_mach(const unsigned char* ext, size_t len, char* core, size_t csize, char* mac, size_t msize) {
	size_t pos = 0;
	unsigned id;
	const unsigned char* p;
	size_t n;
	if (csize) core[0] = 0;
	if (msize) mac[0] = 0;
	while (ext_next(ext, len, &pos, &id, &p, &n)) {
		if (id != XR_MACH) continue;
		size_t a = strnlen((const char*)p, n);
		if (a < n) {
			snprintf(core, csize, "%s", (const char*)p);
			snprintf(mac, msize, "%.*s", (int)strnlen((const char*)p + a + 1, n - a - 1), (const char*)p + a + 1);
		}
		return;
	}
}

// the RAM a file's Robik had, 0 if it does not say (a file of before, another machine)
int szx_ext_ram_size(const unsigned char* file, size_t len) {
	size_t extlen;
	size_t pos = 0;
	unsigned id;
	const unsigned char* p;
	size_t n;
	const unsigned char* ext = ext_of_file(file, len, &extlen);
	while (ext && ext_next(ext, extlen, &pos, &id, &p, &n)) {
		if ((id == XR_RAMS) && (n >= 4)) return (int)rd_dword(p);
	}
	return 0;
}

int szx_ext_hardware(const unsigned char* file, size_t len) {
	size_t extlen;
	char core[64];
	const unsigned char* ext = ext_of_file(file, len, &extlen);
	if (!ext) return SNAP_HW_UNKNOWN;
	ext_mach(ext, extlen, core, sizeof(core), NULL, 0);
	HardWare* hw = core[0] ? findHardware(core) : NULL;
	return hw ? SNAP_HW_CORE + hw_snap_id(hw) : SNAP_HW_UNKNOWN;
}

void szx_machine_of(const char* name, char* id, size_t idsize) {
	unsigned char buf[0x1000];	// the creator block comes first, MACH first in it
	char core[64];
	size_t extlen;
	FILE* file = fopen(name, "rb");
	if (idsize) id[0] = 0;
	if (!file) return;
	size_t n = fread(buf, 1, sizeof(buf), file);
	fclose(file);
	const unsigned char* ext = ext_of_file(buf, n, &extlen);
	if (ext) ext_mach(ext, extlen, core, sizeof(core), id, idsize);
}

const unsigned char* szx_ext_find(const unsigned char* data, size_t len, size_t* extlen) {
	if ((len < sizeof(szx_ext_tag)) || memcmp(data, szx_ext_tag, sizeof(szx_ext_tag))) return NULL;
	if (extlen) *extlen = len - sizeof(szx_ext_tag);
	return data + sizeof(szx_ext_tag);
}

// The tape and the drives are put in by the program after the load, so what
// they were doing is kept here until it has: szx_ext_media() applies it.
static unsigned char* ext_held = NULL;
static size_t ext_held_len = 0;

// the same as EXT_TAKE below for a struct with megabytes of data after its
// head: the copy is on the heap and only the head is copied, which is all the
// table reaches
static void* ext_take_head(const void* obj, size_t head, const szxField* tab, const unsigned char* p, size_t n) {
	void* tmp = malloc(head);
	if (!tmp) return NULL;
	memcpy(tmp, obj, head);
	fld_get(tmp, tab, p, n);
	return tmp;
}

// a field table taken into a copy of the object, so a caller can pick the
// members it wants out of bit fields that hold settings too
#define EXT_TAKE(type, obj, tab, p, n) \
	type tmp_; memcpy(&tmp_, (obj), sizeof(type)); fld_get(&tmp_, (tab), (p), (n));

// fast: the board has the Next's flgFAST
static void ext_cpu_into(CPU* cpu, const unsigned char* p, size_t n, int fast) {
	EXT_TAKE(CPU, cpu, fld_cpu, p, n)
	int i;
	memcpy(cpu->regs, tmp_.regs, sizeof(cpu->regs));
	for (i = 0; cpu_state_flags[i] >= 0; i++)
		cpu->flags[cpu_state_flags[i]] = tmp_.flags[cpu_state_flags[i]];
	cpu->flgFAST = fast && tmp_.flgFAST;
	cpu->intrq = tmp_.intrq;
	cpu->inten = tmp_.inten;
}

static void ext_comp(Computer* comp, const unsigned char* p, size_t n) {
	bool sys[32];
	int i;
	double mul = comp->hwMul;
	memcpy(sys, comp->sysflag, sizeof(sys));
	memset(&comp->tsbus, 0, sizeof(comp->tsbus));		// an older file has none
	fld_get(comp, fld_comp, p, n);
	fld_get(comp, fld_comp_ts, p, n);
	// of the shared flags only the machine's own; the rest are the debugger's
	// and the settings'
	for (i = 0; i < 32; i++) {
		int k = 0;
		while ((comp_state_flags[k] >= 0) && (comp_state_flags[k] != i)) k++;
		if (comp_state_flags[k] < 0) comp->sysflag[i] = sys[i];
	}
	// a file's bools: 0 or 1, as a flag picks a register by its value (pentevo.c's ROM bit)
	unsigned char* fb = (unsigned char*)comp->flag;
	for (i = 0; i < (int)sizeof(comp->flag); i++) fb[i] = !!fb[i];
	fb = (unsigned char*)comp->sysflag;
	for (i = 0; i < (int)sizeof(comp->sysflag); i++) fb[i] = !!fb[i];
	// the frames since reset, which run-ahead takes % its keep by: not negative
	if (comp->frmCount < 0) comp->frmCount = 0;
	if (comp->hw->id == HW_TSLAB) ts_dma_snap_check(comp);
	// the board's own turbo, set from its port or a turbo step, through what works out the
	// timings: one of the range the steps take (0.1..8)
	double was = comp->hwMul;
	int debt = comp->waitDebt;
	int paid = comp->waitPaid;
	comp->hwMul = mul;
	if ((was >= 0.1) && (was <= 8)) compSetHwTurbo(comp, was);
	// a turbo change runs the core's init, which drops the debt the snapshot carries
	comp->waitDebt = debt;
	comp->waitPaid = paid;
	comp->hw->mapMem(comp);
}

// After the core has paged from its ports: a page it did not put back is set
// plainly, ram or rom, which is all a window paged from a port of its own is.
// The Robik's map is its flags' and nothing else: with its shadow RAM off in the
// settings, a snapshot that had the page in comes back with the ROM, as on a board
// without the page.
static void ext_map(Computer* comp, const unsigned char* p, size_t n) {
	int i;
	if (n < 256 * 5) return;
	if (comp->hw->id == HW_ROBIK) return;
	for (i = 0; i < 256; i++) {
		int type = p[i * 5];
		int num = (int)rd_dword(p + i * 5 + 1);
		MemPage* pg = &comp->mem->map[i];
		if ((pg->type == type) && (pg->num == num)) continue;
		if ((type == MEM_RAM) || (type == MEM_ROM))
			memSetBank(comp->mem, i, type, num, MEM_256, NULL, NULL, NULL);
	}
}

// the dots a saved draw time may hold: under one settled, a slow tick's few at most
#define SZX_DOTS_HELD	64
static void ext_vid(Computer* comp, const unsigned char* p, size_t n) {
	Video* vid = comp->vid;
	memset(&vid->tsbus, 0, sizeof(vid->tsbus));
	EXT_TAKE(Video, vid, fld_vid, p, n)
	fld_get(&tmp_, fld_vid_ts, p, n);
	// the times the ray steps by, the screen page and TSConf's line set, as the drawing keeps them
	long long dot = vid->nsPerDotFixed;
	if ((tmp_.nsDrawFixed < 0) || (tmp_.nsDrawFixed >= dot * SZX_DOTS_HELD)) tmp_.nsDrawFixed = 0;
	// saved walked (vid_unlazy): the calm a dot at most, the fraction owed under a ns
	if (tmp_.nsCalmFixed > dot) tmp_.nsCalmFixed = dot;
	if ((tmp_.nsOwedFixed < 0) || (tmp_.nsOwedFixed >= NS_TO_FIXED(1))) tmp_.nsOwedFixed = 0;
	tmp_.vidPage &= 0xff;
	tmp_.tsconf.layNext &= 1;
	vid->intLINE = tmp_.intLINE;
	vid->intDMA = tmp_.intDMA;
	vid->intFRAME = tmp_.intFRAME;
	vid->intlen = tmp_.intlen;
	vid->nsDrawFixed = tmp_.nsDrawFixed;
	vid->clkFixed = tmp_.nsDrawFixed;	// saved settled: the dot short of whole is all there is
	vid->nsOwedFixed = tmp_.nsOwedFixed;
	// saved between two steps, where a step's time is all handed out; the reset before
	// the load may have left some (an Evo's turbo waits for its clock's edge)
	vid->stepFixed = 0;
	vid->nsCalmFixed = tmp_.nsCalmFixed;
	vid->time = tmp_.time;
	vid->flash = tmp_.flash;
	vid->vidPage = tmp_.vidPage;
	vid->brdcol = tmp_.brdcol;
	vid->nextbrd = tmp_.nextbrd;
	vid->inten = tmp_.inten;
	vid->fcnt = tmp_.fcnt;
	vid->atrbyte = tmp_.atrbyte;
	vid->fntbyte = tmp_.fntbyte;
	vid->snowLow = tmp_.snowLow;
	vid->snowBank = tmp_.snowBank;
	vid->rbInkL = tmp_.rbInkL;
	vid->rbPapL = tmp_.rbPapL;
	vid_set_int_pos(vid, tmp_.intp.x, tmp_.intp.y);
	vid->intsize = tmp_.intsize;
	vid->scrsize = tmp_.scrsize;
	vid->idx = tmp_.idx;
	memcpy(&vid->tsconf, &tmp_.tsconf, sizeof(vid->tsconf));
	vid->tsbus = tmp_.tsbus;
	tsu_reset(vid);			// not in the file: the line being drawn comes out whole
	memcpy(vid->line, tmp_.line, sizeof(vid->line));
	memcpy(vid->linb, tmp_.linb, sizeof(vid->linb));
	if (tmp_.vmode != vid->vmode)
		vid_set_mode(vid, tmp_.vmode);
	vid->tslKey = -1;	// vmode/nogfx set behind tslUpdatePorts' back
}

static void ext_chip_load(Computer* comp, int n, const unsigned char* p, size_t len) {
	aymChip* chip = ts_chip(comp->ts, n);
	int i;
	if (!chip || (chip->type == SND_NONE)) {
		xlog(XLG_FILE, XLL_INFO, "szx: the snapshot has a sound chip %i, this machine has none", n + 1);
		return;
	}
	EXT_TAKE(aymChip, chip, fld_chip, p, len)
	// the registers the way a port writes them, so whatever follows from them
	// is set; then the generators where they were
	for (i = 0; i < 16; i++)
		ay_poke_reg(chip, i, tmp_.reg[i]);
	memcpy(chip->reg, tmp_.reg, sizeof(chip->reg));
	aymChan* dst[5] = {&chip->chanA, &chip->chanB, &chip->chanC, &chip->chanN, &chip->chanE};
	aymChan* src[5] = {&tmp_.chanA, &tmp_.chanB, &tmp_.chanC, &tmp_.chanN, &tmp_.chanE};
	for (i = 0; i < 5; i++) {
		unsigned mute = dst[i]->mute;
		int peak = dst[i]->levpk;
		// a period to divide by (the registers' when the file's is none); a place past it wraps
		if (src[i]->per < 1) src[i]->per = dst[i]->per;
		if (src[i]->cnt < 0) src[i]->cnt = 0;
		*dst[i] = *src[i];
		dst[i]->mute = mute;
		dst[i]->levpk = peak;
	}
	chip->eForm = tmp_.eForm;
	chip->tickAcc = tmp_.tickAcc;
	chip->pendNs = tmp_.pendNs;
	chip->wait = tmp_.wait;
	chip->blk_fm = tmp_.blk_fm;
	chip->curReg = tmp_.curReg;
	chip->fm_stale = 0;		// the fm the file has, or the machine's own from its reset
}

static void ext_fm_load(Computer* comp, int n, const unsigned char* p, size_t len) {
	void* fm = NULL;
	int size;
	if (len < 4) return;
	size = ts_state_range(comp->ts, n, &fm);
	if (!fm || (size <= 0)) return;
	if (((size_t)size != rd_dword(p)) || ((size_t)size > len - 4)) {
		xlog(XLG_FILE, XLL_INFO, "szx: fm state of another size, the fm half starts over");
		return;
	}
	ts_state_capture(comp->ts);		// the other chips' as they are
	memcpy(fm, p + 4, size);
	ts_state_restore(comp->ts);
}

static void ext_fdc(Computer* comp, const unsigned char* p, size_t n) {
	FDC* fdc = comp->dif->fdc;
	int xfer = fdc->xfer;
	fdc->xfer = -1;			// stays so in the copy if the file has none
	FDC* t = (FDC*)ext_take_head(fdc, offsetof(FDC, slst), fld_fdc, p, n);
	fdc->xfer = xfer;
	if (!t) return;
	fdc->irq = t->irq;
	fdc->drq = t->drq;
	fdc->dir = t->dir;
	fdc->mr = t->mr;
	fdc->block = t->block;
	fdc->side = t->side;
	fdc->step = t->step;
	fdc->mfm = t->mfm;
	fdc->crchi = t->crchi;
	fdc->slow = t->slow;
	fdc->ram = t->ram;
	fdc->intr = t->intr;
	fdc->trk = t->trk;
	fdc->sec = t->sec;
	fdc->data = t->data;
	fdc->com = t->com;
	fdc->state = t->state;
	fdc->tmp = t->tmp;
	fdc->wdata = t->wdata;
	fdc->tdata = t->tdata;
	// bytedelay is the HD bit's (fdc_set_hd), not the file's
	fdc->crc = t->crc;
	fdc->fcrc = t->fcrc;
	memcpy(fdc->buf, t->buf, sizeof(fdc->buf));
	fdc->fmode = t->fmode;
	fdc->cnt = t->cnt;
	// Kept as the file has them within a revolution, as a rollback's STATE must: a step's
	// lateness leaves wait and tns a piece below 0 (fdcSync), a write's hold stops within a step
	// below 0. Past it hold would outlast tns's cap, and a byte would wait for good
	fdc->wait = (t->wait < -FDC_TURN_MOST) ? -FDC_TURN_MOST : t->wait;
	fdc->tns = (t->tns < -FDC_TURN_MOST) ? -FDC_TURN_MOST
		: (t->tns > FDC_TNS_MOST) ? FDC_TNS_MOST : t->tns;	// as fdcSync leaves it
	fdc->hold = (t->hold < -FDC_TURN_MOST) ? -FDC_TURN_MOST
		: (t->hold > FDC_TURN_MOST) ? FDC_TURN_MOST : t->hold;
	fdc->xcnt = t->xcnt;
	fdc->pos = t->pos;
	fdc->hlt = t->hlt;
	fdc->hut = t->hut;
	fdc->srt = t->srt;
	memcpy(fdc->comBuf, t->comBuf, sizeof(fdc->comBuf));
	fdc->comCnt = t->comCnt;
	fdc->comPos = t->comPos;
	memcpy(fdc->resBuf, t->resBuf, sizeof(fdc->resBuf));
	fdc->resCnt = t->resCnt;
	fdc->resPos = t->resPos;
	// an older file's read hands the CPU the whole field
	fdc->xfer = (t->xfer >= 0) ? t->xfer : t->cnt;
	fdc->scnt = (t->scnt < 0) ? 0 : t->scnt;	// an index into the Format's list
	fdc->sr0 = t->sr0;
	fdc->sr1 = t->sr1;
	fdc->sr2 = t->sr2;
	fdc->sr3 = t->sr3;
	free(t);
	// a buffer's place and what is left of it, inside its 8 bytes
	if ((fdc->comPos < 0) || (fdc->comPos > (int)sizeof(fdc->comBuf))) fdc->comPos = 0;
	if (fdc->comCnt < 0) fdc->comCnt = 0;
	if (fdc->comCnt > (int)sizeof(fdc->comBuf) - fdc->comPos) fdc->comCnt = (int)sizeof(fdc->comBuf) - fdc->comPos;
	if ((fdc->resPos < 0) || (fdc->resPos > (int)sizeof(fdc->resBuf))) fdc->resPos = 0;
	if (fdc->resCnt < 0) fdc->resCnt = 0;
	if (fdc->resCnt > (int)sizeof(fdc->resBuf) - fdc->resPos) fdc->resCnt = (int)sizeof(fdc->resBuf) - fdc->resPos;
	// the bytes left of a sector: no more than the longest a command sets
	if ((fdc->cnt < -1) || (fdc->cnt > flp_seclen(8))) fdc->cnt = 0;
	if ((fdc->xfer < -1) || (fdc->xfer > flp_seclen(8))) fdc->xfer = 0;
	// the selected drive, out of the system register
	if (comp->dif->type == DIF_BDI)
		fdc->flp = fdc->flop[comp->dif->sys & 3];
}

int szx_ext_session = 0;

// carried: the disk in it came out of the file, so it is unsaved where the
// one saved was
static void ext_flp(Floppy* flp, const unsigned char* p, size_t n, int carried) {
	Floppy* t = (Floppy*)ext_take_head(flp, offsetof(Floppy, path), fld_flp, p, n);
	if (!t) return;
	if (carried) flp->changed = t->changed;
	if (szx_ext_session) {		// a session's STATE: the host's drive, and the tab of one with no disk in
		flp->trk80 = t->trk80;
		flp->doubleSide = t->doubleSide;
		if (!flp->insert) flp->protect = t->protect;
	}
	flp->motor = t->motor;
	flp->virt = t->virt;
	flp->door = t->door;
	flp->index = t->index;
	flp->dwait = t->dwait;
	flp->trk = (t->trk > 127) ? 127 : t->trk;	// 256 tracks: a damaged file stays in them
	flp->field = t->field;
	// the head over the track and the turns it made, as an index into the track and its weak copies
	flp->pos = ((t->pos >= 0) && (t->pos < flp->trklen)) ? t->pos : 0;
	flp->revs = (t->revs >= 0) ? t->revs : 0;
	flp->bootLeft = 0;		// one the file shows comes after (XR_TRDB)
	free(t);
}

// a card's places in its buffers, as the card itself keeps them: a command's bytes, the
// response, the data packet (-1 waiting for its token, up to its 515th byte) and what goes
// out (pos up to len, inside the buffer); out of them the card is idle
static void ext_sdc_check(SDCard* c) {
	// an argument byte goes to arg[6 - argCnt]: while one is awaited, 1..6 of them are left
	if (c->argCnt > sizeof(c->arg)) c->argCnt = 0;
	if ((c->state == SDC_WAIT) && (c->argCnt < 1)) c->state = SDC_FREE;
	if ((c->respPos > sizeof(c->resp)) || (c->respCnt > sizeof(c->resp) - c->respPos)) c->respPos = c->respCnt = 0;
	// a block written leaves its place past the last byte until the next one: kept, the sum has it
	const int most = (int)sizeof(c->buf.data) - (((c->state == SDC_READ) || (c->state == SDC_WRITE)) ? 1 : 0);
	if ((c->buf.pos < -1) || (c->buf.pos > most)) c->buf.pos = -1;
	if ((c->out.len < 0) || (c->out.len > (int)sizeof(c->out.data)) || (c->out.pos < 0) || (c->out.pos > c->out.len))
		c->out.pos = c->out.len = 0;
}

static void ext_ata(ATADev* ata, const unsigned char* p, size_t n) {
	if (!ata) return;
	EXT_TAKE(ATADev, ata, fld_ata, p, n)
	if (szx_ext_session) {		// a session's STATE: the host's, as the sum takes them
		ata->hasLBA = tmp_.hasLBA;
		ata->hasDMA = tmp_.hasDMA;
	}
	ata->idle = tmp_.idle;
	ata->standby = tmp_.standby;
	ata->sleep = tmp_.sleep;
	ata->dma = tmp_.dma;
	ata->inten = tmp_.inten;
	ata->intrq = tmp_.intrq;
	ata->lba = tmp_.lba;
	memcpy(&ata->buf, &tmp_.buf, sizeof(ata->buf));
	// a word's place in the sector buffer: it moves two bytes at a time from 0
	if ((ata->buf.pos >= HDD_BUFSIZE) || (ata->buf.pos & 1)) ata->buf.pos = 0;
	memcpy(&ata->reg, &tmp_.reg, sizeof(ata->reg));
}

static void ext_saa(saaChip* saa, const unsigned char* p, size_t n) {
	EXT_TAKE(saaChip, saa, fld_saa, p, n)
	saa->off = tmp_.off;
	saa->time = tmp_.time;
	saa->curReg = tmp_.curReg;
	memcpy(saa->chan, tmp_.chan, sizeof(saa->chan));
	memcpy(saa->noiz, tmp_.noiz, sizeof(saa->noiz));
	memcpy(saa->env, tmp_.env, sizeof(saa->env));
	saa_snap_check(saa);
}

// set when the card in the file is the other model: its CPU and RAM are not taken
static int gsOther = 0;

static void ext_gs(GSound* gs, const unsigned char* p, size_t n) {
	GSound tmp_;
	memcpy(&tmp_, gs, sizeof(GSound));
	tmp_.model = GS_ORIGINAL;		// a file from before the NeoGS has the original card
	fld_get(&tmp_, fld_gs, p, n);
	gs_dma_clear(gs);		// a record of its own says else (ext_gsdma)
	// the card is the setting's: a snapshot of the other one starts it afresh
	gsOther = (tmp_.model != gs->model);
	if (gsOther) {
		xlog(XLG_FILE, XLL_INFO, "szx: the General Sound in the snapshot is another model, the card is reset");
		gs_set_model(gs, gs->model);
		return;
	}
	gs->reset = tmp_.reset;
	gs->pb3_gs = tmp_.pb3_gs;
	gs->pb3_zx = tmp_.pb3_zx;
	gs->pbb_zx = tmp_.pbb_zx;
	gs->pstate = tmp_.pstate;
	gs->vol1 = tmp_.vol1;
	gs->vol2 = tmp_.vol2;
	gs->vol3 = tmp_.vol3;
	gs->vol4 = tmp_.vol4;
	gs->ch1 = tmp_.ch1;
	gs->ch2 = tmp_.ch2;
	gs->ch3 = tmp_.ch3;
	gs->ch4 = tmp_.ch4;
	gs->cfg0 = tmp_.cfg0;
	gs->pg2 = tmp_.pg2;
	gs->pg3 = tmp_.pg3;
	gs->vol4b5 = tmp_.vol4b5;
	gs->sctrl = tmp_.sctrl;
	gs->led = tmp_.led;
	gs->vol5 = tmp_.vol5;
	gs->vol6 = tmp_.vol6;
	gs->vol7 = tmp_.vol7;
	gs->vol8 = tmp_.vol8;
	gs->ch5 = tmp_.ch5;
	gs->ch6 = tmp_.ch6;
	gs->ch7 = tmp_.ch7;
	gs->ch8 = tmp_.ch8;
	// time owed is a fraction of an INT period either way; a file with more is not ours
	gs->due = ((tmp_.due > -GS_INT_UNITS) && (tmp_.due < GS_INT_UNITS)) ? tmp_.due : 0;
	gs->intDue = ((tmp_.intDue > 0) && (tmp_.intDue <= GS_INT_UNITS)) ? tmp_.intDue : GS_INT_UNITS;
	gs->rp0 = tmp_.rp0;
	gs_remap(gs);			// the page registers, which map memory as they say
}

static void ext_gsdma(Computer* comp, const unsigned char* p, size_t n) {
	GSound* gs = comp->gs;
	if (gs->model != GS_NEOGS) return;
	GSound tmp_ = *gs;
	fld_get(&tmp_, fld_gsdma, p, n);
	gs->dmaMod = tmp_.dmaMod & 7;
	gs->dmaOn = tmp_.dmaOn ? 1 : 0;
	gs->dmaLatch = tmp_.dmaLatch;
	gs->dmaAdr = tmp_.dmaAdr & GS_DMA_ADR_REG;
	gs->dmaLook = (tmp_.dmaLook > GS_DMA_LOOK) ? GS_DMA_LOOK : tmp_.dmaLook;
	int left = (tmp_.dmaFree > 0) && (tmp_.dmaFree <= GS_DMA_READY_MAX);
	gs->dmaFree = left ? ext_ns(comp) + tmp_.dmaFree : 0;
	left = left && (tmp_.dmaReady > 0) && (tmp_.dmaReady <= tmp_.dmaFree);
	gs->dmaReady = left ? ext_ns(comp) + tmp_.dmaReady : 0;
}

// What the last file left for after its load - its card, its media's state - goes
// before any other is read: a file without our record has neither.
void szx_ext_forget(void) {
	free(ext_held);
	ext_held = NULL;
	ext_held_len = 0;
	memset(&szxCardLast, 0, sizeof(szxCardLast));
}

int szx_ext_load(Computer* comp, const unsigned char* ext, size_t len) {
	size_t pos = 0;
	unsigned id;
	const unsigned char* p;
	size_t n;
	int ray = -1;
	int esp = 0;
	int zifi = 0;
	char core[64];
	char mac[256];
	szx_ext_forget();
	// The ports, the flags and the video mean what they mean on one core only:
	// a 128K snapshot of ours run on a Pentagon takes the sound chips and no more.
	ext_mach(ext, len, core, sizeof(core), mac, sizeof(mac));
	int same = !strcmp(core, comp->hw->name);
	if (!same)
		xlog(XLG_FILE, XLL_INFO, "szx: taken on %s, run on %s: only the sound chips' own state is carried over",
			core[0] ? core : "?", comp->hw->name);
	szx_media_tape_ours(-1);
	while (ext_next(ext, len, &pos, &id, &p, &n)) {
		int idx;
		if ((id == XR_TAPE) && comp->tape) {	// where the tape stands, on any machine
			Tape tape = *comp->tape;
			tape.block = -1;
			fld_get(&tape, fld_tape, p, n);
			if (tape.block >= 0) szx_media_tape_ours(tape.block);
		}
		if ((id == XR_LINK) && (n > 2)) {
			szx_media_link(p[0], p[1], p + 2, n - 2);	// any machine's: a name is a name
			continue;
		}
		if ((id == XR_FRGN) && (n >= 2)) {
			szx_media_foreign(p[0], p[1], (n > 2) && (p[2] & 1));
			continue;
		}
		if (!same && (xr_slot(id, XR_CHIP, 4) < 0) && (xr_slot(id, XR_FM, 4) < 0) && (id != XR_TS))
			continue;
		switch (id) {
			case XR_CPU: ext_cpu_into(comp->cpu, p, n, ext_is_next(comp) && comp->next->ks3); break;
			case XR_COMP: ext_comp(comp, p, n); break;
			case XR_VID: ext_vid(comp, p, n); break;
			case XR_MAP: ext_map(comp, p, n); break;
			case XR_PAL:
				if (ext_own_palette(comp)) fld_get(comp->vid, fld_vid_pal, p, n);
				break;
			case XR_RAY: if (n >= 4) ray = (int)rd_dword(p); break;
			case XR_NEXT:
				if (ext_is_next(comp)) {
					int vmode = comp->next->vmode;
					comp->next->v.live = NXV_LIVE_ANEW;	// left so: the file's nxVideo is of another size
					fld_get(comp->next, fld_next, p, n);
					if (comp->next->ks3) fld_get(comp->next, fld_next_ks3, p, n);
					next_snap_loaded(comp, vmode);
				}
				break;
			// after NEXT: a change of its video timing sets the clock's rate anew
			case XR_NCLK: fld_get(comp, fld_nclk, p, n); break;
			case XR_RTC:
				if (ext_is_next(comp)) {
					fld_get(comp->rtc, fld_rtc, p, n);
					comp->rtc->ptr &= 0x3f;		// one of its 64 registers, as the chip wraps it
				}
				break;
			case XR_SDCD:
				if (ext_is_next(comp)) ext_card_load(&szxCardLast, p, n);
				break;
			case XR_ESP:
				if ((ext_is_next(comp) || comp->zifi->on) && szx_esp_load) szx_esp_load(comp, p, n);
				esp = 1;
				break;
			case XR_ZIFI:
				zifi = ext_zifi(comp, p, n);
				break;
			case XR_VCLK: {
				Video* vid = comp->vid;
				// whole dots to a tick at this machine's rate (comp_update_timings)
				int whole = (comp->nsPerTickFixed > 0) && !(comp->nsPerTickFixed % vid->nsPerDotFixed);
				fld_get(vid, fld_vclk, p, n);
				if (!whole) vid->tickWhole = 0;	// the file's only where it holds here too
				// the dot short of whole, in the range VID's is kept in
				if ((vid->clkFixed < 0) || (vid->clkFixed >= vid->nsPerDotFixed * SZX_DOTS_HELD)) vid->clkFixed = 0;
				break;
			}
			case XR_TS:
				if (n > 0) {
					EXT_TAKE(TSound, comp->ts, fld_ts, p, n - 1)
					aymChip* cur = ts_chip(comp->ts, p[n - 1]);
					comp->ts->mute_l = tmp_.mute_l;
					comp->ts->mute_r = tmp_.mute_r;
					comp->ts->r_stat = tmp_.r_stat;
					if (cur) comp->ts->curChip = cur;
				}
				break;
			case XR_BEEP:
				fld_get(comp->beep, fld_beep, p, n);
				// the wave the beeper makes of itself is never on (bcReset), whatever the file says
				comp->beep->perH = comp->beep->perL = 0;
				comp->beep->pcount = 0;
				break;
			case XR_SAA:
				if (comp->saa && comp->saa->enabled) ext_saa(comp->saa, p, n);
				break;
			case XR_SDRV:
				if (comp->sdrv && (comp->sdrv->type != SDRV_NONE)) fld_get(comp->sdrv, fld_sdrv, p, n);
				break;
			case XR_DIF:
				if (comp->dif && (comp->dif->type != DIF_NONE)) {
					EXT_TAKE(DiskIF, comp->dif, fld_dif, p, n)
					comp->dif->sys = tmp_.sys;
					comp->dif->bootAsk = 0;
				}
				break;
			case XR_FDC:
				if (comp->dif && (comp->dif->type != DIF_NONE)) ext_fdc(comp, p, n);
				break;
			case XR_FDCP:
				if (comp->dif && (comp->dif->type != DIF_NONE) && (n >= 5) && ((int)rd_dword(p) >= 0)) {
					dif_plan_set(comp->dif, (int)rd_dword(p));
					comp->dif->fdc->idle = p[4] & 1;
					comp->dif->fdc->seekend = (p[4] >> 1) & 1;
					if (n >= 6) comp->dif->fdc->flp = comp->dif->fdc->flop[p[5] & 3];
					if ((comp->dif->type == DIF_P3DOS) && ((n < 7) || !p[6]))
						upd_plan_v0(comp->dif->fdc);
					if ((comp->dif->type == DIF_BDI) && ((n < 8) || !p[7]))
						vg_plan_v0(comp->dif->fdc);
				}
				break;
			case XR_IDE:
				if (comp->ide && (comp->ide->type != IDE_NONE)) {
					unsigned char slave = 0;
					fld_get(comp->ide, fld_ide, p, n);
					fld_get(&slave, fld_ide_sel, p, n);
					comp->ide->curDev = slave ? comp->ide->slave : comp->ide->master;
				}
				break;
			case XR_SMNV:
				if (comp->ide && comp->ide->smuc.nv) {
					fld_get(comp->ide->smuc.nv, fld_nv, p, n);
					comp->ide->smuc.nv->adr &= NV_SIZE - 1;	// inside its 2 KB, as the chip wraps it
				}
				break;
			case XR_SDC:
				if (comp->sdc) {
					const int lock = comp->sdc->lock;	// the user's, as their card is
					fld_get(comp->sdc, fld_sdc, p, n);
					if (!szx_ext_session) comp->sdc->lock = lock;
					ext_sdc_check(comp->sdc);
				}
				break;
			case XR_DIV: ext_div(comp, p, n); break;
			case XR_ZC: ext_zc(comp, p, n); break;
			case XR_GS:
				if (comp->gs && comp->gs->enable) ext_gs(comp->gs, p, n);
				break;
			case XR_GSDMA:
				if (comp->gs && comp->gs->enable && !gsOther) ext_gsdma(comp, p, n);
				break;
			case XR_GSCPU:
				if (comp->gs && comp->gs->enable && !gsOther) ext_cpu_into(comp->gs->cpu, p, n, 0);
				break;
			case XR_GSRAM:
				if (comp->gs && comp->gs->enable && !gsOther) ext_gs_ram(comp->gs, p, n);
				break;
			case XR_FDCI:
				if (comp->dif && (comp->dif->type == DIF_P3DOS)) {
					FDC* fdc = comp->dif->fdc;
					for (size_t k = 0; (k + 4 <= n) && (k / 4 < sizeof(fdc->slst) / sizeof(fdc->slst[0])); k += 4)
						upd_form_id(fdc, (int)(k / 4), p + k);
				}
				break;
			case XR_FLP + (0u << 24): case XR_FLP + (1u << 24):
			case XR_FLP + (2u << 24): case XR_FLP + (3u << 24):
			case XR_TAPE:
			case XR_TRDB:
				break;		// held until the media are in, below
			default:
				if ((idx = xr_slot(id, XR_CHIP, 4)) >= 0) {
					ext_chip_load(comp, idx, p, n);
				} else if ((idx = xr_slot(id, XR_FM, 4)) >= 0) {
					ext_fm_load(comp, idx, p, n);
				} else if ((idx = xr_slot(id, XR_DCD, 2)) >= 0) {
					if (comp->div->model) {
						SDCard* card = comp->div->card[idx];
						SDCard keep = *card;	// what names its medium is not the file's
						fld_get(card, fld_sdc, p, n);
						card->image = keep.image;
						card->file = keep.file;
						card->vfat = keep.vfat;
						card->capacity = keep.capacity;
						card->maxlba = keep.maxlba;
						if (!szx_ext_session) card->lock = keep.lock;
						card->sdhc = keep.sdhc;
						card->spec = 1;
						ext_sdc_check(card);
					}
				} else if ((idx = xr_slot(id, XR_ATA, 2)) >= 0) {
					if (comp->ide && (comp->ide->type != IDE_NONE))
						ext_ata(idx ? comp->ide->slave : comp->ide->master, p, n);
				} else if (id != XR_MACH) {
					xlog(XLG_FILE, XLL_DEBUG, "szx: record %.4s of a newer build skipped", (const char*)&id);
				}
				break;
		}
	}
	// the Next's DMA, once NCLK has put its clock back
	if (same && ext_is_next(comp)) nx_dma_snap_check(comp);
	// the step FDC and FDCP left, one of the plan's; out of it, or in no table's plan, the command ends
	if (same && comp->dif && comp->dif->fdc->plan) {
		FDC* fdc = comp->dif->fdc;
		int steps = dif_plan_steps(comp->dif);
		if ((fdc->pos < 0) || (fdc->pos >= steps)) {
			fdc->plan = NULL;
			fdc->pos = 0;
		}
	}
	// the Beta's HLD is every drive's motor: an older file kept the selected one's alone
	if (same && comp->dif && (comp->dif->type == DIF_BDI))
		vg_hld(comp->dif->fdc, comp->dif->fdc->flp->motor);
	// an Evo's file without its ZiFi: the AVR as it starts, and no interrupt of its asked for
	if (same && !zifi && hw_takes_zifi(comp->hw)) zifi_absent(comp);
	// a file with no ESP record: none was fitted, or the file is older than the record
	if (same && !esp && (ext_is_next(comp) || comp->zifi->on) && szx_esp_load) szx_esp_load(comp, NULL, 0);
	ext_held = same ? (unsigned char*)malloc(len ? len : 1) : NULL;
	if (ext_held) {
		memcpy(ext_held, ext, len);
		ext_held_len = len;
	}
	// the ray last: the mode and the INT position above decide what a dot is
	if (same && (ray >= 0)) {
		int frame = comp->vid->intFRAME;
		int length = comp->vid->intlen;
		vid_set_ray(comp->vid, ray);
		comp->vid->intFRAME = frame;
		comp->vid->intlen = length;
		if (comp->hw->id == HW_TSLAB) ts_bus_snap_check(comp, 1);
		return 1;
	}
	if (same && (comp->hw->id == HW_TSLAB)) ts_bus_snap_check(comp, 0);
	return 0;
}

// What the tape and the drives were doing, once the program has put the media
// back. A medium that did not come back keeps what loading it set.
void szx_ext_media(Computer* comp, int carried, int tape_from) {
	size_t pos = 0;
	unsigned id;
	const unsigned char* p;
	size_t n;
	szx_media_clear();		// the images carried in the file are in by now
	if (!ext_held) return;
	while (ext_next(ext_held, ext_held_len, &pos, &id, &p, &n)) {
		int idx;
		if ((id == XR_TAPE) && tape_from && (comp->tape->blkCount || (tape_from == SZX_TAPE_SESSION))) {
			Tape* tape = comp->tape;
			EXT_TAKE(Tape, tape, fld_tape, p, n)
			// == : run out, as tapNextBlock leaves it
			if ((tmp_.block < 0) || (tmp_.block > tape->blkCount)) continue;
			tape->on = tmp_.on;
			tape->rec = tmp_.rec;
			tape->isData = tmp_.isData;
			tape->wait = tmp_.wait;
			tape->armed = tmp_.armed;
			tape->tail = tmp_.tail;
			tape->userStop = tmp_.userStop;
			tape->autoPlay = tmp_.autoPlay;
			tape->alien = tmp_.alien;
			tape->detectLastTick = tmp_.detectLastTick;
			tape->detectLastPc = tmp_.detectLastPc;
			memcpy(tape->detectRegs, tmp_.detectRegs, sizeof(tape->detectRegs));
			tape->detectReads = tmp_.detectReads;
			tape->detectAlien = tmp_.detectAlien;
			tape->looseReads = tmp_.looseReads;
			tape->paused = tmp_.paused;
			tape->portReads = tmp_.portReads;
			tape->loaderReads = tmp_.loaderReads;
			tape->ldBase = tmp_.ldBase;
			tape->ldDir = tmp_.ldDir;
			tape->ldBlock = tmp_.ldBlock;
			tape->earBlock = tmp_.earBlock;
			tape->inPc = tmp_.inPc;
			tape->inFrame = tmp_.inFrame;
			tape->inUse = tmp_.inUse;
			tape->tickAcc = tmp_.tickAcc;
			tape->nsLazy = tmp_.nsLazy;
			tape->nsCalm = tmp_.nsCalm;
			tape->volPlay = tmp_.volPlay;
			tape->block = tmp_.block;
			// a signal of the block, or the place just past its last; a run-out tape plays no
			// block (one recording past its end goes into a block of its own)
			int sigs = (tmp_.block < tape->blkCount) ? (int)tape->blkData[tmp_.block].sigCount : 0;
			tape->pos = ((tmp_.pos >= 0) && (tmp_.pos <= sigs)) ? tmp_.pos : 0;
			if ((tmp_.block == tape->blkCount) && !tmp_.rec) tape->on = 0;
			tape->sigLen = tmp_.sigLen;
		} else if ((id == XR_DIF) && comp->dif && (comp->dif->type != DIF_NONE)) {
			// putting a disk in starts its door closing; the snapshot's had closed
			EXT_TAKE(DiskIF, comp->dif, fld_dif, p, n)
			comp->dif->doors = tmp_.doors;
		} else if ((idx = xr_slot(id, XR_FLP, 4)) >= 0) {
			if (comp->dif && (comp->dif->type != DIF_NONE))
				ext_flp(comp->dif->flp[idx], p, n, (carried >> idx) & 1);
		} else if ((id == XR_TRDB) && comp->dif) {
			ext_boot_load(comp, p, n);
		}
	}
	free(ext_held);
	ext_held = NULL;
	ext_held_len = 0;
}

// --- General Sound ---

// The GS block is the GS cpu and its ports, GSRP its ram in 32K pages: page n
// is what the page register maps at #8000 as n + 1 (0 is the rom), and the
// first 16K of page 0 is also at #4000. The spec stops at 512K; a GS of ours
// has 2M, and the pages past 14 go in our own data.

#define SZG_EILAST	1
#define SZG_HALTED	2
#define SZG_CUSTOMROM	64
#define SZG_PAGES	15		// a GS512's

void szx_rd_gs(Computer* comp, const unsigned char* p, size_t n) {
	GSound* gs = comp->gs;
	if (n < 46) return;
	if (!gs || !gs->enable) {
		xlog(XLG_FILE, XLL_INFO, "szx: the snapshot has a General Sound, this machine has it off");
		return;
	}
	CPU* cpu = gs->cpu;
	// the block is a classic card's: a NeoGS starts afresh, and our own record,
	// if the file has it, then puts its state back
	if (gs->model == GS_NEOGS) {
		gs_set_model(gs, GS_NEOGS);
		return;
	}
	if (p[10] & SZG_CUSTOMROM)
		xlog(XLG_FILE, XLL_INFO, "szx: custom GS rom not taken, the machine's own is used");
	gs->vol1 = p[2] & 0x3f;
	gs->vol2 = p[3] & 0x3f;
	gs->vol3 = p[4] & 0x3f;
	gs->vol4 = p[5] & 0x3f;
	gs->ch1 = p[6];
	gs->ch2 = p[7];
	gs->ch3 = p[8];
	gs->ch4 = p[9];
	gs_mix_moved();
	cpu->flgNOINT = (p[10] & SZG_EILAST) ? 1 : 0;
	cpu->flgHALT = (p[10] & SZG_HALTED) ? 1 : 0;
	szx_rd_regs(cpu, p + 11, 0);
	// 40: the GS's own T into its frame, 44: what is left of its INT, 45: the
	// BIT n,(HL) register - our GS counts its time its own way
	gsiowr(0, p[1], gs);
}

void szx_rd_gsrp(Computer* comp, const unsigned char* p, size_t n) {
	GSound* gs = comp->gs;
	unsigned char buf[MEM_32K];
	if (!gs || !gs->enable || (n < 3)) return;
	int page = p[2];
	int ok = (rd_word(p) & SZR_COMPRESSED) ? szx_inflate(p + 3, n - 3, buf, MEM_32K)
			: ((n - 3 >= MEM_32K) && memcpy(buf, p + 3, MEM_32K));
	if (!ok || ((page + 1) * MEM_32K > gs->mem->ramSize)) {
		xlog(XLG_FILE, XLL_WARN, "szx: GS ram page %i is broken or past its memory", page);
		return;
	}
	memcpy(gs->mem->ramData + page * MEM_32K, buf, MEM_32K);
}

void szx_wr_gs(szxBuf* b, szxBuf* d, Computer* comp) {
	GSound* gs = comp->gs;
	CPU* cpu = gs->cpu;
	int i;
	sb_byte(d, 1);				// a GS512, the biggest the spec has
	sb_byte(d, gs->rp0 & 0x1f);
	sb_byte(d, gs->vol1 & 0x3f);
	sb_byte(d, gs->vol2 & 0x3f);
	sb_byte(d, gs->vol3 & 0x3f);
	sb_byte(d, gs->vol4 & 0x3f);
	sb_byte(d, gs->ch1);
	sb_byte(d, gs->ch2);
	sb_byte(d, gs->ch3);
	sb_byte(d, gs->ch4);
	sb_byte(d, cpu->flgNOINT ? SZG_EILAST : (cpu->flgHALT ? SZG_HALTED : 0));
	szx_wr_regs(d, cpu);
	sb_dword(d, 0);
	sb_byte(d, 0);
	sb_byte(d, cpu->regWZh);
	sb_block(b, BID('G','S',0,0), d);
	for (i = 0; (i < SZG_PAGES) && ((i + 1) * MEM_32K <= gs->mem->ramSize); i++)
		szx_wr_page(b, d, BID('G','S','R','P'), i, gs->mem->ramData + i * MEM_32K, MEM_32K);
}

static void ext_gsdma_save(szxBuf* b, Computer* comp) {
	GSound gs = *comp->gs;
	int used = ext_print || gs.dmaMod || gs.dmaOn || gs.dmaAdr || (gs.dmaLatch != 0xff);
	if (!used && (ext_for_sum || !gs.dmaLook)) return;
	gs.dmaReady -= ext_ns(comp);
	gs.dmaFree -= ext_ns(comp);
	// done already; a sum leaves them out: two clocks may round them 1 ns apart
	if ((gs.dmaReady < 0) || ext_for_sum) gs.dmaReady = 0;
	if ((gs.dmaFree < 0) || ext_for_sum) gs.dmaFree = 0;
	rec_fields(b, XR_GSDMA, &gs, fld_gsdma);
}

// the GS's own state past the GS block: its cpu exactly, and its ram past 512K
static void ext_gs_save(szxBuf* b, Computer* comp) {
	GSound* gs = comp->gs;
	size_t mark;
	int i;
	rec_fields(b, XR_GS, gs, fld_gs);
	ext_gsdma_save(b, comp);
	rec_fields(b, XR_GSCPU, gs->cpu, fld_cpu);
	// a sum has the GS's RAM from np_checksum, all of it and with nothing to pack
	for (i = SZG_PAGES; !ext_for_sum && ((i + 1) * MEM_32K <= gs->mem->ramSize); i++) {
		rec_begin(b, XR_GSRAM, &mark);
		sb_byte(b, i);
		sb_deflate(b, gs->mem->ramData + i * MEM_32K, MEM_32K);
		rec_end(b, mark);
	}
}

static void ext_gs_ram(GSound* gs, const unsigned char* p, size_t n) {
	if (n < 2) return;
	int page = p[0];
	if ((page + 1) * MEM_32K > gs->mem->ramSize) return;
	unsigned char* dst = gs->mem->ramData + page * MEM_32K;
	if (n - 1 == MEM_32K) {
		memcpy(dst, p + 1, MEM_32K);
	} else if (!szx_inflate(p + 1, n - 1, dst, MEM_32K)) {
		xlog(XLG_FILE, XLL_WARN, "szx: GS ram page %i is broken", page);
	}
}
