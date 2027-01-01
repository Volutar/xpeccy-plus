#ifdef _WIN32

// RegDeleteTree needs Vista's headers; Qt 5's MinGW asks for XP's
#if !defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0600)
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#include "fileassoc.h"
#include "../libxpeccy/xlog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QOperatingSystemVersion>
#include <QUrl>

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

// Windows opens a file by the user's own choice (UserChoice, which only its own windows
// write), else by the default under Software\Classes. It asks when another program it has
// seen used for the type is there as well, whatever the default says.

#define FA_PROG		"XpeccyPlus."		// + the extension: our ProgIDs
#define FA_APP		"Xpeccy+"		// our name in Default apps
#define FA_BEFORE	"Before"		// in our ProgID: the default it took the place of
#define FA_CHOICES	"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\"

struct xFaRoot {
	QString classes = "Software\\Classes";
	QString own = "Software\\XpeccyPlus";
	QString apps = "Software\\RegisteredApplications";
	bool test = false;
	xFaRoot(const QString& key = QString()) {
		if (key.isEmpty()) return;
		classes = key + "\\Classes";
		own = key + "\\XpeccyPlus";
		apps = key + "\\RegisteredApplications";
		test = true;
	}
};

static xFaRoot& root() {
	// a test switch: the window tried with nothing of the user's changed
	static xFaRoot res(qEnvironmentVariable("XPECCY_FILE_TYPES_KEY"));
	return res;
}

void fa_test_root(const QString& key) {
	root() = xFaRoot(key);
}

static const wchar_t* wstr(const QString& s) {
	return reinterpret_cast<const wchar_t*>(s.utf16());
}

// null: there is no such value
static QString reg_get(const QString& key, const QString& name = QString()) {
	HKEY hk;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, wstr(key), 0, KEY_QUERY_VALUE, &hk) != ERROR_SUCCESS) return QString();
	QString res;
	DWORD type = 0, size = 0;
	if ((RegQueryValueExW(hk, wstr(name), NULL, &type, NULL, &size) == ERROR_SUCCESS) && ((type == REG_SZ) || (type == REG_EXPAND_SZ))) {
		QVector<wchar_t> buf(size / sizeof(wchar_t) + 1, 0);
		if (RegQueryValueExW(hk, wstr(name), NULL, NULL, reinterpret_cast<BYTE*>(buf.data()), &size) == ERROR_SUCCESS)
			res = QString::fromWCharArray(buf.data());
		if (res.isNull()) res = "";
	}
	RegCloseKey(hk);
	return res;
}

static LONG reg_put(const QString& key, const QString& name, const QString& val) {
	HKEY hk;
	LONG err = RegCreateKeyExW(HKEY_CURRENT_USER, wstr(key), 0, NULL, 0, KEY_SET_VALUE, NULL, &hk, NULL);
	if (err != ERROR_SUCCESS) return err;
	err = RegSetValueExW(hk, wstr(name), 0, REG_SZ, reinterpret_cast<const BYTE*>(val.utf16()), DWORD((val.size() + 1) * sizeof(wchar_t)));
	RegCloseKey(hk);
	return err;
}

static void reg_del(const QString& key, const QString& name) {
	HKEY hk;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, wstr(key), 0, KEY_SET_VALUE, &hk) != ERROR_SUCCESS) return;
	RegDeleteValueW(hk, wstr(name));
	RegCloseKey(hk);
}

static void reg_del_tree(const QString& key) {
	RegDeleteTreeW(HKEY_CURRENT_USER, wstr(key));
}

// false: other things are in it, and it stays
static bool reg_del_empty(const QString& key) {
	HKEY hk;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, wstr(key), 0, KEY_READ, &hk) != ERROR_SUCCESS) return true;
	DWORD keys = 1, vals = 1;
	RegQueryInfoKeyW(hk, NULL, NULL, NULL, &keys, NULL, NULL, &vals, NULL, NULL, NULL, NULL);
	RegCloseKey(hk);
	return !keys && !vals && (RegDeleteKeyW(HKEY_CURRENT_USER, wstr(key)) == ERROR_SUCCESS);
}

static QString fa_exe() {
	return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
}

static QString prog_id(const xFaType& type) {
	return QString(FA_PROG) + type.ext;
}

static QString ext_key(const xFaType& type) {
	return root().classes + "\\." + type.ext;
}

// the program a ProgID of the user's starts; empty: none
static QString prog_exe(const QString& id) {
	const QString cmd = reg_get(root().classes + "\\" + id + "\\shell\\open\\command").trimmed();
	return cmd.startsWith('"') ? cmd.section('"', 1, 1) : cmd.section(' ', 0, 0);
}

static bool same_file(const QString& a, const QString& b) {
	return !a.isEmpty() && !b.isEmpty() && !QDir::cleanPath(QDir::fromNativeSeparators(a)).compare(
		QDir::cleanPath(QDir::fromNativeSeparators(b)), Qt::CaseInsensitive);
}

static QString assoc(int what, const xFaType& type) {
	const QString ext = QString(".") + type.ext;
	wchar_t buf[1024];
	DWORD size = 1024;
	const HRESULT res = AssocQueryStringW(0, ASSOCSTR(what), wstr(ext), NULL, buf, &size);
	return (res == S_OK) ? QString::fromWCharArray(buf) : QString();
}

bool fa_able() {
	return true;
}

// anything in the system that says it opens the type
static bool fa_offered(const xFaType& type) {
	HKEY hk;
	const QString key = QString(".%0\\OpenWithProgids").arg(type.ext);
	DWORD vals = 0;
	if (RegOpenKeyExW(HKEY_CLASSES_ROOT, wstr(key), 0, KEY_READ, &hk) == ERROR_SUCCESS) {
		RegQueryInfoKeyW(hk, NULL, NULL, NULL, NULL, NULL, NULL, &vals, NULL, NULL, NULL, NULL);
		RegCloseKey(hk);
	}
	if (vals) return true;
	wchar_t buf[256];
	LONG size = sizeof(buf);
	return (RegQueryValueW(HKEY_CLASSES_ROOT, wstr(QString(".") + type.ext), buf, &size) == ERROR_SUCCESS) && buf[0];
}

// the user's own choice, a ProgID; newer builds of Windows 11 keep it in UserChoiceLatest
static QString fa_choice(const xFaType& type) {
	if (root().test) return QString();
	const QString key = QString(FA_CHOICES ".%0\\").arg(type.ext);
	const QString latest = reg_get(key + "UserChoiceLatest\\ProgId", "ProgId");
	return latest.isEmpty() ? reg_get(key + "UserChoice", "ProgId") : latest;
}

static xFaState state_of(const xFaType& type) {
	xFaState st;
	st.put = same_file(prog_exe(prog_id(type)), fa_exe());
	QString exe, name;
	if (root().test) {
		exe = prog_exe(reg_get(ext_key(type)));
	} else {
		const QString id = assoc(20, type);	// ASSOCSTR_PROGID, Windows 8; empty on 7, which never asks
		if (id == "Unknown") {
			if (fa_offered(type)) st.kind = FAS_ASKS;
			return st;
		}
		const QString choice = fa_choice(type), used = id.isEmpty() ? choice : id;
		st.chosen = !choice.isEmpty() && (used == choice);
		exe = assoc(ASSOCSTR_EXECUTABLE, type);
		name = assoc(ASSOCSTR_FRIENDLYAPPNAME, type);
		st.fixed = !used.isEmpty() && (used != prog_id(type)) && same_file(exe, fa_exe());
	}
	const QFileInfo inf(exe);
	if (same_file(exe, fa_exe())) {
		st.kind = FAS_OURS;
	} else if (!exe.isEmpty() && !inf.fileName().compare(QFileInfo(fa_exe()).fileName(), Qt::CaseInsensitive)) {
		st.kind = FAS_COPY;
		st.prog = QDir::toNativeSeparators(inf.path());
	} else if (!exe.isEmpty() || !name.isEmpty()) {
		st.kind = FAS_OTHER;
		st.prog = name.isEmpty() ? inf.completeBaseName() : name;
	}
	return st;
}

QList<xFaState> fa_states(const QList<xFaType>& types) {
	QList<xFaState> res;
	for (const xFaType& type : types) res.append(state_of(type));
	return res;
}

// a ProgID of the user's or of the whole computer
static bool prog_there(const QString& id) {
	HKEY hk;
	const bool test = root().test;
	if (id.isEmpty() || (RegOpenKeyExW(test ? HKEY_CURRENT_USER : HKEY_CLASSES_ROOT, wstr(test ? (root().classes + "\\" + id) : id), 0, KEY_READ, &hk) != ERROR_SUCCESS))
		return false;
	RegCloseKey(hk);
	return true;
}

// this program for our ProgID's key. A "%" in its path stays as it is: Windows fills in only
// what follows the program
static LONG put_program(const QString& key) {
	const LONG err = reg_put(key + "\\DefaultIcon", QString(), QString("\"%0\",0").arg(fa_exe()));
	return err ? err : reg_put(key + "\\shell\\open\\command", QString(), QString("\"%0\" \"%1\"").arg(fa_exe(), "%1"));
}

static QString fa_error(LONG err) {
	return err ? QString("Windows refused to change some file types (error %0).").arg(err) : QString();
}

static LONG fa_put(const xFaType& type) {
	const QString id = prog_id(type), key = root().classes + "\\" + id;
	const QString was = reg_get(ext_key(type));
	// the default last: it never names what is not there yet
	LONG err = reg_put(key, QString(), type.name);
	if (!err) err = reg_put(key + "\\shell\\open", "FriendlyAppName", FA_APP);
	if (!err) err = put_program(key);
	if (!err && (was != id)) {
		if (was.isNull()) reg_del(key, FA_BEFORE);
		else err = reg_put(key, FA_BEFORE, was);
	}
	if (!err) err = reg_put(ext_key(type) + "\\OpenWithProgids", id, "");
	if (!err) err = reg_put(root().own + "\\Capabilities", "ApplicationName", FA_APP);
	if (!err) err = reg_put(root().own + "\\Capabilities", "ApplicationDescription", "ZX Spectrum emulator");
	if (!err) err = reg_put(root().own + "\\Capabilities\\FileAssociations", QString(".") + type.ext, id);
	if (!err) err = reg_put(root().apps, FA_APP, root().own + "\\Capabilities");
	if (!err) err = reg_put(ext_key(type), QString(), id);
	return err;
}

static void fa_drop(const xFaType& type) {
	const QString id = prog_id(type), key = root().classes + "\\" + id;
	if (reg_get(ext_key(type)) == id) {
		const QString was = reg_get(key, FA_BEFORE);
		// its program may be gone since, and a dead default hides the computer's own
		if (!prog_there(was)) reg_del(ext_key(type), QString());
		else reg_put(ext_key(type), QString(), was);
	}
	reg_del(ext_key(type) + "\\OpenWithProgids", id);
	reg_del_empty(ext_key(type) + "\\OpenWithProgids");
	reg_del_empty(ext_key(type));
	reg_del_tree(key);
	reg_del(root().own + "\\Capabilities\\FileAssociations", QString(".") + type.ext);
	if (reg_del_empty(root().own + "\\Capabilities\\FileAssociations")) {
		reg_del_tree(root().own + "\\Capabilities");
		reg_del_empty(root().own);
		reg_del(root().apps, FA_APP);
	}
}

static void fa_notify() {
	if (!root().test) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, NULL, NULL);
}

QString fa_apply(const QList<xFaType>& on, const QList<xFaType>& off) {
	LONG err = ERROR_SUCCESS;
	for (const xFaType& type : off) fa_drop(type);
	for (const xFaType& type : on) {
		const LONG res = fa_put(type);
		if (res && !err) err = res;
		if (res) xlog(XLG_APP, XLL_WARN, "file types: .%s is not set, error %li", type.ext, (long)res);
	}
	if (!on.isEmpty() || !off.isEmpty()) fa_notify();
	return fa_error(err);
}

// a drive of another computer's may take long to say no
static bool is_gone(const QString& exe) {
	if (exe.isEmpty() || exe.startsWith("\\\\")) return false;
	if (GetDriveTypeW(wstr(exe.left(3))) == DRIVE_REMOTE) return false;
	return !QFileInfo::exists(exe);
}

QString fa_gone(const QStringList& skip) {
	for (const xFaType& type : fa_types()) {
		// not ours to ask about where another program has taken the type over
		const QString choice = fa_choice(type);
		if ((choice.isEmpty() ? reg_get(ext_key(type)) : choice) != prog_id(type)) continue;
		const QString exe = prog_exe(prog_id(type));
		if (!skip.contains(exe, Qt::CaseInsensitive) && is_gone(exe)) return exe;
	}
	return QString();
}

QString fa_repair(const QString& gone) {
	LONG err = ERROR_SUCCESS;
	// only the program changes: a default another one has taken since stays with it
	for (const xFaType& type : fa_types()) {
		if (!same_file(prog_exe(prog_id(type)), gone)) continue;
		const LONG res = put_program(root().classes + "\\" + prog_id(type));
		if (res) err = res;
	}
	fa_notify();
	return fa_error(err);
}

void fa_settings() {
	if (QOperatingSystemVersion::current().majorVersion() >= 10) {
		// before Windows 11 the name is ignored, and the page is the list of all
		const QString url = "ms-settings:defaultapps?registeredAppUser=" + QString::fromLatin1(QUrl::toPercentEncoding(FA_APP));
		ShellExecuteW(NULL, L"open", wstr(url), NULL, NULL, SW_SHOWNORMAL);
	} else {
		ShellExecuteW(NULL, L"open", L"control.exe", L"/name Microsoft.DefaultPrograms /page pageFileAssoc", NULL, SW_SHOWNORMAL);
	}
}

#endif
