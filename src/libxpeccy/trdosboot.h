#pragma once

// A TR-DOS disk with no "boot" (trdosboot.c)

#include "spectrum.h"

#ifdef __cplusplus
extern "C" {
#endif

// what a RUN of a missing "boot" does, but a disk with one BASIC program starts that (TDB_MENU: not
// with Magic's memory on it, that gets the menu)
enum {
	TDB_OFF = 0,	// "No File(s)"
	TDB_FILE,	// the boot file, as if the disk had it
	TDB_MENU	// the emulator's file menu; in a session TDB_FILE
};

// DiskIF.bootAsk
enum {
	TDB_ASK_NONE = 0,
	TDB_ASK_BOOT,	// asked for, TR-DOS reads a descriptor on
	TDB_ASK_HOLD	// the machine waits at #18AA for the menu (tdb_pick)
};

// DiskIF.bootPick
enum {
	TDB_PICK_NONE = 0,
	TDB_PICK_FILE,
	TDB_PICK_MAGIC,	// tdbFile.magic
	TDB_PICK_LEAVE	// "No File(s)"
};

typedef struct {
	unsigned char name[9];	// name and type
	int magic;		// a whole memory saved by the Magic button
} tdbFile;

extern int tdb_kind;
// set by the program: true while netplay is on, where every side does as the host's settings say
extern int (*tdb_session)(void);

void tdb_set_path(const char* path);				// a Hobeta file, read each time it is wanted
void tdb_set_builtin(const unsigned char* data, int len);	// with no path set, or a file that cannot be read, a session's too
// The session's kind (TDB_*, the host's as it has it) and file; TDB_FILE and none: the built-in one
void tdb_session_set(int kind, const unsigned char* data, int len);
int tdb_session_get(const unsigned char** data, int* len);	// the kind
void tdb_session_own(void);					// the host's: this side's settings and file as they are now
int tdb_session_stale(void);					// this side's settings or file are others than the session's
void tdb_loaded(Computer*);					// a snapshot put the drives back, a boot file shown in them too
void tdb_fetch(Computer*, int adr);				// an opcode fetch on an M1T_TRDOS page

// The menu's side. A machine that is held raises flgBRK with no hit, each time it is run on with no pick
int tdb_held(Computer*);
int tdb_files(Floppy*, tdbFile* dst, int all);	// what can be started, 128 at most; all: code files beside programs
void tdb_pick(Computer*, const tdbFile*);	// NULL: leave

#ifdef __cplusplus
}
#endif
