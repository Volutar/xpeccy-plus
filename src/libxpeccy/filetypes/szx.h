#pragma once

// The parts of the zx-state reader and writer that live in more than one file.
// The entry points the rest of the program uses are in filetypes.h.

#include "../spectrum.h"

#ifdef __cplusplus
extern "C" {
#endif

// A medium the last loaded file links to or carries. The core does not open
// it: inserting a tape or a disk is the program's business (it asks before a
// changed disk is thrown out), so szx_media() hands the list over.
enum {
	SZX_MED_TAPE = 1,
	SZX_MED_BETA,
	SZX_MED_PLUS3
};

#define SZX_MEDIA_MAX	8

typedef struct {
	int kind;		// SZX_MED_*
	int drive;		// a disk's drive, from A
	int block;		// the tape's block, as its file numbers it (tape_file_block)
	int own;		// a file of ours: the tape's block by our own count; -1: another's
	int cylinder;		// where a drive's heads are
	int protect;		// a disk written protected
	char path[1024];	// the file linked to, empty for one carried
	char ext[16];		// a carried image's type, by extension
	int foreign;		// its name came with a file from elsewhere (our FRGN record)
	int nameless;		// ...which gave it none: this one was made up here
	unsigned char* data;	// ...and the image
	size_t size;
} szxMedia;

int szx_media(const szxMedia** list);
void szx_media_clear(void);
void szx_tape_put(Tape*, const szxMedia*);	// the tape where the file says (own, else block)
void szx_media_tape_ours(int block);		// from our record; -1: none, block is our count

// The Next's SD card as the last loaded file names it: the program mounts it, puts the
// folders a program from elsewhere stood in back on it, and compares the print
// (sdc_dir_print) - the card is never in the file.
#define SZX_PINS	4
#define SZX_CARD_CONTENT	0x02	// the record's flags: the print is of what the card holds
#define SZX_CARD_OWN		0x04	// ...the card was a program's own, System/Next held in memory
#define SZX_CARD_BASE		0x08	// ...laid out with System/Next first (vFat.baseFirst); before 2027.2 none was
typedef struct {
	int on;			// the file names a card
	int folder;		// ...a folder, not an image
	int own;		// ...a program's own (SZX_CARD_OWN): made again, the user's card set aside
	int baseFirst;		// ...laid out so (SZX_CARD_BASE): made again as it was, NextZXOS has in memory where files are
	unsigned long long print;	// what it held when saved (fat_dir_print), 0 unknown
	char path[4096];
	int pins;
	struct {
		char name[256];		// the folder's name in the card's root, UTF-8
		char host[4096];	// ...and where it is on the host (or the program's file), UTF-8
	} pin[SZX_PINS];
} szxCard;
const szxCard* szx_card(void);
// A netplay STATE's snapshot, read before any of it goes in: what of it this side would
// have to take from files of its own by the host's names - a tape or a disk named and not
// carried, the Next's SD card. SZXP_* bits, 0 none
#define SZXP_LINK	1
#define SZXP_CARD	2
int szx_session_peek(const unsigned char* buf, size_t len);
// a carried image's name as it was on the host, from our own record
void szx_media_link(int kind, int drive, const unsigned char* src, size_t n);

// An image to carry in the file being saved instead of only naming it: the
// tape's file as it is, a disk as the drive holds it (ext: its type; a +3
// disk is always a .dsk, the only image its block can be read as).
// The link set with szx_set_links stays, in our own record. Kept until the
// next call; the bytes are the caller's, read by szx_build.
typedef struct {
	const unsigned char* data;
	size_t size;
	char ext[8];
} szxCarry;
void szx_set_carry(const szxCarry* tape, const szxCarry* disks);	// disks: 4 or NULL
// the link of a medium being carried, NULL when it is only linked or not there
const char* szx_carried_link(int kind, int drive);
// The media of the file being saved whose names a file from elsewhere gave (bit 0-3 the
// drives, 4 the tape), said so in our FRGN record, and the same mask of those it gave no
// name; kept until the next call
void szx_set_foreign(int mask, int nameless);
int szx_foreign_of(int kind, int drive);
int szx_nameless_of(int kind, int drive);
// ...as the last file says, from that record (szx_ext.c)
void szx_media_foreign(int kind, int drive, int nameless);
// for a netplay STATE: every RAM page the checksum takes, past the model's own too
void szx_set_all_ram(int on);

// Our own data, in the creator block (szx_ext.c). find: where it starts in a
// creator block's own data, NULL when the block is someone else's.
const unsigned char* szx_ext_find(const unsigned char* data, size_t len, size_t* extlen);
int szx_ext_hardware(const unsigned char* file, size_t len);	// SNAP_HW_* of a file of ours
int szx_ext_ram_size(const unsigned char* file, size_t len);	// a Robik's RAM, 0: not said
// 1 when it stood the machine where in the frame it was, exactly
int szx_ext_load(Computer*, const unsigned char* ext, size_t len);
// set while a netplay STATE loads: an IDE drive's LBA and DMA are taken too
extern int szx_ext_session;
// on: a Next's card is saved by its file's name alone, without this side's folders (a STATE)
void szx_set_plain_card(int on);
void szx_ext_forget(void);	// the last file's card and media state dropped
int szx_ext_card_on(const unsigned char* ext, size_t len);	// it names a card (szxCard.on)
int szx_ext_can_save(Computer*);		// a machine the spec cannot name, but we can
// what the tape and the drives were doing, once the program has put the media
// of szx_media() back in; carried: a bit per drive whose disk came out of the
// file, which takes the saved one's "changed" too
enum {
	SZX_TAPE_NONE = 0,	// the tape in is not the snapshot's
	SZX_TAPE_IN,
	SZX_TAPE_SESSION	// a STATE's: taken with no blocks yet too, the host records onto it
};
void szx_ext_media(Computer*, int carried, int tape_from);
// the id of the running machine, written into the file with it
void szx_set_machine(const char* id);

// What a snapshot was taken with that the machine it went into lacks or has
// set otherwise. The load goes on regardless; the gui says so. A joystick, a
// mouse and a General Sound are only logged: writers put in whatever they
// were set to, used or not.
enum {
	SZN_RELATIVE = 1,	// a model we do not have, loaded on its nearest one
	SZN_TIMINGS = 2,	// early against late ULA timings
	SZN_ISSUE = 4,		// issue 2 against issue 3
	SZN_ULAPLUS = 8,
	SZN_AY = 16,
	SZN_BETA = 32,
	SZN_COVOX = 64,
	SZN_DEVICE = 128,	// one we do not emulate at all, switched on
	SZN_ZC = 256,		// a Z-Controller (szx_ext.c's record ZC)
	SZN_FULLER = 512	// a Fuller Box's AY
};
int szx_notes(void);		// SZN_* of the last load
void szx_note(int);		// ...one more of them, as the load goes

typedef struct szxBuf szxBuf;
void szx_ext_save(szxBuf*, Computer*);
// the machine's own records hashed, for comparing two sides of a netplay session; part (may
// be NULL): each field summed alone besides - the record's place in the walk, its letters,
// the field ("": raw)
typedef void (*szxSumPart)(void* user, int at, const char* rec, const char* key, unsigned long long h);
unsigned long long szx_ext_sum(Computer*, unsigned long long h, szxSumPart part, void* user);
// what those records are made of on this machine: their names and lengths, whatever they hold
// now. Two builds that make another number of it cannot run one session on this machine
unsigned long long szx_ext_print(Computer*);
// the same fields into part, of a file of ours (a netplay STATE) or of the machine, less the
// records the two make otherwise: what differs, a load did not take
void szx_ext_sum_file(Computer*, const unsigned char* file, size_t len, szxSumPart part, void* user);
void szx_ext_sum_own(Computer*, szxSumPart part, void* user);
// the tape's state as the snapshot's record has it, from one Tape to another of the same image
void szx_tape_copy(Tape* dst, const Tape* src);
// The Next's ESP-01, which the program runs outside the machine (xcore/esp.cpp): save adds
// its record's bytes, none when no module is fitted; load takes them back, or n = 0 from a
// file without the module. NULL: no such part.
extern void (*szx_esp_save)(Computer*, szxBuf*);
extern void (*szx_esp_load)(Computer*, const unsigned char*, size_t);

// the Z80's registers from F to IM, laid out alike in Z80R and GS (szx.c);
// swapaf: A before F
void szx_rd_regs(CPU*, const unsigned char*, int swapaf);
void szx_wr_regs(szxBuf*, CPU*);
void szx_wr_page(szxBuf*, szxBuf* body, unsigned id, int page, const unsigned char* src, size_t n);

// Saving in two steps: the file built in memory, its pages raw - quick, so it
// can be done while the machine is held - and then packed and written.
// szx_write() frees the buffer whatever happens.
int szx_build(Computer*, szxBuf*);
int szx_write(szxBuf*, const char* name);

// General Sound (szx_ext.c too)
void szx_rd_gs(Computer*, const unsigned char*, size_t);
void szx_rd_gsrp(Computer*, const unsigned char*, size_t);
void szx_wr_gs(szxBuf* file, szxBuf* body, Computer*);

// the buffer a file is written into
struct szxBuf {
	unsigned char* data;
	size_t len;
	size_t cap;
	int fail;
};

void sb_put(szxBuf*, const void*, size_t);
void sb_byte(szxBuf*, int);
void sb_word(szxBuf*, int);
void sb_dword(szxBuf*, unsigned);
void sb_block(szxBuf*, unsigned id, szxBuf* body);
int sb_deflate(szxBuf*, const unsigned char*, size_t);
void sb_free(szxBuf*);

#define SZR_COMPRESSED	1	// RAMP, ROM, GSRP, DMRP: the data is zlib
// DMMC (divMMC, Fuse's block; DMRP holds its 8K RAM pages as RAMP does 16K)
#define SZDM_EPROM_WP	1	// the EEPROM jumper closed
#define SZDM_PAGED	2	// the board's memory is in
#define SZDM_COMPRESSED	4	// the EEPROM is zlib

#define BID(a,b,c,d)	((unsigned)(a) | ((unsigned)(b) << 8) | ((unsigned)(c) << 16) | ((unsigned)(d) << 24))

static inline int rd_word(const unsigned char* p) {
	return p[0] | (p[1] << 8);
}

static inline unsigned rd_dword(const unsigned char* p) {
	return (unsigned)rd_word(p) | ((unsigned)rd_word(p + 2) << 16);
}

int szx_inflate(const unsigned char* src, size_t n, unsigned char* dst, size_t len);

#ifdef __cplusplus
}
#endif
