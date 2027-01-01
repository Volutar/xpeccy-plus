#ifdef __linux__

#include "appimage.h"
#include "fileassoc.h"
#include "fileput.h"
#include "../libxpeccy/xlog.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QProcess>
#include <QStandardPaths>
#include <algorithm>

// Linux: a .desktop file says which program, mime types tell the files apart, and the user's
// mimeapps.list says which program a type opens with. A package brings its own .desktop; each
// AppImage or build in a folder gets one of ours, not in the menus, named by where it is.
// https://specifications.freedesktop.org/mime-apps/latest/

#define FA_PKG		"xpeccy-plus.desktop"		// a package's
#define FA_OWN		"xpeccy-plus-files-"		// starts the names of ours
#define FA_ICON		"xpeccy-plus-files"
#define FA_XML		"xpeccy-plus-files.xml"

static QString data_dir() {
	return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
}

static QString conf_dir_xdg() {
	return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
}

static QString fa_exe() {
	const QString image = appimage_path();
	if (!image.isEmpty()) return image;
	const QFileInfo inf(QCoreApplication::applicationFilePath());
	// Nix starts the program through a script beside it, which sets Qt's folders
	QString name = inf.fileName();
	if (name.startsWith('.') && name.endsWith("-wrapped")) {
		name = inf.path() + "/" + name.mid(1).chopped(8);
		if (QFileInfo::exists(name)) return name;
	}
	return inf.filePath();
}

// started from where a package put it
static bool is_package() {
	if (!appimage_path().isEmpty()) return false;
	const QString exe = QStandardPaths::findExecutable("xpeccy-plus");
	if (exe.isEmpty() || (QFileInfo(exe).canonicalFilePath() != QFileInfo(fa_exe()).canonicalFilePath())) return false;
	const QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
	for (const QString& dir : dirs)
		if ((dir != data_dir()) && QFileInfo::exists(dir + "/applications/" FA_PKG)) return true;
	return false;
}

static QByteArray own_id() {
	if (is_package()) return FA_PKG;
	return FA_OWN + QCryptographicHash::hash(fa_exe().toUtf8(), QCryptographicHash::Sha1).toHex().left(8) + ".desktop";
}

static bool is_ours(const QByteArray& id) {
	return (id == FA_PKG) || id.startsWith(FA_OWN);
}

static QList<QByteArray> read_lines(const QString& path) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) return QList<QByteArray>();
	QList<QByteArray> res = file.readAll().split('\n');
	if (res.last().isEmpty()) res.removeLast();
	return res;
}

static bool write_all(const QString& path, const QByteArray& data) {
	QDir().mkpath(QFileInfo(path).path());
	return file_put(path, data);	// follows a link, as dotfiles are often kept
}

// The line of the key in the group, -1: none; *end: where the group ends, -1: there is no group.
// A group or a key may be there twice: the last one is what the system goes by.
static int ini_find(const QList<QByteArray>& lines, const QByteArray& group, const QByteArray& key, int* end = nullptr) {
	bool in = false;
	int last = -1, res = -1;
	for (int i = 0; i < lines.size(); i++) {
		const QByteArray line = lines[i].trimmed();
		if (line.startsWith('[')) {
			in = (line == "[" + group + "]");
			if (in) last = i + 1;
			continue;
		}
		if (!in || line.isEmpty()) continue;
		last = i + 1;
		const int eq = line.indexOf('=');
		if ((eq > 0) && !line.startsWith('#') && (line.left(eq).trimmed() == key)) res = i;
	}
	if (end) *end = last;
	return res;
}

static QByteArray ini_get(const QList<QByteArray>& lines, const QByteArray& group, const QByteArray& key) {
	const int i = ini_find(lines, group, key);
	return (i < 0) ? QByteArray() : lines[i].mid(lines[i].indexOf('=') + 1).trimmed();
}

static QList<QByteArray> ini_list(const QList<QByteArray>& lines, const QByteArray& group, const QByteArray& key) {
	QList<QByteArray> res;
	for (const QByteArray& one : ini_get(lines, group, key).split(';'))
		if (!one.trimmed().isEmpty()) res.append(one.trimmed());
	return res;
}

// an empty list: the line goes
static void ini_put(QList<QByteArray>& lines, const QByteArray& group, const QByteArray& key, const QList<QByteArray>& list) {
	int end;
	int i = ini_find(lines, group, key, &end);
	if (list.isEmpty()) {
		if (i >= 0) lines.removeAt(i);
		// the one before it, if there twice, would come back to life: ours is not to
		while ((i = ini_find(lines, group, key)) >= 0) {
			const QList<QByteArray> was = ini_list(lines, group, key);
			if (!was.isEmpty() && std::none_of(was.begin(), was.end(), is_ours)) break;
			lines.removeAt(i);
		}
		return;
	}
	const QByteArray line = key + "=" + list.join(';') + ";";
	if (i >= 0) {
		lines[i] = line;
		return;
	}
	if (end < 0) {
		if (!lines.isEmpty() && !lines.last().trimmed().isEmpty()) lines.append("");
		lines.append("[" + group + "]");
		end = lines.size();
	}
	lines.insert(end, line);
}

#define INI_DEF		"Default Applications"
#define INI_ADD		"Added Associations"
#define INI_DEL		"Removed Associations"
#define INI_APP		"Desktop Entry"

static QList<QByteArray> mimes(const xFaType& type) {
	return QByteArray(type.mime).split(';');
}

// a desktop's own list comes before the common one
static QStringList list_names() {
	QStringList res;
	const QStringList desks = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(':');
	for (const QString& desk : desks)
		if (!desk.isEmpty()) res.append(desk.toLower() + "-mimeapps.list");
	res.append("mimeapps.list");
	return res;
}

static QString desktop_path(const QByteArray& id) {
	const QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
	QString sub = QString::fromUtf8(id);		// a-b.desktop may be a/b.desktop
	const int dash = sub.indexOf('-');
	if (dash > 0) sub[dash] = '/';
	for (const QString& dir : dirs) {
		for (const QString& name : {QString::fromUtf8(id), sub}) {
			const QString path = dir + "/applications/" + name;
			if (QFileInfo::exists(path)) return path;
		}
	}
	return QString();
}

static QByteArray unescape(QByteArray txt) {
	return txt.replace("\\\\", "\\");
}

static QString own_path(const QByteArray& id) {
	return data_dir() + "/applications/" + QString::fromUtf8(id);
}

// the program of a .desktop of ours; empty: there is none
static QString own_exe(const QByteArray& id) {
	return QString::fromUtf8(unescape(ini_get(read_lines(own_path(id)), INI_APP, "TryExec")));
}

static QList<QByteArray> own_ids() {
	QList<QByteArray> res;
	for (const QString& name : QDir(data_dir() + "/applications").entryList({FA_OWN "*.desktop"}, QDir::Files)) res.append(name.toUtf8());
	return res;
}

// nothing starts by it
static bool is_dead(const QByteArray& id) {
	if (id == FA_PKG) return desktop_path(id).isEmpty();
	return !QFileInfo::exists(own_exe(id));
}

// the system passes over a .desktop whose program is gone
static bool can_open(const QByteArray& id) {
	return !desktop_path(id).isEmpty() && !(is_ours(id) && is_dead(id));
}

// what the system opens a type with
static QByteArray default_id(const QByteArray& mime) {
	QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation);
	const QStringList data = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
	for (const QString& dir : data) dirs.append(dir + "/applications");
	const QStringList names = list_names();
	QList<QByteArray> added, removed;
	for (const QString& dir : dirs) {
		for (const QString& name : names) {
			const QList<QByteArray> lines = read_lines(dir + "/" + name);
			if (lines.isEmpty()) continue;
			for (const QByteArray& id : ini_list(lines, INI_DEF, mime))
				if (can_open(id)) return id;
			added += ini_list(lines, INI_ADD, mime);
			removed += ini_list(lines, INI_DEL, mime);
		}
	}
	for (const QByteArray& id : added)
		if (can_open(id)) return id;
	for (const QString& dir : data)
		for (const QByteArray& id : ini_list(read_lines(dir + "/applications/mimeinfo.cache"), "MIME Cache", mime))
			if (!removed.contains(id) && can_open(id)) return id;
	return QByteArray();
}

static QList<QByteArray> user_list() {
	return read_lines(conf_dir_xdg() + "/mimeapps.list");
}

// the user's list has the program for every type of the format; no program: any of ours
static bool is_put(const QList<QByteArray>& lines, const xFaType& type, const QByteArray& id) {
	for (const QByteArray& mime : mimes(type)) {
		bool has = false;
		for (const QByteArray& one : ini_list(lines, INI_DEF, mime)) has |= id.isEmpty() ? is_ours(one) : (one == id);
		if (!has) return false;
	}
	return true;
}

static QStringList put_exts(const QByteArray& id = QByteArray()) {
	const QList<QByteArray> lines = user_list();
	QStringList res;
	for (const xFaType& type : fa_types())
		if (is_put(lines, type, id)) res.append(type.ext);
	return res;
}

bool fa_able() {
	return !QStandardPaths::findExecutable("update-mime-database").isEmpty();
}

static xFaState state_of(const xFaType& type, const QByteArray& own, bool put) {
	xFaState st;
	st.put = put;
	QByteArray id;
	if (st.put && !type.known) {	// the file is of our type by now; Qt may not have seen it yet
		id = default_id(type.mime);
	} else {
		const QList<QMimeType> list = QMimeDatabase().mimeTypesForFileName(QString("a.") + type.ext);
		for (const QMimeType& mime : list) {
			id = default_id(mime.name().toLatin1());
			if (!id.isEmpty()) break;
		}
	}
	if (id.isEmpty()) return st;
	if (id == own) {
		st.kind = FAS_OURS;
	} else if (is_ours(id)) {
		st.kind = FAS_COPY;
		st.prog = QFileInfo((id == FA_PKG) ? QStandardPaths::findExecutable("xpeccy-plus") : own_exe(id)).path();
	} else {
		st.kind = FAS_OTHER;
		st.prog = QString::fromUtf8(ini_get(read_lines(desktop_path(id)), INI_APP, "Name"));
		if (st.prog.isEmpty()) st.prog = QString::fromUtf8(id);
	}
	return st;
}

QList<xFaState> fa_states(const QList<xFaType>& types) {
	const QByteArray own = own_id();
	const QList<QByteArray> lines = user_list();
	const bool mine = (own == FA_PKG) || (own_exe(own) == fa_exe());
	QList<xFaState> res;
	for (const xFaType& type : types) res.append(state_of(type, own, mine && is_put(lines, type, own)));
	return res;
}

static void run_tool(const QString& name, const QStringList& args) {
	const QString exe = QStandardPaths::findExecutable(name);
	if (exe.isEmpty()) return;
	QProcess proc;
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	// the system's program is not to take the AppImage's Qt
	for (const char* var : {"LD_LIBRARY_PATH", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH"}) env.remove(var);
	proc.setProcessEnvironment(env);
	proc.start(exe, args);
	if (!proc.waitForFinished(15000) || proc.exitCode())
		xlog(XLG_APP, XLL_WARN, "file types: %s failed: %s", qPrintable(name), proc.readAllStandardError().constData());
}

// Exec= has two rules, one over the other: the quoted argument's, then the string's. GLib looks
// for the program before it makes "%%" one "%", so such a path is an argument of env
static QByteArray exec_arg(const QString& path) {
	QByteArray res;
	for (const char c : path.toUtf8()) {
		if (strchr("\"`$\\", c)) res += '\\';
		if (c == '%') res += '%';
		res += c;
	}
	return (path.contains('%') ? "env \"" : "\"") + res.replace("\\", "\\\\") + "\"";
}

// the .desktop of this program for these formats; with none of them, gone
static bool write_desktop(const QByteArray& own, const QStringList& exts) {
	if (own == FA_PKG) return true;
	if (exts.isEmpty()) {
		QFile::remove(own_path(own));
		return true;
	}
	QByteArray types;
	for (const xFaType& type : fa_types())
		if (exts.contains(type.ext)) types += QByteArray(type.mime) + ";";
	return write_all(own_path(own), "[Desktop Entry]\nType=Application\nName=Xpeccy+\nComment=ZX Spectrum emulator\nExec=" + exec_arg(fa_exe())
		+ " %F\nTryExec=" + fa_exe().toUtf8().replace("\\", "\\\\") + "\nIcon=" FA_ICON "\nNoDisplay=true\nStartupNotify=true\nMimeType=" + types + "\n");
}

// the types of every format put for any copy, and the system told
static bool write_types() {
	const QStringList exts = put_exts();
	const bool own = !own_ids().isEmpty();
	QByteArray xml;
	for (const xFaType& type : fa_types()) {
		if (type.known || !exts.contains(type.ext)) continue;
		// over the system's 50: a .tap is a Commodore's there as well
		xml += QByteArray("\t<mime-type type=\"") + type.mime + "\">\n\t\t<comment>" + type.name + "</comment>\n\t\t<icon name=\""
			+ (own ? FA_ICON : "xpeccy-plus") + "\"/>\n\t\t<glob pattern=\"*." + type.ext + "\" weight=\"80\"/>\n\t</mime-type>\n";
	}
	const QString data = data_dir(), pack = data + "/mime/packages/" FA_XML;
	const QString icon = data + "/icons/hicolor/256x256/apps/" FA_ICON ".png";
	bool ok = true;
	if (xml.isEmpty()) QFile::remove(pack);
	else ok = write_all(pack, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n" + xml + "</mime-info>\n");
	QFile pic(":/images/icons/xpeccy-plus-256.png");
	if (!own) QFile::remove(icon);
	else if (!QFileInfo::exists(icon) && pic.open(QIODevice::ReadOnly)) write_all(icon, pic.readAll());
	if (QFileInfo::exists(data + "/mime/packages")) run_tool("update-mime-database", {data + "/mime"});
	if (QFileInfo::exists(data + "/applications")) run_tool("update-desktop-database", {data + "/applications"});
	if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("KDE"))
		run_tool((qEnvironmentVariable("KDE_SESSION_VERSION") == "6") ? "kbuildsycoca6" : "kbuildsycoca5", {});
	return ok;
}

// every list of the user's through edit(); what went wrong, empty: nothing
template <typename Edit> static QString edit_lists(Edit edit) {
	for (const QString& name : list_names()) {
		const QString path = conf_dir_xdg() + "/" + name;
		if (QFileInfo::exists(path) && !QFileInfo(path).isReadable()) return QString("%0 cannot be read.").arg(path);
		QList<QByteArray> lines = read_lines(path);
		const QList<QByteArray> was = lines;
		edit(lines, name == "mimeapps.list");
		if (lines == was) continue;
		if (!write_all(path, lines.isEmpty() ? QByteArray() : (lines.join('\n') + "\n"))) return QString("%0 cannot be written.").arg(path);
	}
	return QString();
}

static QString no_files() {
	return QString("Some files in %0 cannot be written.").arg(data_dir());
}

QString fa_apply(const QList<xFaType>& on, const QList<xFaType>& off) {
	if (on.isEmpty() && off.isEmpty()) return QString();
	const QByteArray own = own_id();
	QStringList exts = put_exts(own);
	for (const xFaType& type : off) exts.removeAll(type.ext);
	for (const xFaType& type : on)
		if (!exts.contains(type.ext)) exts.append(type.ext);
	// before the lists, so that they never name a file that is not there
	if (!exts.isEmpty() && !write_desktop(own, exts)) return no_files();
	QString err = edit_lists([&](QList<QByteArray>& lines, bool common) {
		for (const xFaType& type : off) {
			for (const QByteArray& mime : mimes(type)) {
				for (const char* group : {INI_DEF, INI_ADD}) {
					const QList<QByteArray> list = ini_list(lines, group, mime);
					QList<QByteArray> left;
					for (const QByteArray& id : list)
						if ((id != own) && !(is_ours(id) && is_dead(id))) left.append(id);
					if (left != list) ini_put(lines, group, mime, left);
				}
			}
		}
		for (const xFaType& type : on) {
			for (const QByteArray& mime : mimes(type)) {
				QList<QByteArray> list = ini_list(lines, INI_DEL, mime);
				if (list.removeAll(own)) ini_put(lines, INI_DEL, mime, list);
				list = ini_list(lines, INI_DEF, mime);
				// a desktop's own list only where it would win over the common one
				if (!common && list.isEmpty()) continue;
				// the program it was stays next in the line: it is back when ours goes
				list.removeAll(own);
				list.prepend(own);
				ini_put(lines, INI_DEF, mime, list);
			}
		}
	});
	// a package offers its types by itself: what the user does not want of them is said
	if (err.isEmpty() && (own == FA_PKG)) {
		QList<QByteArray> no;
		for (const xFaType& type : off)
			for (const QByteArray& mime : mimes(type))
				if (default_id(mime) == own) no.append(mime);
		if (!no.isEmpty()) err = edit_lists([&](QList<QByteArray>& lines, bool common) {
			if (!common) return;
			for (const QByteArray& mime : no) {
				QList<QByteArray> list = ini_list(lines, INI_DEL, mime);
				list.append(own);
				ini_put(lines, INI_DEL, mime, list);
			}
		});
	}
	write_desktop(own, put_exts(own));		// as the lists came out
	const bool ok = write_types();
	return err.isEmpty() && !ok ? no_files() : err;
}

QString fa_gone(const QStringList& skip) {
	const QByteArray own = own_id();
	const QList<QByteArray> lines = user_list();
	for (const QByteArray& id : own_ids()) {
		const QString exe = own_exe(id);
		if (exe.isEmpty() || skip.contains(exe) || QFileInfo::exists(exe)) continue;
		// not ours to ask about where another program is before it, or this one is next
		for (const xFaType& type : fa_types()) {
			const QList<QByteArray> list = ini_list(lines, INI_DEF, mimes(type).first());
			if (!list.isEmpty() && (list.first() == id) && ((id == own) || !list.contains(own))) return exe;
		}
	}
	return QString();
}

QString fa_repair(const QString& gone) {
	const QByteArray own = own_id();
	QList<QByteArray> old;
	QStringList exts = put_exts(own);
	for (const QByteArray& id : own_ids()) {
		if ((id == own) || (own_exe(id) != gone)) continue;
		old.append(id);
		exts += put_exts(id);
	}
	if (!exts.isEmpty() && !write_desktop(own, exts)) return no_files();
	// in its place in the line: a program the user has put before it since stays there
	const QString err = edit_lists([&](QList<QByteArray>& lines, bool) {
		for (const xFaType& type : fa_types()) {
			for (const QByteArray& mime : mimes(type)) {
				for (const char* group : {INI_DEF, INI_ADD, INI_DEL}) {
					const QList<QByteArray> list = ini_list(lines, group, mime);
					QList<QByteArray> res;
					for (const QByteArray& id : list) {
						const QByteArray now = old.contains(id) ? own : id;
						if (!res.contains(now)) res.append(now);
					}
					if (res != list) ini_put(lines, group, mime, res);
				}
			}
		}
	});
	if (!err.isEmpty()) return err;
	for (const QByteArray& id : old) QFile::remove(own_path(id));
	write_desktop(own, put_exts(own));
	return write_types() ? QString() : no_files();
}

void fa_settings() {}

#endif
