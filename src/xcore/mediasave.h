#pragma once

// Options > File types > Save changed disks and tapes automatically: each changed medium into its
// image file by itself soon after the write (imgwrite.h), and what went into an HDD or SD card
// image out of the host's cache. The window's thread calls all of this

#include <QString>

#include "../libxpeccy/spectrum.h"

// Often: cheap while nothing is changed. running: the machine is not paused. What is to be said
// on the picture, or empty
QString mediasave_tick(Computer*, bool running);
// The slot's medium (0-3 a drive's disk, 4 the tape) saved now, before it goes: true with nothing
// left unsaved, false when the user is to be asked, as with the option off
bool mediasave_now(Computer*, int slot);
// A file is about to be written by hand: not while this writes, or the older one may come last
void mediasave_wait(Computer*);
// The medium put in by a save of the machine: not to its file by itself, which may be newer,
// till the user saves it once
void mediasave_hold(Computer*, int slot);
// At exit, before the images are closed: all of it to the disk, no thread left
void mediasave_finish(Computer*);
