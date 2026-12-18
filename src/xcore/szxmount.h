#pragma once
// The media and the Next's card an .szx names or carries, into the machine (szxmount.cpp)

#include <QByteArray>
#include <QString>

#include "../libxpeccy/spectrum.h"

// the tape, the disks and the Next's card of the .szx just loaded into the machine; the
// number of its tapes and disks that did not go in
int szx_mount(Computer*, const QString& snap);
// on: the loads till it is off put a save of ours back as it was (quick saves)
void szx_set_exact(bool on);
// on: the loads till it is off put the Next's card in without asking (the control port's)
void szx_set_trusted(bool on);
// the bytes a tape of that name went in with from a save (its file may be gone), and their
// type; empty for any other tape
QByteArray szx_carried_tape(const QString& path, QString* ext = nullptr);

// A netplay STATE's machine put in, media and all, as a quick load puts one (held, the
// window's): 0, SZXP_LINK with a tape or disk of it that did not go in, -1 not in
int np_szx_put(Computer*, const unsigned char* data, size_t size);

// A slot's medium (0-3 the drives, 4 the tape): its file's name, NULL with none in
const char* media_path(Computer*, int slot);
// ...new for each medium or name put in, or taken out
unsigned media_gen(Computer*, int slot);
// ...one a netplay STATE put in, in since: named by the host, so never written to that name
// unasked nor kept in the machine's file, and not asked about before a join
bool media_session(Computer*, int slot);
// ...one an .szx from elsewhere carried, under the name that file gave it, in since: that
// name may be any file here, so a save of it goes through the Save dialog
bool media_foreign(Computer*, int slot);
