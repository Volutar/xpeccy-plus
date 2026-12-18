// The media and the Next's card an .szx names or carries, into the machine: a file opened,
// a quick save put back, a netplay session's STATE. Two sides of a session put a STATE in
// alike only with this file alike: it is in the core's hash (cmake/genversion.cmake)
#include "szxmount.h"
#include "xcore.h"
#include "arcpath.h"
#include "sysnext.h"
#include "autostart.h"
#include "saves.h"
#include "../filer.h"
#include "../libxpeccy/filetypes/szx.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <string.h>

static QString carriedTapeName;
static QString carriedTapeExt;
static QByteArray carriedTape;

QByteArray szx_carried_tape(const QString& path, QString* ext) {
	if (carriedTape.isEmpty() || (path != carriedTapeName)) return QByteArray();
	if (ext) *ext = carriedTapeExt;
	return carriedTape;
}

// A save of ours being put back (szx_set_exact): what it carries goes in as it was - a
// disk the game wrote to since too, without asking - and an image already in with the same
// bytes stays. Off, an image in its place is left in, so a disk written to since is not
// thrown away.
static bool szx_exact = false;

void szx_set_exact(bool on) {
	szx_exact = on;
}

static bool szx_trusted = false;

void szx_set_trusted(bool on) {
	szx_trusted = on;
}

// A netplay STATE: media the host has none of come out, and no name of the host's is
// looked up or opened here - its names are only what the drives say
static bool szx_session = false;

// one of the program's own saves (quick saves, autosaves): a file in a machine's or a game's
// folder of the saves folder (not an archive's entry, not the saves folder itself - the user
// may have picked any)
static bool szx_own_save(const QString& snap) {
	const QFileInfo fi(snap);
	if (snap.isEmpty() || !fi.isFile()) return false;
	const QString file = fi.canonicalFilePath();
	return !file.isEmpty() && saves_own_dir(QFileInfo(file).path());
}

// A file from elsewhere: no session's STATE, no save of ours (szx_exact puts one back). The
// control port's load is one too (szx_trusted): its card is not asked about, but its disks
// are saved as any other's
static bool szx_foreign(const QString& snap) {
	return !szx_session && !szx_exact && !szx_own_save(snap);
}

// what a session's STATE put in, by slot: that medium (its gen) and the bytes it came with
static struct {
	bool on;
	unsigned gen;
	QByteArray bytes;
} sessionMedia[5];

const char* media_path(Computer* comp, int slot) {
	if (slot == 4) return comp->tape->path;
	Floppy* flp = comp->dif->flp[slot & 3];
	return flp->insert ? flp->path : NULL;
}

unsigned media_gen(Computer* comp, int slot) {
	return (slot == 4) ? comp->tape->gen : comp->dif->flp[slot & 3]->gen;
}

bool media_session(Computer* comp, int slot) {
	return sessionMedia[slot].on && (sessionMedia[slot].gen == media_gen(comp, slot));
}

// what a file from elsewhere put in under its names, by slot (a save renames it: a new gen)
static struct {
	bool on;
	unsigned gen;
} foreignMedia[5];

bool media_foreign(Computer* comp, int slot) {
	return foreignMedia[slot].on && (foreignMedia[slot].gen == media_gen(comp, slot));
}

static int media_slot(const szxMedia* m) {
	return (m->kind == SZX_MED_TAPE) ? 4 : (m->drive & 3);
}

// two names of one file; in a session, of one string. A file not there has no canonical
// name ("" for any): two such are one only as the same name
static bool szx_same_file(const QString& a, const QString& b) {
	if (szx_session) return a == b;
	const QString ca = arc_canonical(a);
	const QString cb = arc_canonical(b);
	if (ca.isEmpty() || cb.isEmpty())
		return QDir::cleanPath(QDir::fromNativeSeparators(a)) == QDir::cleanPath(QDir::fromNativeSeparators(b));
	return ca == cb;
}

// The slot already holds the carried image: the same name, the same bytes. One a STATE put
// in is compared with the bytes it came with, as a session reads no file by the host's name
static bool szx_holds(Computer* comp, const szxMedia* m, const QString& link) {
	const int slot = media_slot(m);
	const char* in = media_path(comp, slot);
	if (!in || (link.toLocal8Bit() != in)) return false;
	const QByteArray want = QByteArray::fromRawData((const char*)m->data, (int)m->size);
	if (slot < 4) {
		Floppy* flp = comp->dif->flp[slot];
		int dsk = !strcmp(m->ext, "dsk") && (m->kind == SZX_MED_PLUS3);
		if (!strcmp(m->ext, "udi") || dsk) {		// ours: as the drive has it now
			size_t len = 0;
			unsigned char* now = dsk ? dsk_build(flp, &len) : udi_build(flp, &len);
			bool same = now && (len == m->size) && !memcmp(now, m->data, len);
			free(now);
			return same;
		}
		if (flp->changed) return false;
	} else if (comp->tape->changed) {
		return false;
	}
	// someone else's type: as its file has it
	if (media_session(comp, slot)) return sessionMedia[slot].bytes == want;
	if (szx_session) return false;
	const QByteArray tape = (slot == 4) ? szx_carried_tape(link) : QByteArray();
	if (!tape.isEmpty()) return tape == want;
	QString err;
	QFile file(arc_local(link, &err));
	return (file.size() == (qint64)m->size) && file.open(QIODevice::ReadOnly) && (file.readAll() == want);
}

// The Next's card: a file's as szx_card_put puts it; in a session no name of the host's is
// opened, and a card of this side's own comes out - one in memory is the STATE's (no record
// names it: emw_netplay.cpp put it in, or took a stale one out). True when it reads otherwise.
static bool szx_card_mount(Computer* comp, bool load, const QString& snap) {
	if (!comp->hw || (comp->hw->id != HW_ZXNEXT)) return false;
	const szxCard* c = szx_card();
	// asked of a file from elsewhere, but not of the control port's load: a script cannot answer
	if (!szx_session) return szx_card_put(comp, c, load, snap, szx_foreign(snap) && !szx_trusted);
	if (!c->on && load && comp->sdc->image && !comp->sdc->mem) {
		xlog(XLG_FILE, XLL_INFO, "szx: SD card out, the host has none");
		xm_next_card_none();
	}
	return false;
}

// the file's type by its name, when it is one of the machine's tape types for a tape, of its
// disk types for a disk; NULL for any other
static xFileTypeInfo* szx_type_of(Computer* comp, const szxMedia* m, const QString& file) {
	xFileTypeInfo* inf = file_find_hw_ext(comp->hw->id, file);
	int kind = inf ? as_kind_of(inf->id) : AS_NONE;
	bool fits = (m->kind == SZX_MED_TAPE) ? (kind == AS_TAPE) : ((kind == AS_DISK) || (kind == AS_DISK3));
	return fits ? inf : NULL;
}

// a carried image's type as a file's extension: one of the machine's tape types for a tape,
// of its disk types for a disk, "" for any other (a file is named by it before it is read)
static QString szx_carried_ext(Computer* comp, const szxMedia* m) {
	QString ext = QString::fromLatin1(m->ext).toLower();
	if (ext.isEmpty() || (ext.size() > 8)) return QString();
	for (QChar ch : ext)
		if (!((ch >= 'a') && (ch <= 'z')) && !((ch >= '0') && (ch <= '9'))) return QString();
	return szx_type_of(comp, m, "image." + ext) ? ext : QString();
}

// a name as a carried image's file is named here: its last part without the extension,
// in letters and digits of any script, "-" and "_"; never a Windows device's (COM1.tap is
// the port, and so is COM with a superscript digit)
static QString szx_host_base(const QString& link) {
	static const QRegularExpression device("^(con|prn|aux|nul|com[0-9\\x{00b9}\\x{00b2}\\x{00b3}]|lpt[0-9\\x{00b9}\\x{00b2}\\x{00b3}])$",
		QRegularExpression::CaseInsensitiveOption);
	QString base = link.section('/', -1).section('\\', -1);
	if (base.lastIndexOf('.') > 0) base.truncate(base.lastIndexOf('.'));
	base.truncate(64);
	for (QChar& ch : base)
		if (!ch.isLetterOrNumber() && (ch != '-') && (ch != '_')) ch = '_';
	return (base.isEmpty() || device.match(base).hasMatch()) ? QString("image") : base;
}

// a file written for the drive, removed unless it is kept as the drive's own
struct szxTemp {
	QString path;
	~szxTemp() {if (!path.isEmpty()) QFile::remove(path);}
};

// The tape and the disks an .szx links to or carries, then its Next's card. A link that does
// not resolve is looked for beside the snapshot, as Spectaculator writes plain names too; a
// carried image is written out to a file first, and goes in under the name it had when the
// file says it. A file from elsewhere may say any name here: its images are saved through the
// Save dialog (media_foreign). See szx_exact for what is left in. A carried disk is unsaved if
// it was when saved, or if its file is gone: the question on exit is where it gets back to a
// file.
// Nothing is taken out for what the snapshot did not have, but in a session.
int szx_mount(Computer* comp, const QString& snap) {
	const szxMedia* med;
	bool load = szx_exact || conf.saves.snapLoad;
	int count = szx_media(&med);
	if (!load) {
		if (count) xlog(XLG_FILE, XLL_INFO, "szx: the tape and the drives left as they are (Options)");
		count = 0;
	}
	int carried = 0;	// drives whose disk came out of the snapshot
	int gone = 0;		// ...and has no file left under its name
	int named = 0;		// drives the snapshot's disk went into (bit 4: the tape)
	int put = 0;		// media in
	const bool foreign = count && szx_foreign(snap);
	for (int i = 0; i < count; i++) {
		const szxMedia* m = &med[i];
		const int slot = media_slot(m);
		QString path;		// the file read
		QString name;		// the name it goes in under, when not that one
		QString link = QDir::fromNativeSeparators(QString::fromLocal8Bit(m->path));
		if (szx_session && !m->data) {
			// never opened by the host's name (szx_session_peek leaves such a STATE)
			xlog(XLG_FILE, XLL_WARN, "szx: %s not carried, not opened", m->path);
			continue;
		}
		const QString ext = szx_carried_ext(comp, m);
		if (m->data && ext.isEmpty()) {
			xlog(XLG_FILE, XLL_WARN, "szx: a carried %s of type \"%.15s\", not one this machine reads", (m->kind == SZX_MED_TAPE) ? "tape" : "disk", m->ext);
			continue;
		}
		const bool linked = m->data && !link.isEmpty();
		const char* in = media_path(comp, slot);
		const bool inPlace = linked
			&& (szx_exact ? szx_holds(comp, m, link) : (in && *in && szx_same_file(QString::fromLocal8Bit(in), link)));
		if (inPlace) {
			path = name = link;		// in its place already
		} else if (linked) {
			QString err;
			path = arc_temp_file(szx_host_base(link) + "." + ext, &err);
			name = link;
			if (foreign)
				xlog(XLG_FILE, XLL_INFO, "szx: %s is a name from elsewhere: saved through the Save dialog", m->path);
		} else if (m->data) {
			QString base = snap.isEmpty() ? QString((m->kind == SZX_MED_TAPE) ? "tape" : "disk") : szx_host_base(snap);
			if (m->kind != SZX_MED_TAPE) base += QString("-%1").arg(QChar('a' + m->drive));
			// a file's own stays, as the drive's file a save goes to; a session's goes at exit
			QString err;
			path = szx_session ? arc_temp_file(base + "." + ext, &err) : QDir::temp().filePath(base + "." + ext);
		} else {
			path = link;
			if (!arc_exists(path))
				path = QFileInfo(snap).dir().filePath(QFileInfo(link).fileName());
			if (!arc_exists(path)) {
				xlog(XLG_FILE, XLL_WARN, "szx: %s not found", m->path);
				continue;
			}
		}
		if (path.isEmpty()) {
			xlog(XLG_FILE, XLL_WARN, "szx: no place for the carried image of %s", m->path);
			continue;
		}
		bool fresh = m->data && (path != name);
		szxTemp temp;
		if (fresh) {
			if (szx_session || !name.isEmpty()) temp.path = path;	// a file of our temporary folder's
			QFile file(path);
			if (!file.open(QIODevice::WriteOnly) || (file.write((const char*)m->data, m->size) != (qint64)m->size)) {
				xlog(XLG_FILE, XLL_WARN, "szx: cannot write the carried image to %s", path.toLocal8Bit().constData());
				continue;
			}
		}
		// in place with the same bytes (szx_holds): not read, its file may be the host's only
		const bool held = szx_exact && m->data && !fresh;
		QString local;
		xFileTypeInfo* inf = NULL;
		if (!held) {
			if (!arc_split(path)) path = QFileInfo(path).canonicalFilePath();
			QString err;
			local = arc_local(path, &err);	// the bytes, unpacked when in an archive
			if (local.isEmpty()) {
				xlog(XLG_FILE, XLL_WARN, "szx: %s: %s", path.toLocal8Bit().constData(), err.toLocal8Bit().constData());
				continue;
			}
			inf = szx_type_of(comp, m, local);
			if (!inf) {
				xlog(XLG_FILE, XLL_WARN, "szx: %s is no image of the kind it is linked as", path.toLocal8Bit().constData());
				continue;
			}
		}
		QString as = name.isEmpty() ? path : name;	// what the drive is to say
		QByteArray asRaw = as.toLocal8Bit();
		if (m->kind == SZX_MED_TAPE) {
			const char* now = comp->tape->path;
			if (fresh || !now || !szx_same_file(QString::fromLocal8Bit(now), as)) {
				if (!szx_exact && (replace_ok(comp, inf, 0) != ERR_OK)) continue;
				if (inf->load(comp, local.toLocal8Bit().data(), 0) != ERR_OK) continue;
				if (local != as) media_rename(comp, local, as);
				if (fresh && !name.isEmpty()) {
					carriedTapeName = as;
					carriedTapeExt = ext;
					carriedTape = QByteArray((const char*)m->data, (int)m->size);
				}
			}
			if (m->block < comp->tape->blkCount) {
				tapRewind(comp->tape, m->block);
			} else if ((m->block == comp->tape->blkCount) && (m->block > 0)) {
				// taken with the tape run out: it stays run out, for
				// "Rewind at end" to wind back to the block a load asks for
				tapRewind(comp->tape, m->block - 1);
				tapNextBlock(comp->tape);
			}
			// put where it was, not read: blkChange would name it in the title as a tape in use
			comp->tape->blkChange = 0;
			comp->tape->newBlock = 1;
		} else {
			int drv = m->drive & 3;
			Floppy* flp = comp->dif->flp[drv];
			if (!flp->fitted) continue;
			if (fresh || !flp->insert || !flp->path || !szx_same_file(QString::fromLocal8Bit(flp->path), as)) {
				if (!szx_exact && (replace_ok(comp, inf, drv) != ERR_OK)) continue;
				if (inf->load(comp, local.toLocal8Bit().data(), drv) != ERR_OK) continue;
				if (local != as) media_rename(comp, local, as);
				// as opening it does; the host's disk as it is, nothing of this side's put on
				if (!szx_session) disk_boot(comp, drv, inf->id);
				if (fresh && !szx_session) {
					carried |= 1 << drv;
					if (!name.isEmpty() && !arc_exists(name)) gone |= 1 << drv;
				}
			}
			flp->protect = m->protect ? 1 : 0;
			flp->trk = (m->cylinder > 127) ? 127 : m->cylinder;	// 256 tracks: a damaged file stays in them
		}
		named |= (slot == 4) ? 0x10 : (1 << slot);
		put++;
		// as the host's machine has it, never this side's to save to its name
		if (szx_session && fresh)
			sessionMedia[slot] = {true, media_gen(comp, slot), QByteArray((const char*)m->data, (int)m->size)};
		// put in under a name from elsewhere now, or a save of ours says it was (FRGN)
		if ((foreign && fresh && !name.isEmpty()) || (m->foreign && fresh && !szx_session))
			foreignMedia[slot] = {true, media_gen(comp, slot)};
		// read whole, and the drive has the name; with none it is the drive's file
		if (name.isEmpty()) temp.path.clear();
		xlog(XLG_FILE, XLL_INFO, "szx: %s %s%s", (m->kind == SZX_MED_TAPE) ? "tape" : "disk",
			asRaw.constData(), fresh ? " (carried)" : "");
	}
	if (szx_session) {
		// before the drives' records go back; unsaved writes go, as under a host's disk
		for (int drv = 0; drv < 4; drv++) {
			Floppy* flp = comp->dif->flp[drv];
			if ((named & (1 << drv)) || !flp->insert) continue;
			xlog(XLG_FILE, XLL_INFO, "szx: disk %c out, the host has none", 'A' + drv);
			flp_eject(flp);
			flp->changed = 0;
		}
		if (!(named & 0x10) && (comp->tape->blkCount || comp->tape->path)) {
			xlog(XLG_FILE, XLL_INFO, "szx: tape out, the host has none");
			tapEject(comp->tape);
			comp->tape->changed = 0;
		}
	}
	szx_ext_media(comp, carried, load);
	for (int i = 0; i < 4; i++)
		if (gone & (1 << i)) comp->dif->flp[i]->changed = 1;
	if (szx_card_mount(comp, load, snap))
		comp->msg = (char*)" the SD card has changed since this save ";
	return count - put;
}

int np_szx_put(Computer* comp, const unsigned char* data, size_t size) {
	if (comp->rzx.play) rzxStop(comp);
	szx_ext_session = 1;
	const int got = loadSZX_buf(comp, data, size);
	szx_ext_session = 0;
	if (got != ERR_OK) return -1;
	szx_exact = true;
	szx_session = true;
	const int left = szx_mount(comp, QString());
	szx_session = false;
	szx_exact = false;
	if (left) xlog(XLG_FILE, XLL_WARN, "szx: %d of the host's tapes and disks did not go in", left);
	return left ? SZXP_LINK : 0;
}
