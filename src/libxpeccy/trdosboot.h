#pragma once

// A TR-DOS disk with no "boot" (trdosboot.c)

#include "spectrum.h"

#ifdef __cplusplus
extern "C" {
#endif

// what a RUN of a missing "boot" does, but a disk with one BASIC program starts that
enum {
	TDB_OFF = 0,	// "No File(s)"
	TDB_FILE,	// the boot file, as if the disk had it
	TDB_KINDS
};

// DiskIF.bootAsk
enum {
	TDB_NONE = 0,
	TDB_BOOT,	// the boot file's descriptor for TR-DOS to load
	TDB_RUN,	// RUN "name" of DiskIF.bootFile
};

extern int tdb_kind;
// set by the program: true while netplay is on, where every side does the same, TDB_FILE with the built-in file
extern int (*tdb_session)(void);

void tdb_set_path(const char* path);				// a Hobeta file, read each time it is wanted
void tdb_set_builtin(const unsigned char* data, int len);	// for a session, or a path that cannot be read
void tdb_fetch(Computer*, int adr);				// an opcode fetch on an M1T_TRDOS page

#ifdef __cplusplus
}
#endif
