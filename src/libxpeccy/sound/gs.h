#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "sndcommon.h"

#include "../cpu/cpu.h"
#include "../memory.h"

// gs stereo
enum {
	GS_MONO = 0,
	GS_12_34
};

// the card: X-Trade's General Sound, or NedoPC's NeoGS
enum {
	GS_ORIGINAL = 0,
	GS_NEOGS
};

#define GS_ROM_SIZE	MEM_32K		// the original card's ROM
#define GS_RAM_SIZE	MEM_2M		// the original card's 2M
#define NGS_ROM_SIZE	MEM_512K	// the NeoGS flash
#define NGS_RAM_SIZE	MEM_4M		// today's NeoGS: four 1M chips

// Time is counted in 1/120 of a nanosecond: a tick of every clock the cards
// run at (24, 20, 12, 10 MHz) and their INT period are whole numbers of it.
#define GS_UNITS_NS	120
#define GS_INT_UNITS	(1000000000LL * GS_UNITS_NS / 37500)	// INT at 37.5 kHz

// NeoGS GSCFG0 (#0F)
#define NGS_NOROM	0x01
#define NGS_RAMRO	0x02
#define NGS_8CHANS	0x04
#define NGS_EXPAG	0x08
#define NGS_CKSEL	0x30
#define NGS_PAN4CH	0x40
#define NGS_INV7B	0x80
#define NGS_CFG0_RESET	0x30
#define NGS_SCTRL_RESET	0x0b		// SCTRL (#11) after a reset

#define GS_DMA_ZX	1		// DMA_MOD: 1 ZX, 2 SD, 3 MP3
#define GS_DMA_LOOK	50		// frames: how long after the host's write the card may turn the DMA on
#define GS_DMA_READY_MAX	2000	// ns: a byte takes less at the card's slowest
// a byte's time in card clocks, and the T the card's CPU stands for it: the bus asked for,
// given and taken back, or another byte while it is still held (dma_access.v)
#define GS_DMA_CLK	8
#define GS_DMA_STALL	5
#define GS_DMA_MORE	2
#define GS_DMA_ACK	3		// a write with the bus free is taken this many clocks after it ends
#define GS_DMA_ADR_REG	0x3fffff	// the address: 22 bits in the registers,
#define GS_DMA_ADR_RAM	0x1fffff	// 21 in the sequencer (dma_sequencer.v), so the upper 2M are out of reach

typedef struct {
	unsigned enable:1;
	unsigned reset:1;

	CPU* cpu;
	Memory* mem;
	unsigned char* romGS;	// both images; the model's own is copied into mem
	unsigned char* romNGS;
	unsigned char pb3_gs;	// gs -> zx
	unsigned char pb3_zx;	// zx -> gs
	unsigned char pbb_zx;
	unsigned char rp0;
	unsigned char pstate;	// state register (d0, d7)
	int vol1,vol2,vol3,vol4;
	int ch1,ch2,ch3,ch4;
	int vol5,vol6,vol7,vol8;	// NeoGS
	int ch5,ch6,ch7,ch8;
	int stereo;
	int sep;		// stereo separation, as the PSG's: 100 apart, 0 mono
	int model;		// GS_ORIGINAL, GS_NEOGS
	// NeoGS
	unsigned char cfg0;	// GSCFG0
	unsigned char pg2, pg3;	// the pages at #8000 and #C000, as memmap.v takes them
	unsigned char vol4b5;	// bit 5 of the last VOL4 write (DAMNPORT2)
	unsigned char sctrl;
	unsigned char led;	// 1: lit
	// ZX-DMA (dma_zx.v): the host's #0000-#3FFF goes to the card's RAM
	unsigned char dmaMod;	// DMA_MOD: the module #1C-#1F are of
	unsigned char dmaOn;	// DMA_CST bit 7
	unsigned char dmaLatch;	// what the host's next read gets
	int dmaAdr;		// 22 bits, counted on by each byte
	long long dmaReady;	// the host's time (comp_ns) /WAIT holds its next byte to
	long long dmaFree;	// ...and the card's bus is free, never before dmaReady
	unsigned char dmaLook;	// the host's #0000-#3FFF is looked at: this many of its frame ends to go
	// time
	long long due;		// units owed to the CPU
	long long intDue;	// units to the next INT
	int tickUnits;		// units in a CPU tick
	// A loop the CPU turns in that changes nothing (gs_loop_at): its head, what the
	// CPU held there, and what was done since. Parked, the CPU waits at the head
	// while its time piles up in due (gsFlushMix).
	int lpHead;		// -1: none
	int lpT;		// T since the head
	unsigned char lpR;	// R at the head, the last time
	unsigned char lpDirty;	// a side effect since the head
	unsigned char lpPark;
	unsigned char lpStep;	// R of a turn
	unsigned char lpIff;	// IFF1 set at an instruction since the head
	unsigned char lpEi;	// ...in the loop's turn: they may take an INT, EI ... DI inside
				// one too (inten follows IFF1, so it says nothing past the head)
	int lpLen;		// T of a turn
	int lpWait;		// heads let go by, after a failed test
	int lpBack;		// the next wait
	xreg32 lpRegs[64];	// the registers and flags at the head
	bool lpFlags[64];
} GSound;

GSound* gsCreate();
void gsDestroy(GSound*);
void gsReset(GSound*);
void gsSync(GSound*, int);
void gsFlush(GSound*);		// the CPU run up to the time given
void gsFlushMix(GSound*);	// the same for the mix: a CPU parked in a loop stays parked
void gsSettle(GSound*);		// for a snapshot: time owed under an INT period
void gs_loop_forget(GSound*);	// the CPU or its memory was put somewhere new
sndPair gsVolume(GSound*);
// the same, kept in *kept until a channel, a volume or a setting moves; whoever writes
// the card's channels or volumes from outside gs.c says so with gs_mix_moved()
typedef struct {
	const void* gs;		// the card it is of; NULL: nothing kept
	unsigned stamp;
	int stereo, sep, model, cfg0;
	sndPair mix;
} gsKept;
sndPair gsVolumeKept(GSound*, gsKept*);
void gs_mix_moved(void);
int gsCheck(GSound*, int adr);	// #B3 or #BB, the card in
int gsWrite(GSound*, int, int);
int gsRead(GSound*, int, int*);
// ZX-DMA: the CPU run up to ns past the time given; then a byte for the host or from it
void gs_dma_run(GSound*, int ns);
// (more: right after another, the bus still held)
int gs_dma_rd(GSound*);
void gs_dma_wr(GSound*, int, int more);
void gs_dma_frame(GSound*);	// the host's frame ends
void gs_dma_drop(GSound*);	// a file puts another program in: a card left with the DMA on is reset
void gs_dma_clear(GSound*);	// as from the power
static inline int gs_dma_look(const GSound* gs) {return gs->enable && gs->dmaLook;}
static inline int gs_dma_on(const GSound* gs) {return gs_dma_look(gs) && gs->dmaOn;}
// the card's model: its image into the ROM space, its map, a reset
void gs_set_model(GSound*, int);
// the power comes on: the RAM empty, the card as it was made, from its reset
void gs_power_on(GSound*);
// an image was loaded: the model's own goes into the ROM space again
void gs_rom_refresh(GSound*);
// the memory map from the registers, after a snapshot put them back
void gs_remap(GSound*);

#ifdef __cplusplus
}
#endif
