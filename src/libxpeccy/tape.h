#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "defines.h"
#include "fileout.h"

// A tape tick is a T state of 3.5 MHz on every machine (TZX: 1 T = 1/3500000 s);
// ms, ns and wav samples are made into ticks at this rate, nowhere else.
#define TAPTPS		3500000		// ticks per second
#define TAPE_MS_TICKS	(TAPTPS / 1000)	// ticks per ms
#define TAPE_PAUSE_TICKS (TAPTPS / 5)	// a gap this long is the end of a block
#define TAPE_TAIL_TICKS  (TAPTPS / 10)	// run-out played after the last pulse
#define TAPE_RATE_BITS	32		// fraction bits of TAPE_TICKS_PER_NS
// ticks in one ns, rounded: a constant, so tapSync multiplies by no variable
#define TAPE_TICKS_PER_NS (((1LL << TAPE_RATE_BITS) * TAPTPS + 500000000) / 1000000000)
#define TAPE_GONE_TICKS	69888		// a frame of the port read, and never as a loader: it has gone
#define TAPE_LOOSE_READS 64		// loose reads in a frame that show a loader still there

// ZX spectrum signal timings, T
#define	PILOTLEN	2168
#define	SYNC1LEN	667
#define	SYNC2LEN	735
#define	SIGN0LEN	855
#define	SIGN1LEN	1710

// A pulse carries its level in bit 7 of TapeSignal.vol. A pause is marked by
// a volume at the middle, and still carries the level change that closes the
// pulse before it.
#define TAP_VOL_PAUSE(v)	(((v) == 0x80) || ((v) == 0x7f))
#define TAP_VOL_LEV(v)		(((v) & 0x80) ? 1 : 0)
#define TAP_PAUSE_VOL(lev)	((lev) ? 0x80 : 0x7f)
#define TAP_PULSE_VOL(lev)	((lev) ? 0xb0 : 0x50)

enum {
	TAPE_HEAD = 0,
	TAPE_DATA
};

#define	TAPE_TEXT_LEN	64	// room for a block label out of a tape image
#define	TAPE_NAME_LEN	10	// the name a standard header carries

// What a tape image may make: the base and so many signals a byte of the file, up to the top
// (tape_sigs_max). One block, a recorded one too, holds no more than a room of 256 MB, which
// 32 bits must find in one piece: a power of two, so a full block stays in the room it grew to.
#define TAPE_BLOCKS_MAX	(1 << 16)
#define TAPE_SIGS_BASE	(30LL << 20)
#define TAPE_SIGS_BYTE	32
#define TAPE_SIGS_TOP	(96LL << 20)
#define TAPE_BLOCK_SIGS	(32 << 20)
#define TAPE_SIG_MAX	(1 << 30)	// longest signal, ticks: what is left of one is counted in an int

// what a standard header says it carries (2nd byte of the block)
enum {
	TAPE_HT_NONE = -1,
	TAPE_HT_PROG = 0,
	TAPE_HT_NUMARR,
	TAPE_HT_CHRARR,
	TAPE_HT_CODE
};

typedef struct {
	unsigned breakPoint:1;
	unsigned stopMark:1;		// the image asks for the tape to stop here
	unsigned stop48:1;		// ...but only on a 48K
	unsigned hasBytes:1;		// block holds bytes, not just a signal
	unsigned textUtf8:1;		// text is UTF-8 (PZX), not 8-bit (TZX)

	int type;			// TAPE_HEAD / TAPE_DATA
	int htype;			// header: TAPE_HT_*
	unsigned char name[TAPE_NAME_LEN];	// header: the name, as the bytes it is - tokens and control codes included
	int dlen;			// header: length of the data block it announces
	int par1;			// header: LINE for a program, address for code, name for an array
	char text[TAPE_TEXT_LEN];	// what the image itself calls the block
	int size;
	long long ticks;		// how long it plays
} TapeBlockInfo;

typedef struct {
	unsigned int size;		// tape ticks
	unsigned char vol;
} TapeSignal;

typedef struct {
	unsigned breakPoint:1;
	unsigned stopMark:1;
	unsigned stop48:1;		// the image asks a 48K to stop the tape here (TZX #2A)
	unsigned hasBytes:1;
	unsigned isHeader:1;
	unsigned vol:1;
	unsigned pend14:1;		// TZX reader: a #14 is among the pending pulses
	unsigned data14:1;		// ... the only one, whole bytes, nothing after it: a data block if closed now
	unsigned ownLev:1;		// TZX reader: #15/#18/#19 levels in it, not to be set by the pause rule
	unsigned levSet:1;		// TZX reader: the level of its first pulse is set, by a #2B or a #19's pulse going on...
	unsigned levAt:1;		// ... to this
	unsigned textUtf8:1;		// text is UTF-8 (PZX), not 8-bit (TZX)

	int plen;
	int s1len;
	int s2len;
	int len0;
	int len1;
	int pdur;
	int dataPos;
	int sigCount;
	int pulses;			// signals not pauses, as blkAddPulse counts them (the TZX reader's pending block)
	int full;			// it could not grow: no signal goes in any more
	int time;			// how long it plays: whole seconds
	long long ticks;		// ...and exactly, for a sum over the tape
	int crc;
	int fileBlock;			// the first block of the tape's file that went into it (tape_file_block)
	int fileLast;			// ...and the last that put pulses in, not just a pause
	char text[TAPE_TEXT_LEN];
	TapeSignal* data;
} TapeBlock;

typedef struct {
	unsigned on:1;
	unsigned rec:1;
	unsigned isData:1;
	unsigned wait:1;
	unsigned blkChange:1;
	unsigned newBlock:1;
	int levRec;	// signal to tape
	unsigned oldRec:1;	// previous rec signal
	unsigned :0;		// the unit ends here on every compiler (szx_ext.c reads it raw)
	unsigned char speed;	// 95 to 105
	unsigned :0;		// ...and the next starts on a unit of its own (MSVC's does after a char)

	unsigned armed:1;	// play as soon as a loader outside the rom asks for the tape
	unsigned tail:1;	// playing out the level change the last pulse ends on
	unsigned is48:1;	// the machine is a 48K, for stop48
	unsigned mute:1;	// a playing tape is not heard (fast loading has it)
	unsigned userStop:1;	// stopped by hand: the automatics may not start it again
	unsigned autorew:1;	// play starts the tape over once it has run to the end
	unsigned inSet:1;	// the gui has the next tape of this one's set: auto play asks for it at the end
	unsigned wantNext:1;	// ...and has: the gui puts that tape in
	unsigned changed:1;	// blocks added, moved or taken out since the image was read or saved
	unsigned detectOn:1;	// auto play / stop: the tape follows how the tape port is read
	unsigned autoPlay:1;	// the automatics started it, not Play
	unsigned flash:1;	// flash loading is on: the rom trap reads the standard blocks
	int detectLastTick;
	int detectLastPc;
	unsigned char detectRegs[7];	// A B C D E H L at the last read
	int detectReads;	// reads in a row like a loader's, on a stopped tape
	int looseReads;		// on a playing tape: reads the loose test passed since detectAlien
	int detectAlien;	// on a playing tape: tick of the first read unlike a loader's since its last
	unsigned alien:1;	// ...and there has been one
	// where the last stop left the tape, for a play that finds it there
	struct {
		int ok;
		int block;
		int pos;
		int sigLen;
		unsigned char vol;
	} paused;
	int portReads;		// reads of the tape port, cleared by the one counting them per frame
	int loaderReads;	// those like a loader's on a playing tape, the same way
	int ldBase;		// a copy of LD-BYTES in ram flash loading answers for, -1: none
	int ldDir;		// its INC IX (+1) or DEC IX (-1)
	int ldBlock;		// the block its edge routine was last checked on
	int earBlock;		// the block a LD-BYTES asked for only part of, read by ear: -1 none
	int inPc;		// the last IN from the tape port looked at (zx_in_use)
	int inFrame;		// on which frame
	int inUse;		// and what it was

	long long tickAcc;		// ticks not played yet, same fraction
	int nsLazy;		// ns tapSync() was handed and has not made into ticks yet
	int nsCalm;		// nsLazy may grow up to this with no pulse ending
	unsigned char volPlay;
	int block;
	int pos;
	int sigLen;
	char* path;
	unsigned gen;		// new for each tape or name put in, or taken out: the same tape while it holds
	xFileStamp file;	// the file named, as it was when it held all of it: read to the end, or saved
	unsigned edits;		// moves with every change to its blocks
	char blkText[TAPE_TEXT_LEN];	// label the next blocks read in will get
	unsigned char blkUtf8;		// ...in UTF-8: tap_set_text() clears it, the PZX reader sets it
	TapeBlock tmpBlock;
	int blkCount;
	TapeBlock* blkData;
	int fileBlocks;		// the blocks of the file the reader numbered them by; 0: none did
	int* fileNext;		// a file with jumps, calls or loops: our block that plays after each of its own;
				// blkCount: none does, -1: it is never reached. NULL: a file without them
	int fileNexts;		// how many of the file's blocks fileNext has
	int full;		// a block could not be had: the reader stops

	unsigned xen:1;
	cbirq xirq;
	void* xptr;
} Tape;

// tape signal edge detector: a stream of samples in, level changes out. It
// tracks the recording's own centre line, so a dc offset or a level that
// drifts over the tape does not matter.
typedef struct {
	int lev;		// level the signal stands at now
	int first;		// the centre line has not been primed yet
	int shift;		// time constant of the averages: 1 << shift samples
	int dc;			// the centre line, 8 fraction bits
	int env;		// how far the signal usually swings from it
} TapeEdge;

void tape_edge_reset(TapeEdge*, int rate);
int tape_edge_step(TapeEdge*, int amp);		// !0 when the level changed

Tape* tape_create(cbirq, void*);
void tape_destroy(Tape*);

void tape_set_path(Tape*, const char*);

// The deck's tape as it is, the block being recorded too: for a netplay guest, when no file
// holds it. No format of a file's; the type a STATE names it by
#define TAPE_DECK_EXT	"xtap"
unsigned char* tape_pack(Tape*, size_t* len);		// malloc'd; NULL: too long to send
int tape_unpack(Tape*, const unsigned char*, size_t);	// into the deck, no name yet; 0: broken, the deck as it was

void tapEject(Tape*);
void tap_take_image(Tape* deck, Tape* img);
int tapPlay(Tape*);
int tapUserPlay(Tape*);
void tapRec(Tape*);
void tapStop(Tape*);
void tapUserStop(Tape*);
void tapStoreBlock(Tape*);		// what is being recorded becomes a block
void tapUnstoreBlock(Tape*);		// ...and back
void tapRewind(Tape*,int);
int tap_rewind_at_end(Tape*);
int tap_rewind_for(Tape*, int, int);
int tap_wind_on_for(Tape*, int, int);

void tap_sync_slow(Tape*,int);
// Time for the tape. Up to the end of the pulse it stands in, nothing but a
// count would change. At normal speed the ns are only added up. Whatever reads or moves
// where the tape stands calls tape_settle() first; the level (volPlay) is always right.
static inline void tapSync(Tape* tap, int ns) {
	if ((long long)tap->nsLazy + ns < tap->nsCalm) {
		tap->nsLazy += ns;
		return;
	}
	tap_sync_slow(tap, ns);
}
void tape_settle(Tape*);
int tape_sig_len(Tape*);
// where the tape stands, settled first
typedef struct {
	int block;
	int pos;
	int sigLen;
	long long tickAcc;
} TapePos;
TapePos tape_pos(Tape*);

// How long the block the tape is in has played, in tape ticks. The count goes on from the last
// call's pulse, so to ask it every frame costs what was played since; {0} to start with
typedef struct {
	const TapeSignal* data;
	int pos;
	long long ticks;	// of the pulses before pos
} TapeCount;
long long tape_played(Tape*, TapeCount*);
int tap_play_on(Tape*, int);
void tape_set_speed(Tape*, int);
void tapNextBlock(Tape*);
void tap_copy_pos(Tape*, const Tape*);
int tap_same_image(const Tape*, const Tape*);	// a position taken from one fits the other
// what a read of the tape port is, for tapDetectLoader
enum {
	TAPE_RD_OTHER = 0,
	TAPE_RD_EDGE,		// the rom's edge routine, or a copy's the trap answers for
	TAPE_RD_EAR,		// code in ram that tests the ear bit
	TAPE_RD_KEYS,		// a keyboard scan
};
void tapDetectLoader(Tape*, int tick, int pc, const unsigned char* regs, int inReg, int kind, int fromRam);
int tap_block_rom(TapeBlock*);
int tap_block_plain(TapeBlock*);	// whole bytes at about the ROM's speed: a TAP holds all of it
int tap_block_bytes(TapeBlock*);
int tap_block_image(TapeBlock*, unsigned char*);	// as a TAP has it, its length first: 2 + 0xffff bytes at most; 0: too long for one
void tap_detect_skipped(Tape*, int tick, int regB);
void tapArmPlay(Tape*);

TapeBlockInfo tapGetBlockInfo(Tape*,int);
int tapGetBlocksInfo(Tape*,TapeBlockInfo*);
int tapGetBlockData(Tape*,int,unsigned char*,int);
unsigned char tapGetBlockByte(TapeBlock*,int);

int tap_take_block(Tape*,TapeBlock*);	// onto the tape, 1 if it went; the caller clears the block after
long long tape_sigs_max(long long fsize);	// the signals an image of fsize bytes may make
void tape_set_caps(long long base, int block);	// tests: smaller caps, reached sooner; block a power of two
// The block as its file numbers it, as an .szx says it: every TZX block, every PZX block but
// PZXT, a TAP's, a WAV's 5 s piece; our own count when no file numbers the tape
#define TAPE_WAV_PIECE	(5 * TAPTPS)	// ticks: Spectaculator's piece of a wav (ZX-State, TAPE)
int tape_file_block(const Tape*, int block);	// blkCount: the file's count, run out
// ours for the file's number: the block that has its pulses, else the one the tape's flow
// reaches next; blkCount: run out; -1: a number past the file's end
int tape_block_of_file(const Tape*, int num);
// what a reader has pending, as the file numbers it
typedef struct {
	int first;		// the file's block it started at, -1: nothing is
	int last;		// ...the last that put pulses in, -1: none yet
	int pulses;		// its pulses, pauses left out
	int counted;		// ...counted up to this signal
	int was;		// the blocks there were before the step
} TapeNumber;
void tape_number_start(Tape*, TapeNumber*);
void tape_number_new(Tape*, TapeNumber*, int at);	// after the reader's step over the file's block at
void tape_number_each(Tape*);			// one to one, as a TAP
// where the tape stood as its flow came to a block of the file
typedef struct {
	int block;		// our blocks closed, -1: it never did
	int pulses;		// ...and the pulses pending
} TapeReach;
#define TAPE_FILE_NEXTS	(1 << 16)	// no more of them: an .szx says the number in 16 bits
void tape_number_flow(Tape*, const TapeReach*, int cnt);	// called once the whole file is read
void tap_set_text(Tape*,const char*);
void tapDelBlock(Tape*,int);
void tapSwapBlocks(Tape*,int,int);

void tapAddFile(Tape*,const char*,int,unsigned short,unsigned short,unsigned short,unsigned char*,int);	// type, length, param 1, param 2
TapeBlock makeTapeBlock(unsigned char*, int, int);

void blkClear(TapeBlock*);
void blkAddPulse(TapeBlock* blk, int len, int vol);
int blkAppendPulses(TapeBlock* dst, TapeBlock* src);	// src's after dst's: 1 if all went in
void blkAddPulseLev(TapeBlock* blk, int len, int lev);
void blkAddWave(TapeBlock*, int);
void blkAddByte(TapeBlock*, unsigned char, int, int);
void blkAddPause(TapeBlock*, int);

#ifdef __cplusplus
}
#endif
