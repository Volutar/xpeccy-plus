// The media and the Next's card an .szx names or carries, into the machine: a file opened,
// a quick save put back, a netplay session's STATE. Two sides of a session put a STATE in
// alike only with this file alike: it is in the core's hash (cmake/genversion.cmake)
#include "szxmount.h"
#include "xcore.h"
#include "arcpath.h"
#include "sysnext.h"
#include "autostart.h"
#include "../filer.h"
#include "../libxpeccy/filetypes/szx.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <string.h>

QString carriedTapeName;
QString carriedTapeExt;
QByteArray carriedTape;

// A save of ours being put back (szx_set_exact): what it carries goes in as it was - a
// disk the game wrote to since too, without asking - and an image already in with the same
// bytes stays. Off, an image in its place is left in, so a disk written to since is not
// thrown away.
static bool szx_exact = false;

void szx_set_exact(bool on) {
	szx_exact = on;
}

static bool szx_session = false;	// a netplay STATE: media the host has none of come out

// The media a session's STATE put in, by drive (4: the tape), and the name they went in
// under: never this side's own, so not asked about before a join. One read from the STATE's
// bytes (host) has a name the host chose: never saved back to it unasked, nor kept in the
// machine's file. The user's own again once opened into its place
static struct {
	QByteArray path;
	bool host;
} sessionMedia[5];

const char* media_path(Computer* comp, int slot) {
	if (slot == 4) return comp->tape->path;
	Floppy* flp = comp->dif->flp[slot & 3];
	return flp->insert ? flp->path : NULL;
}

bool media_session(Computer* comp, int slot) {
	const char* p = media_path(comp, slot);
	return p && !sessionMedia[slot].path.isEmpty() && (sessionMedia[slot].path == p);
}

void media_session_forget(int slot) {
	sessionMedia[slot] = {};
}

bool media_host_named(const char* path) {
	if (!path || !*path) return false;
	for (const auto& s : sessionMedia)
		if (s.host && (s.path == path)) return true;
	return false;
}

// the image read under that name holds the carried bytes: a tape carried in before, or the file
static bool szx_file_holds(const QString& path, const szxMedia* m) {
	const QByteArray want = QByteArray::fromRawData((const char*)m->data, (int)m->size);
	if (!carriedTape.isEmpty() && (path == carriedTapeName)) return carriedTape == want;
	QString err;
	QFile file(arc_local(path, &err));
	return (file.size() == (qint64)m->size) && file.open(QIODevice::ReadOnly) && (file.readAll() == want);
}

// the drive already holds the carried image: the same name, the same bytes
static bool szx_holds(Computer* comp, const szxMedia* m, const QString& link) {
	QByteArray raw = link.toLocal8Bit();
	if (m->kind == SZX_MED_TAPE)
		return comp->tape->path && (raw == comp->tape->path) && !comp->tape->changed && szx_file_holds(link, m);
	Floppy* flp = comp->dif->flp[m->drive & 3];
	if (!flp->insert || !flp->path || (raw != flp->path)) return false;
	int dsk = !strcmp(m->ext, "dsk") && (m->kind == SZX_MED_PLUS3);
	if (strcmp(m->ext, "udi") && !dsk)		// someone else's type: as its file has it
		return !flp->changed && szx_file_holds(link, m);
	size_t len = 0;
	unsigned char* now = dsk ? dsk_build(flp, &len) : udi_build(flp, &len);
	bool same = now && (len == m->size) && !memcmp(now, m->data, len);
	free(now);
	return same;
}

// The Next's SD card the snapshot ran from: in, as the file names it, with the folder of a
// program from elsewhere put back on it under its name - a program's own card, System/Next
// with that folder, made again as opening the program makes it; then whether the card still
// reads as it did. NextZXOS keeps what it read of the card in memory - open files, where they
// are - so on another card, or one written since, the program may read the wrong things.
// Told on the screen, not refused and not in a box: the user may know better.
static bool szxCardChanged = false;

static void szx_card_mount(Computer* comp, bool load, const QString& snap) {
	const szxCard* c = szx_card();
	szxCardChanged = false;
	if (!comp->hw || (comp->hw->id != HW_ZXNEXT)) return;
	QString path = QString::fromLocal8Bit(c->path);
	if (szx_session) {
		// a host's path names nothing of this side's: no card, as the host's (one it names
		// was left before the STATE went in, np_szx_peek)
		if (!c->on && load && comp->sdc->image) {
			xlog(XLG_FILE, XLL_INFO, "szx: SD card out, the host has none");
			xm_next_card_none();
		}
		return;
	}
	if (!c->on) return;
	auto same = [comp, &path]() {
		return comp->sdc->image && (QFileInfo(QString::fromLocal8Bit(comp->sdc->image)).canonicalFilePath() == QFileInfo(path).canonicalFilePath());
	};
	// a program's own card (said so since; before, a card with a folder put on in a release),
	// made again with the user's set aside: with the folder, or - a program inside System/Next
	// that ran on it with nothing put on - bare
	bool own = c->own || (c->pins && sn_system_is(path));
	bool sys = own && c->pins;
	bool bare = own && !c->pins;
	vFat* in = comp->sdc->vfat;
	if (load && bare && !(same() && xm_next_launch_in() && in && !in->home)) {
		if (xm_next_launch(QFileInfo(snap).fileName(), path, QString(), QString()))
			xlog(XLG_FILE, XLL_INFO, "szx: the program's own card, System/Next from %s", c->path);
		else
			xlog(XLG_FILE, XLL_WARN, "szx: the program's own card could not be made, System/Next from %s", c->path);
	} else if (load && !same() && !sys) {
		if (QFileInfo::exists(path)) {
			xm_next_put_card(path);
			xlog(XLG_FILE, XLL_INFO, "szx: SD card %s", c->path);
		} else {
			xlog(XLG_FILE, XLL_WARN, "szx: SD card %s not found", c->path);
		}
	}
	// the folder a program from elsewhere ran in, put on the card again by the same rule
	// (one at a time, as opening one does); one named by a file holds that file alone
	if (load && c->pins && (sys || (same() && comp->sdc->vfat))) {
		QFileInfo hinf(QString::fromUtf8(c->pin[0].host));
		QString name = QString::fromUtf8(c->pin[0].name);
		bool alone = hinf.isFile();
		QString dir = alone ? hinf.absolutePath() : hinf.absoluteFilePath();
		QString file = alone ? hinf.fileName() : QString();
		vFat* vf = comp->sdc->vfat;
		int node = (vf && same() && (!sys || xm_next_launch_in())) ? vf_child(vf, 0, c->pin[0].name) : -1;
		bool there = (node >= 0) && vf->node[node].pinned && vf->node[node].hroot
			&& (QFileInfo(QString::fromUtf8(vf->node[node].hroot)).canonicalFilePath() == QFileInfo(dir).canonicalFilePath());
		// a folder is there as the rule put it, whole or empty; a file, with that file in it
		if (there) {
			int f = vfat_pin_file(vf, node);
			there = alone ? ((f >= 0) && (file == QString::fromUtf8(vf->node[f].name)))
				: (!vf->node[node].cut || (vf->node[node].child < 0));
		}
		bool gone = !there && !alone && !hinf.isDir();
		if (gone) xlog(XLG_FILE, XLL_WARN, "szx: %s, the program's folder or file, not found", c->pin[0].host);
		if (!there && (!gone || sys)) {
			QString why = (!alone && !gone && pin_huge(dir)) ? QString("it holds over %0 entries").arg(PIN_MAX) : QString();
			bool cut = alone || gone || !why.isEmpty();
			// System/Next with nothing of the program's when it is gone: an empty folder in its place
			bool ok = sys ? xm_next_launch(alone ? file : QFileInfo(dir).fileName(), path, dir, name, cut ? &file : NULL)
				: pin_put(comp, dir, name, cut ? &file : NULL, why);
			if (!ok) xlog(XLG_FILE, XLL_WARN, "szx: the program's folder %s could not go on the card", c->pin[0].host);
			else if (sys) xlog(XLG_FILE, XLL_INFO, "szx: the program's own card, System/Next from %s", c->path);
		}
	}
	szxCardChanged = c->print && (sdc_dir_print(comp->sdc) != c->print);
	if (szxCardChanged) xlog(XLG_FILE, XLL_WARN, "szx: the SD card is not as it was when the snapshot was saved");
}

// The tape and the disks an .szx links to or carries. A link that does not
// resolve is looked for beside the snapshot, as Spectaculator writes plain names
// too; a carried image is written out to a temporary file first, and goes in
// under the name it had when the file says it. See szx_exact for what is left in.
// A carried disk is unsaved if it was when saved, or if its file is gone: the
// question on exit is where it gets back to a file. Nothing is taken out for
// what the snapshot did not have; the user can keep its media out altogether,
// but for a quick load.
// a carried image's type as a file's extension: letters and digits, "" for none such
static QString szx_carried_ext(const szxMedia* m) {
	QString ext = QString::fromLatin1(m->ext).toLower();
	if (ext.isEmpty() || (ext.size() > 8)) return QString();
	for (QChar ch : ext)
		if (!((ch >= 'a') && (ch <= 'z')) && !((ch >= '0') && (ch <= '9'))) return QString();
	return ext;
}

// a file written for the drive, removed unless it is kept as the drive's own
struct szxTemp {
	QString path;
	~szxTemp() {if (!path.isEmpty()) QFile::remove(path);}
};

void szx_mount(Computer* comp, const QString& snap) {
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
	for (int i = 0; i < count; i++) {
		const szxMedia* m = &med[i];
		QString path;		// the file read
		QString name;		// the name it goes in under, when not that one
		QString link = QDir::fromNativeSeparators(QString::fromLocal8Bit(m->path));
		if (szx_session && !m->data) {
			// never opened by the host's name (np_szx_peek leaves such a STATE)
			xlog(XLG_FILE, XLL_WARN, "szx: %s not carried, not opened", m->path);
			continue;
		}
		const QString ext = szx_carried_ext(m);
		if (m->data && ext.isEmpty()) {
			xlog(XLG_FILE, XLL_WARN, "szx: the carried image of %s is of no type a file can say", m->path);
			continue;
		}
		if (m->data && !link.isEmpty()) {
			const char* in = (m->kind == SZX_MED_TAPE) ? comp->tape->path : comp->dif->flp[m->drive & 3]->path;
			bool there = in && *in && (arc_canonical(QString::fromLocal8Bit(in)) == arc_canonical(link));
			if (szx_exact ? szx_holds(comp, m, link) : there) {
				path = name = link;		// in its place already
			} else {
				QString err;
				QString entry;
				QString base = QFileInfo(arc_split(link, nullptr, &entry) ? entry : link).completeBaseName();
				path = arc_temp_file(base + "." + ext, &err);
				name = link;
			}
		} else if (m->data) {
			QString base = QFileInfo(snap).completeBaseName();
			if (base.isEmpty()) base = (m->kind == SZX_MED_TAPE) ? "tape" : "disk";
			if (m->kind != SZX_MED_TAPE) base += QString("-%1").arg(QChar('a' + m->drive));
			QString err;
			path = arc_temp_file(base + "." + ext, &err);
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
			temp.path = path;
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
			inf = file_find_hw_ext(comp->hw->id, local);
			int kind = inf ? as_kind_of(inf->id) : AS_NONE;
			if ((m->kind == SZX_MED_TAPE) ? (kind != AS_TAPE) : ((kind != AS_DISK) && (kind != AS_DISK3))) {
				xlog(XLG_FILE, XLL_WARN, "szx: %s is no image of the kind it is linked as", path.toLocal8Bit().constData());
				continue;
			}
		}
		QString as = name.isEmpty() ? path : name;	// what the drive is to say
		QByteArray asRaw = as.toLocal8Bit();
		if (m->kind == SZX_MED_TAPE) {
			const char* now = comp->tape->path;
			if (fresh || !now || (arc_canonical(QString::fromLocal8Bit(now)) != arc_canonical(as))) {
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
			if (fresh || !flp->insert || !flp->path || (arc_canonical(QString::fromLocal8Bit(flp->path)) != arc_canonical(as))) {
				if (!szx_exact && (replace_ok(comp, inf, drv) != ERR_OK)) continue;
				if (inf->load(comp, local.toLocal8Bit().data(), drv) != ERR_OK) continue;
				if (local != as) media_rename(comp, local, as);
				disk_boot(comp, drv, inf->id);		// as opening it does
				if (fresh) {
					carried |= 1 << drv;
					if (!name.isEmpty() && !arc_exists(name)) gone |= 1 << drv;
				}
			}
			flp->protect = m->protect ? 1 : 0;
			flp->trk = (m->cylinder > 127) ? 127 : m->cylinder;	// 256 tracks: a damaged file stays in them
		}
		named |= (m->kind == SZX_MED_TAPE) ? 0x10 : (1 << (m->drive & 3));
		if (szx_session) {
			// read from a STATE, now or by an earlier one: the host's name
			auto& was = sessionMedia[(m->kind == SZX_MED_TAPE) ? 4 : (m->drive & 3)];
			was = {asRaw, fresh || (was.host && (was.path == asRaw))};
		}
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
	// a session's media: as the host's machine has them, never this side's to save
	if (szx_session) carried = gone = 0;
	szx_ext_media(comp, carried, load);
	for (int i = 0; i < 4; i++)
		if (gone & (1 << i)) comp->dif->flp[i]->changed = 1;
	szx_card_mount(comp, load, snap);
	if (szxCardChanged)
		comp->msg = (char*)" the SD card has changed since this save ";
}

int np_szx_peek(const unsigned char* data, size_t size) {
	return szx_session_peek(data, size);
}

bool np_szx_put(Computer* comp, const unsigned char* data, size_t size) {
	if (comp->rzx.play) rzxStop(comp);
	if (loadSZX_buf(comp, data, size) != ERR_OK) return false;
	szx_exact = true;
	szx_session = true;
	szx_mount(comp, QString());
	szx_session = false;
	szx_exact = false;
	return true;
}
