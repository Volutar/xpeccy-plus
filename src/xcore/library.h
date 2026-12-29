#pragma once

#include <QByteArray>
#include <QString>
#include <string>

#include "zxdb.h"

// The online library on this disk: which list is read, and the files downloaded, kept in
// library_cache() (xcore.h) under their paths in the list, zxdbFile.path: Spectrum Computing's
// own, or ours for ZXArt's (zxart.h). No window here: File > Online Library uses it, and so do
// the cheats.

enum {LIB_ZXDB = 0, LIB_ZXART, LIB_SOURCES};	// conf.dbg.libsrc

#define LIB_POK_MAX	(64 << 10)	// the largest .pok in the list is 3350 bytes

static inline QString lib_str(const std::string& txt) {
	return QString::fromUtf8(txt.data(), (int)txt.size());
}

static inline bool lib_is_scr(const QString& path) {
	return path.endsWith(".scr", Qt::CaseInsensitive);
}

// a gigascreen, two screens in a row; an .img may be a disk too
static inline bool lib_is_giga(const QString& path, qint64 size) {
	return (size == 2 * 6912) && path.endsWith(".img", Qt::CaseInsensitive);
}

// the list downloaded, beside the cache folder: that one may be deleted
QString library_newer();
// a list of a day to come would never give way to a later one; the clock may be a little off
bool library_ahead(const std::string& date);
std::string library_sum(const zxdbList& list);		// SHA-256 of its text, hex
// The list: of the one that came with the program and the one downloaded since, the later,
// or the other if that is no good. false: neither is, err says why not the program's own
bool library_read(zxdbList* list, QString* err);

// a path in library_cache() as the server has it, "/pub/sinclair/...", empty for one elsewhere
QString library_inside(const QString& path);
// where a file of the list is kept, empty for a path that is no good
QString library_path(const std::string& path);
QString library_url(const std::string& path);	// on Spectrum Computing or ZXArt, by the path
QString library_zxart();			// ZXArt's list, the user's own (zxart.h)
bool library_kept(const QString& path);		// the file is there, and not a piece of something
// a file downloaded, checked and put there; false with err set, for the user
bool library_put(const QString& path, const QByteArray& data, QString* err);

// The .pok on the server for the game an image is, known as a file of the library or by its
// SHA-1 (hex); empty for none. Reads the list, a tenth of a second: not for the window's thread
std::string library_cheats(const QString& image, const QString& hash);
