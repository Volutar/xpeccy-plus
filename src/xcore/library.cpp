// The online library's list and files on this disk (library.h)

#include "library.h"

#include <QCryptographicHash>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

#include "arcpath.h"
#include "fileput.h"
#include "xcore.h"
#include "zxart.h"

// ------------------------------------------------------------------ the list

QString library_newer() {
	return QFileInfo(library_cache()).path() + "/zxdb.txt.gz";
}

QString library_zxart() {
	return QFileInfo(library_cache()).path() + "/zxart.txt.gz";
}

bool library_ahead(const std::string& date) {
	const QDate day = QDate::fromString(lib_str(date), Qt::ISODate);
	return !day.isValid() || (day > QDate::currentDate().addDays(3));
}

std::string library_sum(const zxdbList& list) {
	const std::string& text = list.whole();
	return QCryptographicHash::hash(QByteArray::fromRawData(text.data(), (int)text.size()), QCryptographicHash::Sha256).toHex().toStdString();
}

bool library_read(zxdbList* list, QString* err) {
	const QString paths[2] = {library_dir() + "/zxdb.txt.gz", library_newer()};
	QByteArray data[2];
	std::string date[2];
	QString why;		// about the program's own
	for (int i = 0; i < 2; i++) {
		QFile file(paths[i]);
		if (file.open(QFile::ReadOnly)) data[i] = file.readAll();
		else if (i == 0) why = file.errorString();
		date[i] = zxdb_date(data[i].constData(), (size_t)data[i].size());
	}
	const int first = (!library_ahead(date[1]) && (date[1] >= date[0])) ? 1 : 0;	// of one day: made again since
	for (int i : {first, 1 - first}) {
		std::string bad;
		if (data[i].isEmpty()) continue;
		if (list->load(data[i].constData(), (size_t)data[i].size(), &bad)) return true;
		if (i == 0) why = lib_str(bad);
	}
	*err = QString("Cannot read %0: %1").arg(QDir::toNativeSeparators(paths[0]), why);
	return false;
}

// ------------------------------------------------------------------ the files

QString library_inside(const QString& path) {
	const QString dir = QFileInfo(library_cache()).canonicalFilePath();
	const QFileInfo info(path);
	const QString at = QFileInfo(info.path()).canonicalFilePath() + "/";
#ifdef _WIN32
	const bool in = at.startsWith(dir + "/", Qt::CaseInsensitive);
#else
	const bool in = at.startsWith(dir + "/");
#endif
	return (in && !dir.isEmpty()) ? at.mid(dir.size()) + info.fileName() : QString();
}

// the cache may be deleted: what the user saves goes elsewhere
QString library_keep(const QString& path) {
	if (library_inside(path).isEmpty()) return path;
	const QString name = QFileInfo(path).fileName();
	const QString last = QDir(QString::fromLocal8Bit(conf.lastDir.c_str())).filePath(name);
	return (conf.lastDir.empty() || !library_inside(last).isEmpty()) ? QDir::home().filePath(name) : last;
}

QString library_path(const std::string& path) {
	const QString local = lib_str(zxdb_local(path));
	return local.isEmpty() ? local : library_cache() + "/" + local;
}

QString library_url(const std::string& path) {
	return lib_str(zxart_is_path(path) ? zxart_url(path) : zxdb_url(path));
}

bool library_kept(const QString& path) {
	const qint64 size = QFileInfo(path).size();
	if (path.endsWith(".pok", Qt::CaseInsensitive) && (size > LIB_POK_MAX)) return false;
	return lib_is_scr(path) ? (size == SCR_SIZE) : (size > 0);
}

// Something in the archive is whole. Three bad files are enough to say no: each may take
// a while. With nowhere to unpack to, or no room there, it cannot be told, and the archive
// is kept.
static bool lib_unpacks(const QString& path, QString* err) {
	const QVector<arcEntry>* in = arc_entries(path, err);
	if (!in) return false;
	QString none;
	const QString temp = arc_temp_file("check", &none);
	if (temp.isEmpty()) return true;
	*err = "The archive is empty";
	int bad = 0;
	for (const arcEntry& ent : QVector<arcEntry>(*in)) {
		if (ent.folder) continue;
		if (!arc_local(arc_join(path, ent.name), err).isEmpty()) return true;
		const qint64 room = QStorageInfo(QFileInfo(temp).path()).bytesAvailable();
		if ((room >= 0) && (ent.size + (1 << 20) > room)) return true;
		if (++bad == 3) break;
	}
	return false;
}

// not a page saying something in place of the file
static bool lib_looks_right(const QString& path, const QByteArray& data) {
	if (data.isEmpty()) return false;
	if (arc_type(path) == ARC_ZIP) return data.startsWith("PK");
	if (lib_is_scr(path)) return data.size() == SCR_SIZE;
	return lib_is_giga(path, data.size()) || !data.trimmed().startsWith('<');
}

bool library_put(const QString& path, const QByteArray& data, QString* err) {
	const QString name = QFileInfo(path).fileName();
	const bool zip = arc_type(path) == ARC_ZIP;
	if (!lib_looks_right(path, data)) {
		*err = QString("The server sent something other than %0").arg(name);
		return false;
	}
	if (!QDir().mkpath(QFileInfo(path).path()) || !file_put(path, data)) {
		*err = "Cannot write " + QDir::toNativeSeparators(path);
		return false;
	}
	QString why;
	if (zip && !lib_unpacks(path, &why)) {
		QFile::remove(path);		// not kept: the next try downloads it again
		*err = QString("%0 cannot be read: %1").arg(name, why);
		return false;
	}
	return true;
}

// ------------------------------------------------------------------ the cheats

std::string library_cheats(const QString& image, const QString& hash) {
	QString archive;
	const QString file = library_inside(arc_split(image, &archive) ? archive : image);
	int id = 0;
	QFile known(library_dir() + "/images.txt.gz");
	if (known.open(QFile::ReadOnly)) {
		const QByteArray data = known.readAll();
		id = zxdb_image(data.constData(), (size_t)data.size(), hash.toStdString());
	}
	if (!id && file.isEmpty()) return std::string();
	zxdbList list;
	QString err;
	if (!library_read(&list, &err)) return std::string();
	for (int idx : {file.isEmpty() ? -1 : list.holder(file.toUtf8().constData()), list.entry(id)}) {
		const std::string path = (idx < 0) ? std::string() : list.poke(idx);
		if (!path.empty()) return path;
	}
	return std::string();
}
