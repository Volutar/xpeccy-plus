#pragma once

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

// A file of the user's written whole or not at all. The bytes go into a new file beside it,
// which takes its place once every one of them is on the disk: after a failure the old file
// is as it was. The writers need no checks of their own: an error stays with the FILE and
// comes out in fout_close(). (rewind() and clearerr() would lose it.)

#define FOUT_TEXT	1	// line ends as the system has them
#define FOUT_SYNC	2	// waits for the disk itself: images, whose only other copy is in memory
#define FOUT_UTF8	4	// the name is UTF-8 (Windows; elsewhere names are bytes)

typedef struct {
	FILE* file;
	int err;		// ERR_*: what fout_open() failed with
	int there;		// an old file was there
	int over;		// written over the old one, not swapped with it
	int flags;
	void* path;		// where it goes: char, wchar_t on Windows
	void* part;		// the file beside it, NULL when there is nothing to keep
} xFileOut;

FILE* fout_open(xFileOut*, const char* name, int flags);	// NULL: see err, nothing to close
int fout_close(xFileOut*);		// ERR_OK, or ERR_CANT_WRITE and nothing changed
void fout_drop(xFileOut*);		// given up: nothing changed
int fout_put(const char* name, const void* data, size_t len, int flags);	// all of it at once

extern void (*fout_hook)(FILE*);	// a test's: called with each file opened

// A sector into an image file kept open, 0 when the host did not take it: then what is on the
// disk there is anyone's guess, and the machine is to be told
int x_sector_put(FILE* file, long long pos, const void* data, size_t len);

enum {
	XMF_HDD = 1,
	XMF_SDC = 2
};
extern int x_media_failed;		// XMF_*: images a sector did not get into, till the window has said so

#ifdef __cplusplus
}
#endif
