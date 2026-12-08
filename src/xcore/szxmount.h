#pragma once
// The media and the Next's card an .szx names or carries, into the machine (szxmount.cpp)

#include <QByteArray>
#include <QString>

#include "../libxpeccy/spectrum.h"

// the tape, the disks and the Next's card of the .szx just loaded into the machine
void szx_mount(Computer*, const QString& snap);
// on: the loads till it is off put a save of ours back as it was (quick saves)
void szx_set_exact(bool on);

// a tape put in from a save: its bytes, as its file may not be there any more
extern QString carriedTapeName;
extern QString carriedTapeExt;
extern QByteArray carriedTape;

// A slot's medium (0-3 the drives, 4 the tape): its file's name, NULL with none in
const char* media_path(Computer*, int slot);
// ...the one a netplay session's STATE put in there
bool media_session(Computer*, int slot);
// ...the user's own again, opened into its place
void media_session_forget(int slot);
