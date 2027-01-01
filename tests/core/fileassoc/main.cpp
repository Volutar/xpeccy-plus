// Which files open with the program (src/xcore/fileassoc.h): over a registry key of the test's
// own on Windows, over an XDG home of its own on Linux.
//	fileassoc-check <the sources>		and that the packages name the same formats
//	fileassoc-check --real put|drop|state	the same on the system's own place, by .xpptest1 (Windows)
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>

#include "../../../src/xcore/fileassoc.h"

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static xFaType type(const char* ext) {
	for (const xFaType& one : fa_types())
		if (!qstrcmp(one.ext, ext)) return one;
	return fa_types().first();
}

static void say(const char* what, const xFaState& st) {
	std::printf("%s: kind %i put %i chosen %i fixed %i [%s]\n", what, st.kind, st.put, st.chosen, st.fixed, qPrintable(st.prog));
}

static QString text(const QString& path) {
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

static QStringList all(const QString& txt, const char* what) {
	QStringList res;
	QRegularExpressionMatchIterator it = QRegularExpression(what).globalMatch(txt);
	while (it.hasNext()) {
		const QRegularExpressionMatch one = it.next();
		res.append(one.captured(1) + one.captured(2));
	}
	res.sort();
	return res;
}

// the formats are written down in four places
static void packages(const QString& src) {
	QStringList xml, desk, mac, shared;
	for (const xFaType& one : fa_types()) {
		if (one.group == FAG_SHARED) shared.append(one.ext);
		else mac.append(one.ext);
		if (one.group == FAG_SHARED) continue;
		desk += QString(one.mime).split(';');
		if (!one.known) xml.append(QString(one.mime) + one.ext);
	}
	for (QStringList* list : {&xml, &desk, &mac, &shared}) list->sort();
	check("the mime types a package brings", all(text(src + "/packaging/xpeccy-plus-mime.xml"), "(?s)<mime-type type=\"([^\"]+)\">.*?<glob pattern=\"\\*\\.(\\w+)\"") == xml);
	check("its .desktop", all(all(text(src + "/xpeccy-plus.desktop"), "(?m)^MimeType=(.*)$").value(0), "([^;\\s]+);") == desk);
	QStringList own, alt;
	for (const QString& part : text(src + "/Info.plist").split("CFBundleTypeName").mid(1))
		(part.contains("<string>Alternate</string>") ? alt : own) += all(part.section("CFBundleTypeExtensions", 1), "<string>(\\w+)</string>");
	own.sort();
	alt.sort();
	check("Info.plist", (own == mac) && (alt == shared));
}

#ifdef _WIN32

#define ROOT	"Software\\XpeccyPlusTest"

// opened anew each time: an open one would hold the key wipe() takes away
struct Reg : QSettings {
	Reg() : QSettings("HKEY_CURRENT_USER\\" ROOT, QSettings::NativeFormat) {}
};

static QString val(const QString& key) {
	return Reg().value(key).toString();
}

static void set(const QString& key, const QString& txt) {
	Reg().setValue(key, txt);
}

static void wipe() {
	QSettings("HKEY_CURRENT_USER\\Software", QSettings::NativeFormat).remove("XpeccyPlusTest");
}

static void run() {
	wipe();
	fa_test_root(ROOT);
	const xFaType tzx = type("tzx"), tap = type("tap"), trd = type("trd");
	set("Classes/.tzx/.", "Other.Tape");
	set("Classes/.tzx/OpenWithProgids/Other.Tape", "");
	set("Classes/Other.Tape/shell/open/command/.", "\"C:\\Windows\\notepad.exe\" \"%1\"");
	check("another program's", (fa_state(tzx).kind == FAS_OTHER) && (fa_state(tzx).prog == "notepad") && !fa_state(tzx).put);
	check("nothing's", fa_state(tap).kind == FAS_NONE);
	check("put says nothing", fa_apply({tzx, tap}, {}).isEmpty());
	check("ours over another's", (fa_state(tzx).kind == FAS_OURS) && fa_state(tzx).put);
	check("ours over nothing", fa_state(tap).kind == FAS_OURS);
	check("the command quotes both", val("Classes/XpeccyPlus.tzx/shell/open/command/.").endsWith("fileassoc-check.exe\" \"%1\""));
	check("the other one still offers itself", Reg().contains("Classes/.tzx/OpenWithProgids/Other.Tape"));
	check("Windows' settings know us", val("RegisteredApplications/Xpeccy+") == ROOT "\\XpeccyPlus\\Capabilities");
	fa_apply({tzx}, {});
	check("put twice keeps what was before", val("Classes/XpeccyPlus.tzx/Before") == "Other.Tape");
	check("dropped", fa_apply({}, {tap}).isEmpty() && (fa_state(tap).kind == FAS_NONE));
	check("...with no key left", !Reg().childGroups().isEmpty() && !Reg().contains("Classes/.tap/.") && !Reg().contains("Classes/XpeccyPlus.tap/."));
	check("...the rest stays", fa_state(tzx).kind == FAS_OURS);
	fa_apply({}, {tzx});
	check("the other one is back", (val("Classes/.tzx/.") == "Other.Tape") && (fa_state(tzx).kind == FAS_OTHER));
	check("no name left in Windows' settings", !Reg().contains("RegisteredApplications/Xpeccy+") && !Reg().contains("XpeccyPlus/Capabilities/ApplicationName"));
	// another program takes the type over in between
	fa_apply({trd}, {});
	set("Classes/.trd/.", "Other.Tape");
	check("taken over", (fa_state(trd).kind == FAS_OTHER) && fa_state(trd).put);
	fa_apply({}, {trd});
	check("...and it keeps it", val("Classes/.trd/.") == "Other.Tape");
	fa_apply({trd}, {});
	set("Classes/.trd/.", "Other.Tape");
	set("Classes/XpeccyPlus.trd/shell/open/command/.", "\"C:\\no such\\xpeccy-plus.exe\" \"%1\"");
	check("gone, but nothing opens by it", fa_gone().isEmpty());
	fa_apply({trd}, {});
	fa_apply({}, {trd});
	// the folder moved
	fa_apply({tzx}, {});
	check("nothing gone", fa_gone().isEmpty());
	set("Classes/XpeccyPlus.tzx/shell/open/command/.", "\"C:\\no such\\xpeccy-plus.exe\" \"%1\"");
	check("gone", fa_gone() == "C:\\no such\\xpeccy-plus.exe");
	check("...not ours then", !fa_state(tzx).put);
	check("repaired", fa_repair(fa_gone()).isEmpty() && fa_gone().isEmpty() && (fa_state(tzx).kind == FAS_OURS));
	check("...what was before is kept", val("Classes/XpeccyPlus.tzx/Before") == "Other.Tape");
	// two copies gone: a no to one still asks about the other
	fa_apply({tap}, {});
	set("Classes/XpeccyPlus.tap/shell/open/command/.", "\"C:\\b\\xpeccy-plus.exe\" \"%1\"");
	set("Classes/XpeccyPlus.tzx/shell/open/command/.", "\"C:\\a\\xpeccy-plus.exe\" \"%1\"");
	check("one left so, the other asked about", (fa_gone({"C:\\a\\xpeccy-plus.exe"}) == "C:\\b\\xpeccy-plus.exe") && fa_gone({"C:\\a\\xpeccy-plus.exe", "C:\\b\\xpeccy-plus.exe"}).isEmpty());
	fa_repair("C:\\b\\xpeccy-plus.exe");
	check("only that one is repaired", fa_state(tap).put && !fa_state(tzx).put);
	// the program it was before is uninstalled meanwhile
	fa_apply({tzx}, {});
	Reg().remove("Classes/Other.Tape");
	fa_apply({}, {tzx});
	check("no default is left to a program that is gone", !Reg().contains("Classes/.tzx/."));
	set("Classes/XpeccyPlus.tzx/shell/open/command/.", "\"\\\\no-such-host\\x\\xpeccy-plus.exe\" \"%1\"");
	check("a share is not asked for", fa_gone().isEmpty());
	wipe();
}

#else

static void put(const QString& path, const QByteArray& txt) {
	QDir().mkpath(QFileInfo(path).path());
	QFile file(path);
	if (file.open(QIODevice::WriteOnly)) file.write(txt);
}

static QByteArray get(const QString& path) {
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

static void run() {
	QTemporaryDir home;
	const QString data = home.path() + "/data", conf = home.path() + "/conf", list = conf + "/mimeapps.list";
	qputenv("XDG_DATA_HOME", data.toUtf8());
	qputenv("XDG_CONFIG_HOME", conf.toUtf8());
	qputenv("XDG_CURRENT_DESKTOP", "Test");
	qunsetenv("APPDIR");
	const xFaType tzx = type("tzx"), tap = type("tap"), trd = type("trd"), wav = type("wav");
	const QByteArray was = "# mine\n[Default Applications]\ntext/plain=edit.desktop\napplication/x-spectrum-tzx=other.desktop;\n\n[Added Associations]\ntext/plain=edit.desktop;\n";
	put(list, was);
	put(data + "/applications/other.desktop", "[Desktop Entry]\nType=Application\nName=Other Player\nExec=true %F\n");
	check("a list with nothing of ours", !fa_state(tzx).put && !fa_state(trd).put);
	check("put says nothing", fa_apply({tzx, tap, wav}, {}).isEmpty());
	check("ours", (fa_state(tzx).kind == FAS_OURS) && (fa_state(tap).kind == FAS_OURS) && (fa_state(wav).kind == FAS_OURS));
	const QByteArray own = QDir(data + "/applications").entryList({"xpeccy-plus-files-*.desktop"}).value(0).toUtf8();
	const QString desk = data + "/applications/" + own;
	check("the other one is next", get(list).contains("application/x-spectrum-tzx=" + own + ";other.desktop;\n"));
	check("other lines stay", get(list).startsWith("# mine\n[Default Applications]\ntext/plain=edit.desktop\n"));
	const QByteArray xml = get(data + "/mime/packages/xpeccy-plus-files.xml");
	check("types only for ours", xml.contains("*.tzx") && xml.contains("*.tap") && !xml.contains("*.trd") && !xml.contains("*.wav"));
	check("the type is known", get(data + "/mime/globs2").contains("80:application/x-spectrum-tap:*.tap"));
	check("the program is quoted", get(desk).contains("Exec=\"" + QCoreApplication::applicationFilePath().toUtf8() + "\" %F\n"));
	fa_apply({tzx}, {});
	check("put twice is put once", get(list).count(own + ";other.desktop;") == 1);
	// the desktop's own list wins over the common one
	put(conf + "/test-mimeapps.list", "[Default Applications]\napplication/x-spectrum-trd=other.desktop\n");
	check("the desktop's own list", (fa_apply({trd}, {}).isEmpty()) && (fa_state(trd).kind == FAS_OURS));
	// the folder moved
	check("nothing gone", fa_gone().isEmpty());
	put(desk, get(desk).replace("TryExec=", "TryExec=/no such"));
	check("gone", fa_gone().startsWith("/no such/") && !fa_state(tzx).put);
	check("repaired", fa_repair(fa_gone()).isEmpty() && fa_gone().isEmpty() && (fa_state(tzx).kind == FAS_OURS));
	// another copy, with a format of its own
	const QByteArray two = "xpeccy-plus-files-00000000.desktop";
	put(home.path() + "/two/xp", "");
	put(data + "/applications/" + two, "[Desktop Entry]\nType=Application\nName=Xpeccy+\nTryExec=" + home.path().toUtf8() + "/two/xp\n");
	const xFaType scl = type("scl"), fdi = type("fdi");
	put(list, get(list).replace("[Default Applications]\n", "[Default Applications]\napplication/x-spectrum-scl=" + two + ";\napplication/x-spectrum-fdi=" + two + ";\n"));
	fa_apply({fdi}, {});
	check("another copy keeps the rest", (fa_state(fdi).kind == FAS_OURS) && !fa_state(scl).put && get(list).contains("x-spectrum-scl=" + two));
	QFile::remove(home.path() + "/two/xp");
	check("...till it is gone", (fa_gone() == home.path() + "/two/xp") && fa_gone({home.path() + "/two/xp"}).isEmpty());
	check("...and its formats are this one's", fa_repair(fa_gone()).isEmpty() && (fa_state(scl).kind == FAS_OURS) && !get(list).contains(two) && !QFile::exists(data + "/applications/" + two));
	fa_apply({}, {scl, fdi});
	fa_apply({}, {tap, wav, trd});
	check("dropped", !fa_state(tap).put && !get(data + "/mime/packages/xpeccy-plus-files.xml").contains("*.tap") && (fa_state(tzx).kind == FAS_OURS));
	check("...from the desktop's list too", get(conf + "/test-mimeapps.list") == "[Default Applications]\napplication/x-spectrum-trd=other.desktop;\n");
	fa_apply({}, {tzx});
	check("the list is as it was", get(list) == was);
	check("none of our files left", !QFile::exists(desk) && !QFile::exists(data + "/mime/packages/xpeccy-plus-files.xml"));
	// an AppImage in a folder with a "%": the system's own opening finds it
	const QString odd = home.path() + "/a%20b/x y.AppImage", hit = home.path() + "/hit";
	put(odd, "#!/bin/sh\necho \"$1\" > \"" + hit.toUtf8() + "\"\n");
	QFile::setPermissions(odd, QFile::permissions(odd) | QFile::ExeOwner);
	qputenv("APPDIR", QCoreApplication::applicationDirPath().toUtf8());
	qputenv("APPIMAGE", odd.toUtf8());
	check("a path with a %", fa_apply({tzx}, {}).isEmpty() && (fa_state(tzx).kind == FAS_OURS));
	put(home.path() + "/a game.tzx", "ZXTape!\x1a\x01\x14");
	if (QProcess::execute("gio", {"version"}) == 0) {
		QProcess::execute("gio", {"open", home.path() + "/a game.tzx"});
		for (int i = 0; (i < 50) && get(hit).isEmpty(); i++) QThread::msleep(100);
		check("...opens", get(hit) == home.path().toUtf8() + "/a game.tzx\n");
	}
	// gone, but another program is before it
	QFile::remove(odd);
	qunsetenv("APPDIR");
	qunsetenv("APPIMAGE");
	check("gone", fa_gone() == odd);
	const QByteArray held = get(list);
	put(list, QByteArray(held).replace("x-spectrum-tzx=", "x-spectrum-tzx=other.desktop;"));
	check("...but nothing opens by it", fa_gone().isEmpty());
	// gone, and this copy is next: the system passes over the first
	put(list, held);
	const QByteArray dead = held.mid(held.indexOf("x-spectrum-tzx=") + 15).split(';').first();
	const QString file = data + "/applications/" + dead;
	const QByteArray entry = get(file);
	fa_apply({tzx}, {});
	put(file, entry);
	put(list, get(list).replace("x-spectrum-tzx=", "x-spectrum-tzx=" + dead + ";"));
	check("gone, and this copy is next", !entry.isEmpty() && (fa_state(tzx).kind == FAS_OURS) && fa_state(tzx).put && fa_gone().isEmpty());
	put(list, held);
	fa_repair(odd);
	fa_apply({}, {tzx});
	check("the list is as it was again", get(list) == was);
	// a group and a key there twice: the system goes by the last
	put(list, "[Default Applications]\napplication/x-spectrum-tap=none.desktop;\n\n[Added Associations]\n\n[Default Applications]\napplication/x-spectrum-tap=other.desktop;\n");
	check("the last of two", fa_state(tap).kind != FAS_OURS);
	fa_apply({tap}, {});
	check("...is the one changed", (fa_state(tap).kind == FAS_OURS) && get(list).endsWith(";other.desktop;\n") && get(list).contains("=none.desktop;\n"));
	fa_apply({}, {tap});
	check("...and back", get(list).endsWith("x-spectrum-tap=other.desktop;\n"));
	put(list, "[Default Applications]\napplication/x-spectrum-tap=none.desktop;\n\n[Default Applications]\napplication/x-spectrum-tap=\n");
	fa_apply({tap}, {});
	fa_apply({}, {tap});
	check("another program's line stays", get(list).contains("x-spectrum-tap=none.desktop;\n") && !get(list).contains("xpeccy-plus"));
	put(list, was);
	// no .desktop can be written: nothing else is changed then
	QDir(data + "/applications").removeRecursively();
	put(data + "/applications", "");
	check("no .desktop, no change", !fa_apply({tap}, {}).isEmpty() && (get(list) == was) && !get(data + "/mime/packages/xpeccy-plus-files.xml").contains("*.tap"));
	QFile::remove(data + "/applications");
	// a package's, which offers its types by itself
	const QString sys = home.path() + "/sys";
	const QByteArray dirs = qgetenv("XDG_DATA_DIRS"), path = qgetenv("PATH");
	qputenv("XDG_DATA_DIRS", sys.toUtf8() + ":" + (dirs.isEmpty() ? QByteArray("/usr/local/share:/usr/share") : dirs));
	QDir().mkpath(sys + "/bin");
	QFile::link(QCoreApplication::applicationFilePath(), sys + "/bin/xpeccy-plus");
	qputenv("PATH", sys.toUtf8() + "/bin:" + path);
	put(sys + "/applications/xpeccy-plus.desktop", "[Desktop Entry]\nType=Application\nName=Xpeccy+\nExec=xpeccy-plus %F\n");
	put(sys + "/applications/mimeinfo.cache", "[MIME Cache]\napplication/x-spectrum-trd=xpeccy-plus.desktop;\n");
	put(data + "/mime/packages/t.xml", "<?xml version=\"1.0\"?>\n<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\"><mime-type type=\"application/x-spectrum-trd\"><glob pattern=\"*.trd\"/></mime-type></mime-info>\n");
	QProcess::execute("update-mime-database", {data + "/mime"});
	QThread::msleep(5500);		// Qt looks for new types no more often than in 5 s
	check("a package's own", (fa_state(trd).kind == FAS_OURS) && !fa_state(trd).put);
	fa_apply({}, {trd});
	check("...taken back", fa_state(trd).kind == FAS_NONE);
	fa_apply({trd}, {});
	check("...and again", (fa_state(trd).kind == FAS_OURS) && !get(list).contains("Removed Associations]\napplication"));
	qputenv("PATH", path);
	put(list, was);
	// a list kept elsewhere, as dotfiles are
	QFile::remove(list);
	put(home.path() + "/dot/list", was);
	QFile::link(home.path() + "/dot/list", list);
	fa_apply({tzx}, {});
	check("a linked list stays linked", QFileInfo(list).isSymLink() && get(home.path() + "/dot/list").contains("xpeccy-plus-files"));
}

#endif

int main(int ac, char** av) {
	QCoreApplication app(ac, av);
	const QStringList args = app.arguments();
	if (args.value(1) == "--real") {
		const xFaType mine = {"xpptest1", "Test format", FAG_OTHER, "application/x-xpptest1", false};
		if (args.value(2) == "put") std::printf("put: %s\n", qPrintable(fa_apply({mine}, {})));
		if (args.value(2) == "drop") std::printf("drop: %s\n", qPrintable(fa_apply({}, {mine})));
		say("state", fa_state(mine));
		if (args.value(2) == "all") for (const xFaType& one : fa_types()) say(one.ext, fa_state(one));
		return 0;
	}
	if (args.size() > 1) packages(args[1]);
	if (!fa_able()) {
		std::printf("skipped: nothing more to check here\n");
		return failures ? 1 : 0;
	}
	run();
	std::printf(failures ? "%i failed\n" : "all ok\n", failures);
	return failures ? 1 : 0;
}
