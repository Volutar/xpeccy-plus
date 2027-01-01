#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

#include "sysnext.h"
#include "vfat_scan.h"
#include "pathways.h"
#include "xcore.h"
#include "../libxpeccy/defines.h"

QString sn_cache_dir() {
	return QString::fromLocal8Bit(conf.path.confDir.c_str()) + "/downloads/";
}

QList<snRelease> sn_releases() {
	return sn_releases_in(sn_cache_dir(), QCoreApplication::applicationDirPath());
}

QString sn_own_release(const std::string& mac) {
	const xMachine* def = mac.empty() ? nullptr : xm_find(mac);
	const HardWare* hw = def ? findHardware(def->hw.c_str()) : conf.zx ? conf.zx->hw : nullptr;
	return (hw && (hw->id == HW_ZXNEXT) && (hw->board == HWB_NEXT_KS3)) ? "26.11a" : "24.11";
}

QString sn_file_hash(const QString& path, std::function<bool()> tick) {
	QFile file(path);
	if (!file.open(QFile::ReadOnly)) return QString();
	QCryptographicHash hash(QCryptographicHash::Sha256);
	while (!file.atEnd()) {
		hash.addData(file.read(1 << 20));
		if (tick && !tick()) return QString();
	}
	return QString::fromLatin1(hash.result().toHex());
}

QString sn_tree_hash(const QString& dir, std::function<bool()> tick) {
	QList<QPair<QByteArray, QString> > rows;
	QDir root(dir);
	QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		QString path = it.next();
		QString sum = sn_file_hash(path, tick);
		if (sum.isEmpty()) return QString();
		rows.append(qMakePair(root.relativeFilePath(path).toUtf8(), sum));
	}
	// by the bytes of the path, as sort does in the C locale
	std::sort(rows.begin(), rows.end(), [](const QPair<QByteArray, QString>& a, const QPair<QByteArray, QString>& b) {
		return a.first < b.first;
	});
	QCryptographicHash hash(QCryptographicHash::Sha256);
	for (const auto& row : rows)
		hash.addData(row.second.toLatin1() + "  " + row.first + "\n");
	return QString::fromLatin1(hash.result().toHex());
}

QString sn_unpacked_root(const QString& dir) {
	QDir d(dir);
	QStringList files = d.entryList(QDir::Files | QDir::Hidden | QDir::System);
	QStringList dirs = d.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
	if (files.isEmpty() && (dirs.size() == 1)) return d.absoluteFilePath(dirs.first());
	return d.absolutePath();
}

static FILE* sn_open(const QString& path, const char* mode) {
#ifdef _WIN32
	return _wfopen(path.toStdWString().c_str(), QString(mode).toStdWString().c_str());
#else
	return fopen(QFile::encodeName(path).constData(), mode);
#endif
}

// Only the sectors with something in them are written and the file is sparse where
// the system allows, so a big card takes on the disk only what it holds.
bool sn_make_image(const QString& dir, const QString& file, qint64 size, QString* err, std::function<bool(int)> tick) {
	vFat* vf = vfat_scan_sized(dir, (unsigned int)qMin<qint64>(size / VF_SECSIZE, 0xffffffffLL));
	if (!vf) {
		*err = "The files do not fit on a card of this size";
		return false;
	}
	FILE* out = sn_open(file, "wb");
	if (!out) {
		vfat_free(vf);
		*err = "Cannot write " + QDir::toNativeSeparators(file);
		return false;
	}
#ifdef _WIN32
	DWORD got;
	DeviceIoControl((HANDLE)_get_osfhandle(_fileno(out)), FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &got, NULL);
#endif
	static const unsigned char zero[VF_SECSIZE] = {0};
	unsigned char buf[VF_SECSIZE];
	bool ok = true;
	for (unsigned int lba = 0; ok && (lba < vf->volume); lba++) {
		if (!vfat_peek(vf, lba, buf)) {
			*err = "A file of the release cannot be read";
			ok = false;
		} else if (memcmp(buf, zero, VF_SECSIZE)) {
			if (x_fseek(out, (long long)lba * VF_SECSIZE, SEEK_SET) || (fwrite(buf, VF_SECSIZE, 1, out) != 1)) {
				*err = "The disk is full";
				ok = false;
			}
		}
		if (ok && !(lba & 0x3fff) && tick && !tick(int(lba * 100.0 / vf->volume))) {
			*err = "Stopped";
			ok = false;
		}
	}
	long long bytes = (long long)vf->volume * VF_SECSIZE;
	vfat_free(vf);
	if (ok) {
		fflush(out);
#ifdef _WIN32
		// not _chsize_s, which writes the zeros out and takes the room the sparse file saves
		LARGE_INTEGER end;
		end.QuadPart = bytes;
		HANDLE h = (HANDLE)_get_osfhandle(_fileno(out));
		ok = SetFilePointerEx(h, end, NULL, FILE_BEGIN) && SetEndOfFile(h);
#else
		ok = (ftruncate(fileno(out), bytes) == 0);
#endif
		if (!ok) *err = "The disk is full";
	}
	if (fclose(out) && ok) {
		*err = "The disk is full";
		ok = false;
	}
	if (!ok) QFile::remove(file);
	return ok;
}

#define SN_ROM	"machines/next/enNextZX.rom"	// what tells a System/Next

static bool sn_has_rom(PathWays* ways) {
	const QString rom = ways->picked() + "/" SN_ROM;
	return !ways->leftOut(rom) && QFileInfo(rom).isFile();
}

static bool sn_has_rom(const QString& dir) {
	PathWays ways(dir);
	return sn_has_rom(&ways);
}

bool sn_card_ok(const QString& path) {
	QFileInfo inf(path);
	if (inf.isDir()) return sn_has_rom(path);
	if (!inf.isFile()) return false;
	SDCard* sdc = sdcCreate();
	if (!sdc) return false;
	sdcSetImage(sdc, path.toLocal8Bit().constData());
	bool ok = sdc_has_file(sdc, SN_ROM) != 0;
	sdcDestroy(sdc);
	return ok;
}

// == System/Next for programs from elsewhere ==
// <config>/next-system/<release>/ holds a release as its archive has it, with <release>.ok
// beside it once it was checked. A program's card is made of it and never writes there.

static QString sn_system_root() {
	return QString::fromLocal8Bit(conf.path.confDir.c_str()) + "/next-system";
}

static bool sn_system_ready(const QString& dir) {
	PathWays ways(dir);
	return !ways.leftOut(dir + ".ok") && QFileInfo(dir + ".ok").isFile() && sn_has_rom(&ways);
}

// a release's archive unpacked into its folder there, the tree checked when it is known.
// *bad: the archive is not the release, or may not be; else what failed is the disk
static QString sn_system_make(const snRelease& rel, QString* err, bool* bad) {
	QString dir = sn_system_root() + "/" + rel.release;
	QString part = dir + ".part";
	QDir(part).removeRecursively();
	QDir(dir).removeRecursively();		// not checked: left by a run that stopped short
	QFile::remove(dir + ".ok");
	qint64 start = QDateTime::currentMSecsSinceEpoch();
	bool known = !rel.archiveSha.isEmpty() && (sn_file_hash(rel.local) == rel.archiveSha);
	bool failed = !sn_unpack_archive(rel.local, part, err);
	*bad = failed && !known;
	QString root = sn_unpacked_root(part);
	QString sum;
	if (failed) {
		*err = QFileInfo(rel.local).fileName() + ": " + *err;	// the unpacker does not name it
	} else if (!QFileInfo(root + "/" SN_ROM).isFile()) {
		*err = QDir::toNativeSeparators(rel.local) + " is not a System/Next release";
		*bad = true;
	} else if (!known && rel.checked() && ((sum = sn_tree_hash(root)) != rel.treeSha)) {
		*err = QString("The files of %0 do not match System/Next %1").arg(QDir::toNativeSeparators(rel.local), rel.release);
		*bad = true;
	} else if (!QDir().rename(root, dir)) {
		*err = "Cannot write into " + QDir::toNativeSeparators(sn_system_root());
	} else {
		QFile ok(dir + ".ok");
		if (ok.open(QFile::WriteOnly)) ok.write((known ? rel.treeSha : sum.isEmpty() ? QString("unchecked") : sum).toLatin1() + "\n");
		if (!ok.isOpen()) *err = "Cannot write into " + QDir::toNativeSeparators(sn_system_root());
	}
	QDir(part).removeRecursively();
	// a download that is not the release goes, so the next try downloads it again
	if (*bad && rel.cached) QFile::remove(rel.local);
	if (!err->isEmpty()) {
		QDir(dir).removeRecursively();
		return QString();
	}
	xlog(XLG_FILE, XLL_INFO, "next: System/Next %s unpacked from %s in %lli ms", rel.release.toUtf8().constData(),
		rel.local.toUtf8().constData(), QDateTime::currentMSecsSinceEpoch() - start);
	return dir;
}

QString sn_system_dir(QString* err, const std::string& mac) {
	err->clear();
	if (!conf.path.nextSystem.empty()) {
		QString dir = QString::fromLocal8Bit(conf.path.nextSystem.c_str());
		if (sn_has_rom(dir)) return dir;
		*err = "There is no System/Next in " + QDir::toNativeSeparators(dir);
		return QString();
	}
	QList<snRelease> rels = sn_releases();
	foreach(QFileInfo inf, QDir(sn_system_root()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
		if (sn_system_ready(inf.absoluteFilePath())) sn_add_unpacked(&rels, inf.fileName(), sn_system_root() + "/" + inf.fileName());
	}
	const QString own = sn_own_release(mac);
	int pick = sn_pick(rels, own, true);
	while (pick >= 0) {
		const snRelease rel = rels.takeAt(pick);
		if (!rel.unpacked.isEmpty()) return rel.unpacked;
		QString why;
		bool bad = false;
		QString made = sn_system_make(rel, &why, &bad);
		if (!made.isEmpty()) return made;
		xlog(XLG_FILE, XLL_WARN, "next: %s", why.toUtf8().constData());
		if (err->isEmpty()) *err = why;
		// no room, or no writing there: another archive would fail too, one unpacked already will do
		if (!bad)
			for (snRelease& other : rels) other.local.clear();
		pick = sn_pick(rels, own, true);
	}
	// last: a folder there may be someone's card, booted and changed since
	QString beside = QString::fromLocal8Bit(conf.path.sysnextDir.c_str());
	if (!beside.isEmpty() && sn_has_rom(beside)) {
		err->clear();
		return beside;
	}
	if (err->isEmpty()) *err = "No System/Next release is here to start it from";
	return QString();
}

QStringList sn_system_here(const std::string& mac) {
	QStringList res;
	const QString own = sn_own_release(mac);
	foreach(QFileInfo inf, QDir(sn_system_root()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
		const QString dir = sn_system_root() + "/" + inf.fileName();
		if (!sn_system_ready(dir)) continue;
		if (inf.fileName() == own) res.prepend(dir);
		else res.append(dir);
	}
	if (!conf.path.nextSystem.empty()) {
		const QString dir = QString::fromLocal8Bit(conf.path.nextSystem.c_str());
		if (sn_has_rom(dir)) res.prepend(dir);
	}
	return res;
}

// where a folder of the settings really is, asked every time (a junction may be repointed)
static QString sn_real_of(const std::string& path) {
	return vfat_real_dir(QString::fromLocal8Bit(path.c_str()));
}

// compared where they really are: a junction or subst of the config's folder is the same one
bool sn_system_is(const QString& path, bool beside) {
	if (!QFileInfo(path).isDir()) return false;
	QString real = vfat_real_dir(path);
	if (!conf.path.nextSystem.empty() && (real == sn_real_of(conf.path.nextSystem)))
		return true;
	if (beside && !conf.path.sysnextDir.empty() && (real == sn_real_of(conf.path.sysnextDir)))
		return true;
	// in this config's next-system/ or another's: checked, its .ok beside it - beside the name
	// it has there (a release that is itself a junction) or beside where it really is
	return sn_system_ready(path) || sn_system_ready(real);
}

QString sn_default_path(bool image) {
	QString dir = QString::fromLocal8Bit(conf.path.confDir.c_str());
	return QDir::toNativeSeparators(QDir::cleanPath(dir + (image ? "/next-sd.img" : "/next-sd")));
}
