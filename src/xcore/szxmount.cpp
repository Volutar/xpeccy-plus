// The media and the Next's card an .szx names or carries, into the machine: a file opened,
// a quick save put back, a netplay session's STATE. Two sides of a session put a STATE in
// alike only with this file alike: it is in the core's hash (cmake/genversion.cmake)
#include "szxmount.h"
#include "xcore.h"
#include "arcpath.h"
#include "pathlinks.h"
#include "sysnext.h"
#include "autostart.h"
#include "saves.h"
#include "../filer.h"
#include "../libxpeccy/filetypes/filetypes.h"
#include "../libxpeccy/filetypes/szx.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QMutex>
#include <QRegularExpression>

#include <string.h>

static QString carriedTapeName;
static QString carriedTapeExt;
static QByteArray carriedTape;
static unsigned carriedTapeGen = 0;	// the tape it went in as: another of that name is not it

QByteArray szx_carried_tape(const QString& path, QString* ext) {
	if (carriedTape.isEmpty() || (path != carriedTapeName) || (conf.zx->tape->gen != carriedTapeGen)) return QByteArray();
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

bool szx_is_trusted() {
	return szx_trusted;
}

// A netplay STATE: media the host has none of come out, and no name of the host's is
// looked up or opened here - the drives get names of this side's for them (media_elsewhere_name)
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
	bool nameless;
} foreignMedia[5];

bool media_foreign(Computer* comp, int slot) {
	return foreignMedia[slot].on && (foreignMedia[slot].gen == media_gen(comp, slot));
}

// ...and what a save of ours did: its file may be newer
static unsigned heldMedia[5];

bool media_held(Computer* comp, int slot) {
	return heldMedia[slot] == media_gen(comp, slot);
}

bool media_nameless(Computer* comp, int slot) {
	return media_foreign(comp, slot) && foreignMedia[slot].nameless;
}

static QString elsewhere_root() {
	return QDir::cleanPath(QDir(QString::fromLocal8Bit(conf.path.confDir.c_str())).absoluteFilePath("not-here")) + "/";
}

bool media_elsewhere(const QString& path) {
	// by its form: a save may come from before the configuration's folder was moved
	static const QRegularExpression form("/not-here/[0-4]-[0-9a-f]{8}/[^/]+$");
	return form.match(QDir::fromNativeSeparators(path)).hasMatch();
}

bool media_not_ours(Computer* comp, int slot) {
	const char* path = media_path(comp, slot);
	return media_session(comp, slot) || (path && media_elsewhere(QString::fromLocal8Bit(path)));
}

QString media_shown(const QString& path) {
	return media_elsewhere(path) ? path.section('/', -1) : path;
}

QByteArray media_session_bytes(const QString& path) {
	const QByteArray raw = path.toLocal8Bit();
	for (int slot = 0; slot < 5; slot++) {
		const char* in = media_path(conf.zx, slot);
		if (in && (raw == in) && media_session(conf.zx, slot)) return sessionMedia[slot].bytes;
	}
	return QByteArray();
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

// a host's tape no file holds, as its deck has it (tape_pack); from a session only
static bool szx_deck(const szxMedia* m) {
	return szx_session && m->data && (m->kind == SZX_MED_TAPE) && !strcmp(m->ext, TAPE_DECK_EXT);
}

// what was built from the slot is the carried image; frees it
static bool szx_built_same(unsigned char* now, size_t len, const szxMedia* m) {
	const bool same = now && (len == m->size) && !memcmp(now, m->data, len);
	free(now);
	return same;
}

// The slot already holds the carried image: the same name, the same bytes. One a STATE put
// in is compared with the bytes it came with, as a session reads no file by the host's name
static bool szx_holds(Computer* comp, const szxMedia* m, const QString& link) {
	const int slot = media_slot(m);
	const char* in = media_path(comp, slot);
	if (!in || (link.toLocal8Bit() != in)) return false;
	const QByteArray want = QByteArray::fromRawData((const char*)m->data, (int)m->size);
	if (szx_deck(m)) {
		size_t len = 0;
		unsigned char* now = tape_pack(comp->tape, &len);
		return szx_built_same(now, len, m);
	}
	if (slot < 4) {
		Floppy* flp = comp->dif->flp[slot];
		int dsk = !strcmp(m->ext, "dsk") && (m->kind == SZX_MED_PLUS3);
		if (!strcmp(m->ext, "udi") || dsk) {		// ours: as the drive has it now
			size_t len = 0;
			// a UDI of its own width and sides: older saves cut some disks, a session's holds more
			const int cyls = (m->size > 10) ? qMin(m->data[9] + 1, 128) : 80;
			const int sides = ((m->size > 10) && !m->data[10]) ? 1 : 2;
			unsigned char* now = dsk ? dsk_build(flp, &len) : udi_build_as(flp, cyls, sides, &len);
			return szx_built_same(now, len, m);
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

// a STATE's medium went into the slot with these bytes
static void szx_session_put(Computer* comp, const szxMedia* m) {
	const int slot = media_slot(m);
	sessionMedia[slot] = {true, media_gen(comp, slot), QByteArray((const char*)m->data, (int)m->size)};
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

// the file's name of another machine's path, whichever separators that one has
QString szx_last_part(const QString& link) {
	return link.section('/', -1).section('\\', -1);
}

// The name of this side's for a medium another machine named (see media_elsewhere()):
// <configuration>/not-here/<slot>-<hash of that name>/<its file name>. The same name always
// gives the same one, so the next STATE's medium is known as the one in; the hash keeps
// apart two that have one file name
QString media_elsewhere_name(int slot, const QString& link) {
	QString file = szx_last_part(link);
	for (QChar& ch : file)
		if ((!ch.isPrint() && !ch.isSurrogate()) || QString("<>:\"|?*").contains(ch)) ch = '_';
	if (file.size() > 100) file = file.left(80) + file.right(20);
	while (file.endsWith('.') || file.endsWith(' ')) file.chop(1);
	if (file.isEmpty()) file = "image";
	if (arc_device_name(file)) file.prepend('_');
	const QByteArray tag = QCryptographicHash::hash(link.toUtf8(), QCryptographicHash::Sha1).toHex().left(8);
	return elsewhere_root() + QString("%1-%2/%3").arg(slot).arg(QString::fromLatin1(tag), file);
}

// a name Windows would take to another machine or a device: //server/share, //?/UNC/... or the
// NT form of one ("\?" there: "??/" is a trigraph). A plain //?/C:/... is this computer's
static bool szx_net_name(const QString& path) {
	static const QRegularExpression local("^//\\?/[a-z]:/", QRegularExpression::CaseInsensitiveOption);
	const QString name = path_slashes(path);
	if (local.match(name).hasMatch() && !name.split('/').contains("..")) return false;
	for (const QString& one : {name, QDir::cleanPath(name)})
		if (one.startsWith("//") || one.startsWith("/?\?/")) return true;
	return false;
}

// a Windows shortcut, or a name through one: Qt follows it by itself, even when only asked
// where it leads. Windows drops the dots and spaces a part of a name ends in
bool szx_shortcut(const QString& path) {
#ifdef _WIN32
	static const QRegularExpression link("\\.lnk[. ]*([:/\\\\]|$)", QRegularExpression::CaseInsensitiveOption);
	return link.match(path).hasMatch();
#else
	return false;
#endif
}

// "//server/share" of a network name, "" for any other; one that does not say it plainly
// (a device's, a redirector's ";...", one with "..") stands for itself alone
QString szx_net_share(const QString& path) {
	static const QRegularExpression unc("^/[/?][?.]/+unc/+", QRegularExpression::CaseInsensitiveOption);
	QString name = path_slashes(path).toLower();
	if (!szx_net_name(name)) return QString();
	name.replace(unc, "//");
	const QStringList part = name.split('/');
	const bool plain = name.startsWith("//") && (part.size() > 4) && !part.contains("..")
		&& !QStringList({"", ".", "?"}).contains(part[2]) && !QStringList({"", "."}).contains(part[3])
		&& !part[2].startsWith(';') && !part[3].startsWith(';');
	return plain ? "//" + part[2] + "/" + part[3] : name;
}

int szx_net_lead(const QString& path, QString* where) {
	*where = path;
	return szx_net_name(path) ? PLK_NET : path_leads(path, where);
}

// "" for a name that leads to no other computer
static QString szx_net_lead_share(const QString& path) {
	QString where;
	return (szx_net_lead(path, &where) == PLK_NET) ? szx_net_share(where) : QString();
}

QStringList szx_net_shares() {
	QStringList res, in;
	auto add = [&res](const QString& share) {
		if (!share.isEmpty() && !res.contains(share)) res.append(share);
	};
	{
		EmuLock lk;		// a STATE or a load may be putting another in
		const char* card = conf.zx->sdc ? conf.zx->sdc->image : NULL;
		if (card) in << QString::fromLocal8Bit(card);
		for (int slot = 0; slot < 5; slot++) {
			const char* one = media_path(conf.zx, slot);
			if (one) in << QString::fromLocal8Bit(one);
		}
	}
	for (const QString& one : in) add(szx_net_lead_share(one));
	// each name of Recent followed once a run
	static QMutex mtx;
	static QHash<QString, QString> recent;
	QMutexLocker lk(&mtx);
	if (recent.size() > 200) recent.clear();
	for (const QString& one : recent_copy()) {
		if (!recent.contains(one)) recent.insert(one, szx_net_lead_share(one));
		add(recent.value(one));
	}
	return res;
}

int szx_net_verdict(const QString& path, const QString& snap, QString* where) {
	const int lead = szx_net_lead(path, where);
	if (lead == PLK_BAD) return NETV_BROKEN;
	if (lead == PLK_HERE) return NETV_OPEN;
	const QString share = szx_net_share(*where);
	return ((szx_net_lead_share(snap) == share) || szx_net_shares().contains(share)) ? NETV_OPEN : NETV_ASK;
}

bool szx_net_strange(const QString& path, const QString& snap) {
	QString where;
	return szx_net_verdict(path, snap, &where) != NETV_OPEN;
}

bool szx_net_allowed(const QString& path, const QString& from, QMap<QString, bool>* asked, bool (*ask)(const QString&)) {
	QString where;
	const int verdict = szx_net_verdict(path, from, &where);
	if (verdict == NETV_OPEN) return true;
	if (verdict == NETV_BROKEN) {
		xlog(XLG_FILE, XLL_WARN, "%s goes through a link that cannot be read, not opened", path.toLocal8Bit().constData());
		return false;
	}
	const QString share = szx_net_share(where);
	if (!asked->contains(share)) (*asked)[share] = ask(where);
	return asked->value(share);
}

// a name as a carried image's file is named here: its last part without the extension,
// in letters and digits of any script, "-" and "_"; never a Windows device's
static QString szx_host_base(const QString& link) {
	QString base = szx_last_part(link);
	if (base.lastIndexOf('.') > 0) base.truncate(base.lastIndexOf('.'));
	base.truncate(64);
	for (QChar& ch : base)
		if (!ch.isLetterOrNumber() && (ch != '-') && (ch != '_')) ch = '_';
	return (base.isEmpty() || arc_device_name(base)) ? QString("image") : base;
}

// a file written for the drive to read, removed after
struct szxTemp {
	QString path;
	~szxTemp() {if (!path.isEmpty()) QFile::remove(path);}
};

// The tape and the disks an .szx links to or carries, then its Next's card. A link that does
// not resolve is looked for beside the snapshot, as Spectaculator writes plain names too; a
// carried image is written out to a file first, and goes in under the name it had when the
// file says it. A file from elsewhere may say any name here: its images are saved through the
// Save dialog (media_foreign). A network name, in a save of ours too, is followed only if the
// user says so (szx_net_ask). See szx_exact for what is left in. A carried disk is unsaved if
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
	QMap<QString, bool> netAsked;		// the user's answers, by share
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
		const bool theirs = !szx_session && (foreign || m->foreign);
		const bool shortcut = theirs && szx_shortcut(link);
		// a save of ours may hold another computer's names too.
		// (no file: this machine as it was a moment ago)
		const bool strange = (theirs || (!szx_session && !snap.isEmpty())) && szx_net_strange(link, snap);
		if (m->data && !link.isEmpty() && (szx_session || shortcut || strange || arc_not_file(link) || (theirs && link.contains('<'))))
			link = media_elsewhere_name(slot, link);
		if (szx_deck(m)) {
			// where it stands and whether it records: szx_ext_media
			if (!szx_holds(comp, m, link)) {
				if (!tape_unpack(comp->tape, m->data, m->size)) {
					// not put: np_szx_put says so, and the guest leaves
					xlog(XLG_FILE, XLL_WARN, "szx: the host's tape is broken");
					continue;
				}
				tape_set_path(comp->tape, link.toLocal8Bit().constData());
				comp->tape->blkChange = 0;
				szx_session_put(comp, m);
				xlog(XLG_FILE, XLL_INFO, "szx: tape %s as the host's deck has it", comp->tape->path);
			}
			named |= 0x10;
			put++;
			continue;
		}
		const QString ext = szx_carried_ext(comp, m);
		if (m->data && ext.isEmpty()) {
			xlog(XLG_FILE, XLL_WARN, "szx: a carried %s of type \"%.15s\", not one this machine reads", (m->kind == SZX_MED_TAPE) ? "tape" : "disk", m->ext);
			continue;
		}
		// one with no name gets a name beside the snapshot, for the Save dialog
		const bool nameless = m->data && (link.isEmpty() || m->nameless);
		if (m->data && link.isEmpty()) {
			QString file = snap.isEmpty() ? QString((m->kind == SZX_MED_TAPE) ? "tape" : "disk") : szx_host_base(snap);
			if (m->kind != SZX_MED_TAPE) file += QString("-%1").arg(QChar('a' + m->drive));
			file += "." + ext;
			link = (szx_session || snap.isEmpty()) ? media_elsewhere_name(slot, file) : QFileInfo(snap).dir().filePath(file);
		}
		const char* in = media_path(comp, slot);
		const bool byBytes = szx_exact || nameless || media_elsewhere(link);	// such a name has no file
		const bool inPlace = m->data
			&& (byBytes ? szx_holds(comp, m, link) : (in && *in && szx_same_file(QString::fromLocal8Bit(in), link)));
		if (inPlace) {
			path = name = link;		// in its place already
		} else if (m->data) {
			QString err;
			path = arc_temp_file(szx_host_base(link) + "." + ext, &err);
			name = link;
			if (foreign && !nameless)
				xlog(XLG_FILE, XLL_INFO, "szx: %s is a name from elsewhere: saved through the Save dialog", m->path);
		} else if (shortcut) {
			xlog(XLG_FILE, XLL_WARN, "szx: %s is a shortcut, not opened", m->path);
			continue;
		} else {
			// a name on a server the user may not know: beside the snapshot first, and the
			// name itself looked at only after a Yes
			// - or the one beside it, when that is a link there
			const bool look = (theirs || !snap.isEmpty()) && !szx_trusted;
			const bool ask = strange && look;
			QStringList places = {link, QFileInfo(snap).dir().filePath(szx_last_part(link))};
			if (ask) places.move(0, 1);
			for (const QString& place : places) {
				if (arc_not_file(place)) {
					xlog(XLG_FILE, XLL_WARN, "szx: %s is a device, not opened", place.toLocal8Bit().constData());
					continue;
				}
				if (look && !szx_net_allowed(place, snap, &netAsked, szx_net_ask)) continue;
				if (!arc_exists(place)) continue;
				path = place;
				break;
			}
			if (path.isEmpty()) {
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
			temp.path = path;	// of our temporary folder
			QFile file(path);
			if (!file.open(QIODevice::WriteOnly) || (file.write((const char*)m->data, m->size) != (qint64)m->size) || !file.flush()) {
				xlog(XLG_FILE, XLL_WARN, "szx: cannot write the carried image to %s", path.toLocal8Bit().constData());
				continue;
			}
		}
		// in place with the same bytes (szx_holds): not read, its file may be the host's only
		const bool held = byBytes && m->data && !fresh;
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
				if (fresh) {
					carriedTapeName = as;
					carriedTapeExt = ext;
					carriedTape = QByteArray((const char*)m->data, (int)m->size);
					carriedTapeGen = comp->tape->gen;
				}
			}
			szx_tape_put(comp->tape, m);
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
				if (fresh && !szx_session) {
					carried |= 1 << drv;
					if (!nameless && !arc_exists(name)) gone |= 1 << drv;	// a nameless one never had a file
				}
			}
			flp->protect = m->protect ? 1 : 0;
			flp->trk = (m->cylinder > 127) ? 127 : m->cylinder;	// 256 tracks: a damaged file stays in them
		}
		named |= (slot == 4) ? 0x10 : (1 << slot);
		put++;
		// as the host's machine has it, never this side's to save to its name
		if (szx_session && fresh) szx_session_put(comp, m);
		// put in under a name from elsewhere now, or a save of ours says it was (FRGN)
		if (fresh && !szx_session && (foreign || m->foreign || nameless))
			foreignMedia[slot] = {true, media_gen(comp, slot), nameless};
		if (fresh && !szx_session) heldMedia[slot] = media_gen(comp, slot);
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
	szx_ext_media(comp, carried, load ? (szx_session ? SZX_TAPE_SESSION : SZX_TAPE_IN) : SZX_TAPE_NONE);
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
	int left = 0;
	if (got == ERR_OK) {
		szx_exact = true;
		szx_session = true;
		left = szx_mount(comp, QString());	// the drives' records are taken here
	}
	szx_ext_session = 0;
	if (got != ERR_OK) return -1;
	szx_session = false;
	szx_exact = false;
	if (left) xlog(XLG_FILE, XLL_WARN, "szx: %d of the host's tapes and disks did not go in", left);
	return left ? SZXP_LINK : 0;
}
