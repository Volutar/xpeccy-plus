#pragma once

// Non-zero while a frame that is going to be thrown away is running
// (xstate_run_frame: run-ahead, rewind). Breakpoints sit it out - a break in
// such a frame would fire twice - and so do the floppy / sd / hdd writers, whose
// media are outside the snapshot and would keep what such a frame wrote. It
// lives here rather than in xstate.h because those writers are handed a device,
// never a Computer.
extern int x_runahead;
// Bumped on every write to a medium those writers make. A snapshot taken
// before a write cannot be put back after it: the medium stays written.
extern unsigned x_media_writes;
// Set while a netplay frame runs on another side's input still guessed at: a write
// those writers would make is not made but counted, and the frame is run again once
// the input is known (xcore/npsync.cpp)
extern int x_media_spec;
extern unsigned x_media_wanted;

#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <time.h>

// File positions in 64 bits: long is 32 bits on Windows, and a disk image is
// bigger than 2G as often as not
static inline int x_fseek(FILE* file, long long pos, int whence) {
#ifdef _WIN32
	return _fseeki64(file, pos, whence);
#else
	return fseeko(file, (off_t)pos, whence);
#endif
}

static inline long long x_ftell(FILE* file) {
#ifdef _WIN32
	return _ftelli64(file);
#else
	return ftello(file);
#endif
}

// Emulated time is carried as 16.16 fixed point nanoseconds, and the `Fixed`
// suffix on a name means a value in that format rather than a plain count of
// nanoseconds. A whole ns is a coarse unit here - a ZX dot period is 142.857ns
// - so rounding per dot or per instruction biases the frame length, and doing
// it with llround() also costs speed: gcc emits an out-of-line CRT call for
// that at -O2.
#define NS_FIXED_BITS 16
#define NS_FIXED_ONE (1LL << NS_FIXED_BITS)
#define NS_TO_FIXED(ns) ((long long)(ns) << NS_FIXED_BITS)		// whole ns -> 16.16
#define FIXED_TO_NS(v) ((long long)(v) >> NS_FIXED_BITS)		// 16.16 -> whole ns
#define NSD_TO_FIXED(ns) ((long long)llround((ns) * (double)NS_FIXED_ONE))	// ns as a double -> 16.16

// compilation flags
#define USE_HOST_KEYBOARD	1

// interrupt types
enum {
	IRQ_BRK = 1,	// common: call deBUGa
	IRQ_STOP,	// emulator exit
	IRQ_PANIC,	// panic (stop if --panic)
	IRQ_VID_INT,	// video
	IRQ_VID_IEND,
	IRQ_VID_FRAME,
	IRQ_VID_HBLANK,
	IRQ_VID_VBLANK,
	IRQ_VID_LINE,	// tsconf
	IRQ_RZX_INT,
	IRQ_DMA,
	IRQ_NMI,	// NMI asked for: the machine decides what that means
	IRQ_CPU_SYNC,	// sync cpu ticks
	IRQ_CPU_HALT,	// enter halt cycle
	IRQ_CPU_ACK,	// = sync + set flgACK if interrupt (Z80)
	IRQ_CPU_RFSH,	// = sync + the refresh address is on the bus (Z80 M1 T4)
	IRQ_FDC,
	IRQ_FDC_RD,
	IRQ_FDC_WR,
	IRQ_FDD_RDY,	// fdd rdy signal changed
	IRQ_HDD_PRI,
	IRQ_KBD_DATA,	// ps/2 keyboard (zx evo)
	IRQ_TAP_0,	// tape
	IRQ_TAP_1,
	IRQ_TAP_BLK,
	IRQ_NMI_UP,	// the NMI button let go (IRQ_NMI is it going down)
	IRQ_WTP		// tsconf: a wait port asks (the AVR's ZiFi and RS-232)
};

typedef void(*cbirq)(int, void*);
// external data ports rd/wr
typedef int(*cbxrd)(int, void*);

// breakpoint type

enum {
	BRK_UNKNOWN = 0,
	BRK_IOPORT,
	BRK_CPUADR,
	BRK_MEMCELL,
	BRK_MEMRAM,
	BRK_MEMROM,
	BRK_MEMSLT,
	BRK_MEMEXT,
	BRK_IRQ,
	BRK_HBLANK,
	BRK_COND,		// global condition, not bound to an address
	BRK_MEMDIV		// a divMMC's EEPROM or SRAM byte (not the Next's: that one is in its RAM)
};

// 16/32-bits reg

#ifdef WORDS_BIG_ENDIAN
	#define PAIR(p,h,l) union{uint16_t p; struct {uint8_t h; uint8_t l;};}
	#define reg16(_w,_h,_l) union{uint16_t _w; struct{uint8_t h; uint8_t l;};}
	#define reg32(_i,_w,_h,_l) union{uint32_t _i; struct{uint16_t _i##h; PAIR(_w,_h,_l);};}
#else
	#define PAIR(p,h,l) union{uint16_t p; struct {uint8_t l; uint8_t h;};}
	#define reg16(_w,_h,_l) union{uint16_t _w; struct{uint8_t _l; uint8_t _h;};}
	#define reg32(_i,_w,_h,_l) union{uint32_t _i; struct{reg16(_w,_h,_l); uint16_t _i##h;};}
#endif

typedef PAIR(w,h,l) xpair;
typedef reg32(i,w,h,l) xreg32;
typedef reg16(w,h,l) xreg16;

// memory size
#define MEM_256	(1<<8)
#define MEM_512	(1<<9)
#define MEM_1K	(1<<10)
#define MEM_2K	(1<<11)
#define MEM_4K	(1<<12)
#define MEM_8K	(1<<13)
#define MEM_16K	(1<<14)
#define MEM_32K	(1<<15)
#define MEM_64K	(1<<16)
#define MEM_128K	(1<<17)
#define MEM_256K	(1<<18)
#define MEM_512K	(1<<19)
#define MEM_1M	(1<<20)
#define MEM_2M	(1<<21)
#define MEM_4M	(1<<22)
// not a size: a core that can also have three rows of 256K out of four (Profi)
#define MEM_768K	(1<<25)
// not a size: the 64K of this core is 48K of RAM, the rest of the address space ROM
// (ZX 48K, ALF); a machine file says 48 for it
#define MEM_48K	(1<<26)

// Nonzero freezes the host clock the machine sees (its RTC, the power-on ram
// pattern) at this time_t, so two runs can be compared byte for byte.
extern long long xhost_time_fixed;
unsigned int xhost_seed(void);
// The time the machine's clocks read (CMOS, DS1307, the ATM2's keyboard controller), as
// localtime() gives it: a netplay session's (xhost_session_start), --bench's frozen
// one, or the host's. Into out; NULL when the host cannot say.
struct tm* xhost_tm(struct tm* out);
// localtime() and gmtime() into the caller's tm, so two threads never share one
struct tm* x_localtime(time_t, struct tm* out);
struct tm* x_gmtime(time_t, struct tm* out);
// days from 1970-01-01 of a civil date (H. Hinnant's algorithm; ds1307.c)
long long days_from_civil(long long y, int m, int d);
