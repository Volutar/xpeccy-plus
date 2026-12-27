#pragma once

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

// A file of the user's written whole or not at all. The bytes go into a new file beside it,
// which takes its place once the system has them all (the disk itself, with
// FOUT_SYNC): after a failure the old file is as it was, and no cut one has its name. One that
// cannot be swapped is written over from the new one; were that to fail half way, the log says
// where the new one is, whole. The writers need no checks of their own: an error stays with the
// FILE and comes out in fout_close(). (rewind() and clearerr() would lose it.)

#define FOUT_TEXT	1	// line ends as the system has them
#define FOUT_SYNC	2	// waits for the disk itself: disks and tapes. Not for what is saved as a game runs, it may take long
#define FOUT_UTF8	4	// the name is UTF-8, past MAX_PATH too (Windows; elsewhere names are bytes)
#define FOUT_BACK	8	// can be read back before it is closed
#define FOUT_SWAP	16	// never written over the old one

typedef struct {
	FILE* file;
	int there;		// an old file was there
	int over;		// written over the old one, not swapped with it
	int fresh;		// nothing had that name, not even a link
	int flags;
	void* path;		// where it goes: char, wchar_t on Windows
	void* part;		// the file beside it, NULL when there is nothing to keep
} xFileOut;

FILE* fout_open(xFileOut*, const char* name, int flags);	// NULL: ERR_CANT_WRITE, nothing to close
int fout_close(xFileOut*);		// ERR_OK, ERR_CANT_WRITE, or with FOUT_SWAP ERR_CANT_SWAP
void fout_drop(xFileOut*);		// given up: the old file stays
int fout_put(const char* name, const void* data, size_t len, int flags);	// all of it at once
// ...and taken only if good() says so, which reads the new file from its start. The name must be a file's
// already. Never written over it: ERR_CANT_SWAP where nothing else would do
int fout_put_if(const char* name, const void* data, size_t len, int flags, int (*good)(FILE*, void*), void*);

// a file as it was last seen
typedef struct {
	int ok;			// 0: none
	long long size;
	long long time;
} xFileStamp;

xFileStamp x_stamp(const char* path);	// a link's target
xFileStamp x_stamp_of(FILE*);
int x_stamp_same(xFileStamp, xFileStamp);	// 0 too when either is none

extern void (*fout_hook)(FILE*);	// a test's: called with each file opened

// A sector into an image file kept open, 0 when the host did not take it: then what is on the
// disk there is anyone's guess, and the machine is to be told. Logged once, till the window has said so
int x_sector_put(FILE* file, long long pos, const void* data, size_t len, int kind, const char* image);

// What went into an open file, all the way to the disk. Slow: x_flush_end() is for another thread, and
// works after the file is closed. -1: nothing to flush by
long long x_flush_take(FILE*);
int x_flush_end(long long);

// An HDD or SD card image is closed through this; the hook first, with the sectors written into it
void x_image_close(FILE*, unsigned puts);
extern void (*x_image_closing)(FILE*, unsigned puts);

enum {
	XMF_HDD = 1,
	XMF_SDC = 2
};
extern int x_media_failed;		// XMF_*: images a sector did not get into, till the window has said so

#ifdef __cplusplus
}
#endif
