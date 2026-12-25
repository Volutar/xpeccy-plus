#include "arcpath.h"
#include "../libxpeccy/filetypes/filetypes.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QMap>
#include <QRegularExpression>
#include <QThread>

#ifndef _WIN32
#include <unistd.h>
#endif
#include <memory>
#include <mutex>

bool arc_split(const QString& path, QString* archive, QString* entry) {
	const QString clean = QDir::fromNativeSeparators(path);
	// the first prefix that is an archive file: a file has nothing under it but its entries
	for (int at = clean.indexOf('/'); at >= 0; at = clean.indexOf('/', at + 1)) {
		const QString head = clean.left(at);
		if ((arc_type(head) == ARC_NONE) || !QFileInfo(head).isFile()) continue;
		const QString rest = clean.mid(at + 1);
		if (rest.isEmpty()) return false;
		if (archive) *archive = head;
		if (entry) *entry = rest;
		return true;
	}
	return false;
}

bool arc_not_file(const QString& path) {
	const QString clean = QDir::fromNativeSeparators(path);
	for (int at = clean.indexOf('/'); at >= 0; at = clean.indexOf('/', at + 1)) {
		const QString head = clean.left(at);
		if ((arc_type(head) != ARC_NONE) && x_is_device(head.toLocal8Bit().constData())) return true;
	}
	return x_is_device(path.toLocal8Bit().constData());
}

bool arc_device_name(const QString& name) {
	static const QRegularExpression device("^(con|prn|aux|nul|conin\\$|conout\\$|clock\\$|com[0-9\\x{00b9}\\x{00b2}\\x{00b3}]|lpt[0-9\\x{00b9}\\x{00b2}\\x{00b3}])$",
		QRegularExpression::CaseInsensitiveOption);
	return device.match(name.section('.', 0, 0).trimmed()).hasMatch();
}

QString arc_join(const QString& archive, const QString& entry) {
	return QDir::fromNativeSeparators(archive) + "/" + entry;
}

bool arc_bare(const QString& path) {
	return (arc_type(path) != ARC_NONE) && QFileInfo(path).isFile();
}

QString arc_name(const QString& path) {
	QString archive, entry;
	if (!arc_split(path, &archive, &entry)) return QFileInfo(path).fileName();
	return QFileInfo(archive).fileName() + " > " + QFileInfo(entry).fileName();
}

QString arc_shown(const QString& path) {
	const QString full = QDir::cleanPath(QFileInfo(path).absoluteFilePath());	// the command line's may be relative
	QString file = full;
	arc_split(full, &file);
	const int name = file.lastIndexOf('/') + 1;
	return ARC_DIM + QDir::toNativeSeparators(full.left(name)) + ARC_LIT + QDir::toNativeSeparators(full.mid(name));
}

bool arc_exists(const QString& path) {
	QString archive;
	return arc_split(path, &archive) ? QFileInfo(archive).isFile() : QFileInfo::exists(path);
}

QString arc_canonical(const QString& path) {
	QString archive, entry;
	if (!arc_split(path, &archive, &entry)) return QFileInfo(path).canonicalFilePath();
	const QString head = QFileInfo(archive).canonicalFilePath();
	return head.isEmpty() ? head : arc_join(head, entry);
}

QString arc_beside(const QString& path, const QString& ext) {
	QString archive, entry;
	const bool arch = arc_split(path, &archive, &entry);
	if (!arch) {
		archive = path;
		entry = path;
	}
	const QFileInfo image(entry);
	QString name = ext.isEmpty() ? image.fileName() : image.completeBaseName() + ext;
	if (arch && arc_device_name(name)) name.prepend('_');
	return QFileInfo(archive).dir().filePath(name);
}

/* The temporary folder
 *
 * One per running program, <temp>/xpeccy-media-<pid>, holding a lock while it runs;
 * every entry unpacked goes to a numbered folder of its own in it, under its own file
 * name, since loaders and the type pick go by the name. A folder whose lock no running
 * program holds is a crashed run's and is removed.
 */

static const char arc_prefix[] = "xpeccy-media-";

static QString arc_root() {
	static const QString root = QDir(QDir::tempPath()).filePath(
		arc_prefix + QString::number(QCoreApplication::applicationPid()));
	return root;
}

static std::unique_ptr<QLockFile> arc_lock;
// a tape or a disk is unpacked on a thread of its own while the menus read archives
static std::recursive_mutex arc_mtx;

void arc_start() {
	QDir temp(QDir::tempPath());
	const QFileInfoList found = temp.entryInfoList({QString(arc_prefix) + "*"}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
	for (const QFileInfo& one : found) {
		const QString dir = temp.filePath(one.fileName());
		if (dir == arc_root()) continue;
#ifndef _WIN32
		if (one.ownerId() != getuid()) continue;	// a temporary folder all users share
#endif
		QLockFile lock(QDir(dir).filePath("lock"));
		if (!lock.tryLock(0)) continue;		// a program running now
		// emptied under the lock, then only an empty one goes: a program starting now may take it
		const QStringList subs = QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
		for (const QString& sub : subs) QDir(QDir(dir).filePath(sub)).removeRecursively();
		lock.unlock();
		temp.rmdir(one.fileName());
	}
}

void arc_finish() {
	std::lock_guard<std::recursive_mutex> hold(arc_mtx);
	if (!arc_lock) return;
	arc_lock->unlock();
	arc_lock.reset();
	QDir(arc_root()).removeRecursively();
}

static bool arc_fail(QString* err, const QString& message) {
	*err = message;
	return false;
}

static bool arc_own_root(QString* err) {
	if (arc_lock) return true;
	// another copy's arc_start() may hold a folder with no owner yet for a moment, or remove it
	for (int i = 0; i < 20; i++) {
		if (i) QThread::msleep(50);
		if (!QDir().mkpath(arc_root())) continue;
		std::unique_ptr<QLockFile> lock(new QLockFile(QDir(arc_root()).filePath("lock")));
		if (!lock->tryLock(0)) continue;
		arc_lock = std::move(lock);
		return true;
	}
	if (!QFileInfo(arc_root()).isDir())
		return arc_fail(err, "Cannot make the folder for unpacked images in " + QDir::toNativeSeparators(QDir::tempPath()));
	return arc_fail(err, "The folder for unpacked images is in use");
}

// a file name any system takes, its extension kept
static QString arc_file_name(const QString& entry) {
	QString name = QFileInfo(entry).fileName();
	for (QChar& ch : name) {
		if ((ch.unicode() < 32) || QString("<>:\"|?*\\/").contains(ch)) ch = '_';
	}
	while (name.endsWith('.') || name.endsWith(' ')) name.chop(1);
	if (arc_device_name(name)) name.prepend('_');
	return name.isEmpty() ? QString("image") : name;
}

// what was read or unpacked, kept while the archive stays the same file
struct arcKept {
	qint64 size = -1;
	QDateTime time;
	QVector<arcEntry> entries;
	QMap<QString, QString> copies;		// entry -> its unpacked copy
};

static QMap<QString, arcKept> arc_kept;

static arcKept* arc_keep(const QString& archive) {
	const QFileInfo info(archive);
	const QString key = info.canonicalFilePath();
	if (key.isEmpty()) return nullptr;
	arcKept& kept = arc_kept[key];
	if ((kept.size != info.size()) || (kept.time != info.lastModified())) {
		kept = arcKept();
		kept.size = info.size();
		kept.time = info.lastModified();
	}
	return &kept;
}

const QVector<arcEntry>* arc_entries(const QString& archive, QString* err) {
	std::lock_guard<std::recursive_mutex> hold(arc_mtx);
	arcKept* kept = arc_keep(archive);
	if (!kept) {
		arc_fail(err, QDir::toNativeSeparators(archive) + " is not there");
		return nullptr;
	}
	if (kept->entries.isEmpty() && !arc_list(archive, &kept->entries, err)) {
		kept->size = -1;		// read again next time
		return nullptr;
	}
	return &kept->entries;
}

QString arc_temp_file(const QString& name, QString* err) {
	std::lock_guard<std::recursive_mutex> hold(arc_mtx);
	if (!arc_own_root(err)) return QString();
	static int count = 0;
	const QString dir = QDir(arc_root()).filePath(QString("t%1").arg(++count));
	if (!QDir().mkpath(dir)) {
		arc_fail(err, "Cannot make a folder for a temporary file");
		return QString();
	}
	return QDir(dir).filePath(arc_file_name(name));
}

QString arc_local(const QString& path, QString* err) {
	QString archive, entry;
	if (!arc_split(path, &archive, &entry)) return path;
	std::lock_guard<std::recursive_mutex> hold(arc_mtx);
	arcKept* kept = arc_keep(archive);
	if (!kept) {
		arc_fail(err, QDir::toNativeSeparators(archive) + " is not there");
		return QString();
	}
	const QString have = kept->copies.value(entry);
	if (!have.isEmpty() && QFileInfo(have).isFile()) return have;
	if (!arc_own_root(err)) return QString();
	static int count = 0;
	const QString dir = QDir(arc_root()).filePath(QString::number(++count));
	if (!QDir().mkpath(dir)) {
		arc_fail(err, "Cannot make the folder for unpacked images");
		return QString();
	}
	const QString copy = QDir(dir).filePath(arc_file_name(entry));
	if (!arc_extract(archive, entry, copy, err)) {
		QDir(dir).removeRecursively();
		return QString();
	}
	kept->copies.insert(entry, copy);
	return copy;
}
