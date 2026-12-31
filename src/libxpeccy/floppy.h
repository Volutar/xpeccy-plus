#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "defines.h"
#include "fileout.h"

#define TRKLEN_DD	6250
#define TRKLEN_HD	17700
// disk type
#define DISK_TYPE_TRD	1

// error
enum {
	ERR_MANYFILES = 1,
	ERR_NOSPACE,
	ERR_SHIT,
	ERR_SIZE
};

// step direction
enum {
	FLP_BACK = 0,
	FLP_FORWARD
};

typedef struct {
	unsigned char mark;	// f8/fb
	unsigned char size;	// code 0..3
	unsigned short pos;	// position in track
} xSecPos;

typedef void(*cbflpirq)(int, void*);

// A weak sector: bits on the disk that read differently each time. An image
// keeps a few reads of it; one is served per revolution, in turn.
typedef struct {
	int pos;		// its first data byte on the track
	int len;		// bytes in one read
	int copies;
	int made;		// the reads after the first are made up: the image kept one
	unsigned char* data;	// copies x len
} flpWeak;

typedef struct {
	unsigned char byte[TRKLEN_HD];
	unsigned char field[TRKLEN_HD];
	int map[256];		// position of sector n = 1+
	// What an image file said of the track beyond its bytes, dropped once the
	// track is written: its weak sectors, and its block as the file held it,
	// to be saved back the same
	flpWeak* weak;
	int nweak;
	unsigned char* raw;
	int rawlen;
	int rawfmt;		// FLP_RAW_*: the format raw is in
} flpTrack;

// what a track's raw block is: only the format it came from writes it back
enum {
	FLP_RAW_DSK = 1,	// a DSK track block, its Track-Info included
	FLP_RAW_HFE1,		// a side's bit cells from an HFE v1, v2, v3
	FLP_RAW_HFE2,
	FLP_RAW_HFE3
};

// A netplay guest's drive is the host's (flp_own_keep), and stays so after the session while
// the host's disk is in: a game that plays on needs it
enum {
	FLP_OWN_LIVE = 0,	// the user's own
	FLP_OWN_HELD,		// the host's, in a session
	FLP_OWN_NEXT		// the session is over: the user's back with the disk out, or another in
};
enum {FLP_80 = 1, FLP_DS = 2, FLP_RO = 4};

typedef struct {
	unsigned trk80:1;	// fdd is 80T
	unsigned doubleSide:1;	// fdd is DS
	unsigned motor:1;	// fdd motor is on
	unsigned virt:1;	// fdd is virtual
	unsigned fitted:1;	// a drive is on the cable at all
	unsigned insert:1;	// disk inserted
	unsigned door:1;	// door closed (auto close some time after insert)
	unsigned protect:1;	// disk is write protected
	unsigned changed:1;	// disk is changed
	unsigned index:1;	// disk index impulse

	int dwait;		// delay between disk inserting and door closing
	unsigned rd:1;
	unsigned wr:1;

	cbflpirq xirq;		// send signal to fdc
	void* xptr;

	int id;
	unsigned char trk;
	unsigned char field;
	int pos;
	int revs;		// revolutions seen: which read of a weak sector is under the head
	int trklen;		// 12500 HD, 6250 DD
	unsigned bootLeft;	// track 0: the sectors of bootTrk not yet read, bit 0 sector 1; 0: it is not shown
	unsigned bootTwice;	// ...and which of them the DOS reads once more than the program
	unsigned char bootSecs;	// the file's sectors, 32 at most
	unsigned char bootCyl;	// where it is shown until the head steps off: 0 (side 0 only), or a cylinder past the image
	unsigned char own;	// FLP_OWN_*
	unsigned char ownKind;	// the user's drive while own is set: FLP_80 | FLP_DS | FLP_RO
	char* path;
	unsigned gen;		// new for each disk or name put in, or taken out: the same disk while it holds
	int cyls;		// cylinders the inserted image holds, 0 when blank or unknown
	int wcyls;		// cylinders up to the last one a controller wrote on since the disk went in
	unsigned writes;	// moves with every change to the disk
	xFileStamp file;	// the file named, as it was when it held the whole disk: read to the end, or saved
	int hfe;		// the HFE version (1-3) the disk was read from, 0 another image
	unsigned char hfeHead[0x1a];	// and that file's header: sides, rate, RPM, encodings
	// A boot file shown to the controller for one load, in no way in data: two sides of one
	// cylinder, for the disk of bootGen (trdosboot.c)
	flpTrack* bootTrk;
	unsigned bootGen;
	// 256 tracks in an allocation of their own, past what xstate keeps of the
	// drive: a disk read elsewhere goes in by this pointer
	flpTrack* data;
} Floppy;

Floppy* flpCreate(int, cbflpirq, void*);
void flp_own_keep(Floppy*);
void flp_own_end(Floppy*);
int flp_own_kind(const Floppy*);	// the user's own drive: FLP_80 | FLP_DS | FLP_RO
void flp_set_kind(Floppy*, int kind);
void flp_user_kind(Floppy*, int mask, int kind);	// the user sets the bits of mask, in the drive and in their own
void flpDestroy(Floppy*);

void flp_set_path(Floppy*, const char*);
void flp_set_hd(Floppy*, int);
void flp_sync(Floppy*, int);

void flp_insert(Floppy*, const char*);
void flp_eject(Floppy*);
void flp_take_disk(Floppy* flp, Floppy* disk);
int flp_trk0(Floppy*);		// the head is at track 0, as the drive's sensor says
// Shows the boot file. twice: a sector (from 0) that is read once for nothing, -1 none.
// Returns the place, logical track << 8 | sector from 0; -1: there is none
int flp_boot_show(Floppy*, const unsigned char* data, int secs, int twice, int dside);
int flp_boot_shown(const Floppy*);
const unsigned char* flp_boot_sector(const Floppy*, int n);	// one shown, from 0
// Shown as a snapshot had it: what is still to be read, and read twice. 0: it does not go there
int flp_boot_put(Floppy*, const unsigned char* data, int secs, int cyl, unsigned left, unsigned twice);
void flp_boot_read(Floppy*, int hd, int sec);	// the controller has read that sector
void flp_door(Floppy*, int open);	// opened or shut on the disk in, which stays
int flp_door_open(Floppy*);

unsigned char flpRd(Floppy*, int);
void flpWr(Floppy*, int, unsigned char);
int flpNext(Floppy*,int);		// return 1 if index strobe
void flpPrev(Floppy*,int);
void flpStep(Floppy*,int);
int flp_last_cyl(Floppy*);		// the last cylinder the head reaches
int flp_wide(Floppy*);			// cylinders of an image past 86, else 0
int flp_save_cyls(Floppy*);		// cylinders and sides a file of the whole disk has to hold
int flp_live_cyls(Floppy*);		// flp_save_cyls() and the empty tracks laid out past them, for a netplay guest
int flp_save_sides(Floppy*);
int flp_track_blank(Floppy*, int tr);	// nothing on it: every byte 0, as a blank one reads in
void flp_touch(Floppy*);		// the disk is changed
int flp_wr_track(Floppy*, int tr);	// a controller is to lay a whole track; 0: not now
Floppy* flp_spare(void);		// a drive to copy a disk to, its memory in place, freed by flpDestroy(); NULL: no memory
int flp_copy_to(Floppy*, const Floppy*);	// the second one's disk into it; 0: no memory
int flp_same_sectors(Floppy* a, Floppy* b, int heads);	// the same on each track a is saved to, in any order; heads: in their IDs too

int flp_format_trk(Floppy* flp, int trk, int spt, int slen, char* data);
void flp_set_interleave(int);
int flp_get_interleave();

void flpFillFields(Floppy*,int,int);
// the n data marks at pos[] (ascending) have no ID: their size codes are sz[], not the last ID's
void flpFillFieldsEx(Floppy*, int tr, int flag, const int* pos, const unsigned char* sz, int n);

void flpPutTrack(Floppy*,int,unsigned char*,int);
void flpGetTrack(Floppy*,int,unsigned char*);
void flpGetTrackFields(Floppy*,int,unsigned char*);

void flpClearTrack(Floppy*,int);
void flpClearDisk(Floppy*);
void flp_track_written(Floppy*, int);	// what the image said beyond the track's bytes is gone
void flp_add_weak(Floppy*, int tr, int pos, int len, int copies, const unsigned char* data, int made);
void flp_keep_raw(Floppy*, int tr, const unsigned char* data, int len, int fmt);

unsigned short getCrc(unsigned char*, int);

// the bytes a size code means to the uPD765: past 7 its counter stops at 16K
static inline int flp_seclen(int n) {
	return (n > 7) ? 0x4000 : (0x80 << n);
}

#ifdef __cplusplus
}
#endif
