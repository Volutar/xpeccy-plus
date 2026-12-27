#pragma once

// Save changed disks and tapes automatically: a changed medium into its image file soon after the
// write (imgwrite.h), HDD and SD card images out of the host's cache. The window's thread only

#include <QStringList>

#include "../libxpeccy/spectrum.h"

// Before the first image is opened
void mediasave_init();
// Often: cheap, and no file is asked about here. running: the machine is not paused. What is to be
// said on the picture
QStringList mediasave_tick(Computer*, bool running);
// The slot's medium (0-3 a drive's disk, 4 the tape) saved now, before it goes: true with nothing
// left unsaved, false when the user is to be asked, as with the option off
bool mediasave_now(Computer*, int slot);
// A file is about to be written by hand: not while this writes, or the older one may come last
void mediasave_wait(Computer*);
// At exit, before the images are closed: all of it to the disk, no thread left
void mediasave_finish(Computer*);
