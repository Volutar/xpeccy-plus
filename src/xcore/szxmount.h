#pragma once
// The media and the Next's card an .szx names or carries, into the machine (szxmount.cpp)

#include <QByteArray>
#include <QMap>
#include <QString>

#include "../libxpeccy/spectrum.h"

// the tape, the disks and the Next's card of the .szx just loaded into the machine; the
// number of its tapes and disks that did not go in
int szx_mount(Computer*, const QString& snap);
// on: the loads till it is off put a save of ours back as it was (quick saves)
void szx_set_exact(bool on);
// on: the loads till it is off put the Next's card in without asking (the control port's)
void szx_set_trusted(bool on);
bool szx_is_trusted();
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
// ...one a save of this program's put in, in since: its file may be newer
bool media_held(Computer*, int slot);

// A name another machine gave a medium becomes one of this side's: its file name alone, in a
// folder of the configuration's that is never made, so that whatever looks the name up finds
// nothing and asks no other machine. True for such a name
bool media_elsewhere(const QString& path);
QString media_elsewhere_name(int slot, const QString& link);	// the one a medium of that name gets
// ...a medium's name as it is shown: such a one's file name, any other whole
QString media_shown(const QString& path);
// the slot's medium is a STATE's, or has such a name: no file of this side's
bool media_not_ours(Computer*, int slot);
bool media_nameless(Computer*, int slot);	// an .szx carried it with no name: the one it has here is no file's
// the bytes a STATE's medium in now under that name came with; empty for any other
QByteArray media_session_bytes(const QString& path);
// Names on other computers. One the user goes to is known: of the share the file that names it
// is on, an image in now, the card or a file in Recent. A strange one is asked about before
// it is looked at.
int szx_net_lead(const QString& path, QString* where);	// path_leads(), a network name PLK_NET itself
enum {
	NETV_OPEN = 0,		// on this computer, or on a share that is known
	NETV_ASK,		// leads to a strange one: where
	NETV_BROKEN,		// goes through a link that cannot be read: not to be opened
};
int szx_net_verdict(const QString& path, const QString& snap, QString* where);
bool szx_net_strange(const QString& path, const QString& snap);	// ...not NETV_OPEN
QStringList szx_net_shares();		// the known ones
QString szx_net_share(const QString& path);	// "//server/share" of such a name: what an answer is for
// whether an image that the file from names may be looked at: a strange share is asked about,
// once (asked: the answers so far, by share)
bool szx_net_allowed(const QString& path, const QString& from, QMap<QString, bool>* asked, bool (*ask)(const QString&));
bool szx_shortcut(const QString& path);	// a Windows shortcut: not followed for a file from elsewhere
QString szx_last_part(const QString& path);	// the file name of any system's path
