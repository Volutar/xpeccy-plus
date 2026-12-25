// The Watcher's lists (watches.cpp): which game has which, and what the file can't take at once
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QTemporaryDir>
#include <cstdio>

#include "../../../src/xcore/xcore.h"
#include "../../../src/xcore/xexpr.h"
#include "../../../src/xcore/saves.h"
#include "../../../src/xcore/watches.h"

xConfig conf;

// the values are not tested here
QString gethexbyte(int value) { return QString::number(value, 16); }
QString dbg_hex(int val, int) { return QString::number(val, 16); }
unsigned labels_gen() { return 0; }
xExpr xexpr_compile(const char*) { return xExpr(); }
bool xexpr_ok(const xExpr&) { return false; }
unsigned xexpr_eval(const xExpr&, Computer*, bool*, int, unsigned, int, bool*) { return 0; }
void emu_lock() {}
void emu_unlock() {}

static xGame game;
xGame game_now() { return game; }
bool same_image(const QString& a, const QString& b) { return QDir::cleanPath(a) == QDir::cleanPath(b); }

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static xWatch watch(const char* exp) {
	xWatch w;
	w.exp = exp;
	return w;
}

static QString list() {
	QStringList res;
	for (const xWatch& w : watches_list()) res.append(w.exp);
	return res.join(',');
}

// what game_set does; an empty image: forgotten
static void open(const char* image, const char* hash) {
	game.image = image;
	game.hash = hash;
	if (*image) game.serial++;
	watches_follow();
}

static QString file() {
	return QString::fromLocal8Bit(conf.path.confDir.c_str()) + "/watches.json";
}

// the program started anew, with the game in
static void restart(const char* image, const char* hash) {
	watches_close();
	open("", "");
	watches_back("-");		// off the list in memory
	watches_back("");
	open(image, hash);
}

// the file can't be read, or can again
static void block(bool on) {
	if (on) {
		QFile::rename(file(), file() + ".away");
		QDir().mkdir(file());
	} else {
		QDir().rmdir(file());
		QFile::rename(file() + ".away", file());
	}
}

int main(int argc, char** argv) {
	QCoreApplication app(argc, argv);
	QTemporaryDir temp;
	conf.path.confDir = temp.path().toLocal8Bit().constData();
	game.serial = 0;
	watches_init();

	watches_add(watch("none"));
	open("/a/a.tap", "aa");
	check("a game with no list has the one for no image", list() == "none");
	open("/b/b.tap", "bb");
	watches_add(watch("b"));
	open("/a/a.tap", "aa");
	check("...and does not get another game's", list() == "none");
	watches_set(0, watch("a"));
	open("/b/b.tap", "bb");
	check("each game has its own", list() == "none,b");
	restart("/a/a.tap", "aa");
	check("...kept in the file", list() == "a");
	open("", "");
	check("a game forgotten keeps its list", (list() == "a") && (watches_game(nullptr) == "aa"));

	open("/a/a.tap", "a2");
	check("built again: by the path", list() == "a");
	open("/new/a.tap", "a2");
	restart("/new/a.tap", "a3");
	check("moved, then built again", list() == "a");
	game.image = "/a/side 2.tap";		// its next side: nothing is opened
	watches_follow();
	restart("/new/a.tap", "a4");
	restart("/new2/a.tap", "a4");
	restart("/new2/a.tap", "a3");
	check("...and moved with nothing changed", list() == "a");
	open("", "");
	check("another side is the same game", (list() == "a") && watches_of("/a/side 2.tap") && watches_of("/a/a.tap"));

	// another copy of the program writes the file
	{
		QLockFile lock(file() + ".lock");
		lock.lock();
		watches_add(watch("late"));
		open("/b/b.tap", "bb");
		check("the next game's list while the last one's waits", list() == "none,b");
		watches_add(watch("late b"));
		open("/a/a.tap", "a3");
		check("...and that one back from memory", list() == "a,late");
		open("/b/b.tap", "bb");
	}
	watches_close();
	check("both lists come back", list() == "none,b,late b");
	restart("/a/a.tap", "a3");
	check("...from the file too", list() == "a,late");
	restart("/b/b.tap", "bb");
	check("...each of them", list() == "none,b,late b");

	// the file can't be read when the game opens
	xWatchPlace place;
	place.corner = WCR_RIGHT_TOP;
	place.x = 7;
	watches_place_set(place);
	open("/a/a.tap", "a3");
	block(true);
	open("/b/b.tap", "bb");
	watches_add(watch("more"));
	block(false);
	watches_close();
	check("a list read late goes before what was added", (list() == "none,b,late b,more") && (watches_place().x == 7));

	open("/a/a.tap", "a3");
	block(true);
	open("/b/b.tap", "bb");
	watches_put({watch("sess")}, "bb", "b.tap", {});
	block(false);
	watches_close();
	check("...but not before a session's", list() == "sess");
	check("the block stays where it was", watches_place().set && (watches_place().corner == WCR_RIGHT_TOP) && (watches_place().x == 7));

	// a session's
	open("/c/B.TAP", "b2");
	watches_put({watch("built")}, "b1", "b.tap", {"/c/B.TAP"});
	restart("/c/B.TAP", "b2");
	check("a session of the game built again since", list() == "built");
	open("/a/a.tap", "a3");
	watches_put({watch("d")}, "dd", "A.TAP", {"/x/a.tap"});	// only the file name is the same
	watches_follow();
	QString name;
	check("a session of a game not here is shown", (list() == "d") && (watches_game(&name) == "dd") && (name == "A.TAP"));
	watches_put({watch("a"), watch("late")}, "", "", {});
	check("...one of no game is for the one that runs", (list() == "a,late") && (watches_game(nullptr) == "a3"));
	watches_put({watch("d")}, "dd", "d.tap", {});
	game.image = "/a/side 2.tap";
	watches_follow();
	check("...till a game is opened", list() == "d");
	open("/a/a.tap", "a3");
	check("...and the game's own list is safe", list() == "a,late");
	restart("/d/d.tap", "dd");
	check("...and its game has it", list() == "d");
	watches_put({watch("plain")}, "", "", {});
	restart("/d/d.tap", "dd");
	check("a session of no game is the game's that runs", list() == "plain");

	// quick loads
	open("", "");
	watches_back("");
	check("a machine's save has the list for no image", list() == "none");
	watches_back("dd");
	check("back to a game that was reset", list() == "plain");
	open("/a/a.tap", "a3");
	const xGame was = game;
	watches_put({watch("d")}, "dd", "d.tap", {});
	open("/b/b.tap", "bb");
	game = was;
	watches_back("dd");
	watches_follow();
	check("back to a session's list over a game", list() == "d");

	// a side with a list of its own
	open("/s/side 2.tap", "s2");
	watches_put({watch("two")}, "", "", {});
	open("/s/side 1.tap", "s1");
	watches_put({watch("one")}, "", "", {});
	game.image = "/s/side 2.tap";
	watches_follow();
	check("the next side", (list() == "one") && (watches_game(&name) == "s1") && (name == "side 1.tap"));
	open("/s/side 2.tap", "s2");
	check("...opened on its own has its list", list() == "two");
	open("/s/side 1.tap", "s1");
	check("...and the first one its", (list() == "one") && (watches_game(&name) == "s1") && (name == "side 1.tap"));

	// ...while the file can't be written, or read
	{
		QLockFile lock(file() + ".lock");
		lock.lock();
		watches_add(watch("more"));
		open("/s/side 2.tap", "s2");
		check("a side's own list before the other's in memory", list() == "two");
	}
	open("/s/side 1.tap", "s1");
	check("...which is not lost", list() == "one,more");
	block(true);
	open("/s/side 2.tap", "s2");
	block(false);
	watches_close();
	check("a side opened while the file can't be read", list() == "two");
	open("/b/b.tap", "bb");
	open("/s/side 2.tap", "s2b");
	check("a side built again", list() == "two");
	open("/s/moved.tap", "s1");
	check("...is not the other one", list() == "one,more");

	// sessions of builds before
	open("/s/side 2.tap", "s2c");
	watches_put({watch("old")}, "s2", "side 2.tap", {});
	check("a session of a build before, no images in it", (list() == "old") && (watches_game(nullptr) == "s2c"));
	restart("/s/side 2.tap", "s2c");
	check("...is kept", list() == "old");
	open("/z/g.zip/g.tap", "z2");
	watches_put({watch("zip")}, "z1", "g.tap", {"/z/g.zip"});
	check("a session that names the archive", (list() == "zip") && (watches_game(nullptr) == "z2"));
	open("/f/f.tap", "ff");
	watches_put({watch("d")}, "dd", "d.tap", {});
	watches_put({watch("f")}, "ff", "f.tap", {});
	restart("/f/f.tap", "f2");
	check("a session's list has the path of the game that runs", list() == "f");

	// an earlier build's hash
	open("/f/f.tap", "ff");
	open("/b/b.tap", "bb");
	watches_put({watch("from f2")}, "f2", "f.tap", {});
	open("/f/f.tap", "ff");
	check("a session of an earlier build, over another game", list() == "from f2");
	open("/old/g.tap", "g0");
	watches_put({watch("old g")}, "", "", {});
	open("/dev/g.tap", "g1");
	watches_put({watch("dev g")}, "", "", {});
	open("/dev/g.tap", "g2");
	open("/old/g.tap", "g1");
	open("/dev/g.tap", "g3");
	check("a build in two places", list() == "dev g");
	open("/old/g.tap", "g1");
	check("...each with its list", list() == "old g");
	open("/dev/g.tap", "g3");
	watches_put({watch("sess g1")}, "g1", "g.tap", {});
	open("/dev/g.tap", "g3");
	check("a session goes to the list under its very hash", list() == "dev g");
	{
		QLockFile lock(file() + ".lock");
		lock.lock();
		open("/dev/g.tap", "g4");
		watches_add(watch("w2"));
		open("/dev/g.tap", "g3");
		check("back to the build before while the file waits", list() == "dev g,w2");
		watches_add(watch("w3"));
	}
	restart("/dev/g.tap", "g3");
	check("...nothing lost", list() == "dev g,w2,w3");
	block(true);
	open("/dev/g.tap", "g5");
	block(false);
	watches_close();
	check("built again while the file can't be read", list() == "dev g,w2,w3");
	restart("/dev/g.tap", "g5");
	check("...and kept", list() == "dev g,w2,w3");
	block(true);
	open("/dev/g.tap", "g1");
	block(false);
	watches_close();
	check("...as one that has a list", list() == "sess g1");
	open("/dev/g.tap", "g5");
	{
		QFile f(file());		// another copy of the program changes it
		f.open(QFile::ReadOnly);
		QByteArray text = f.readAll();
		f.close();
		text.replace("\"w3\"", "\"theirs\"");
		f.open(QFile::WriteOnly);
		f.write(text);
		f.close();
	}
	open("/dev/g.tap", "g6");
	check("built again, with another copy's change", list() == "dev g,w2,theirs");
	open("/s/side 2.tap", "s2c");
	watches_put({watch("one's")}, "s1", "side 2.tap", {"/s/side 2.tap"});
	check("a session of the first side", watches_game(nullptr) == "s1");
	open("/s/side 2.tap", "s2c");
	check("...leaves the second one's list", list() == "old");
	open("/s/side 1.tap", "s1");
	game.image = "/s/side 2.tap";
	watches_follow();
	const xGame side = game;
	open("/b/b.tap", "bb");
	game = side;
	watches_back("s1");
	check("undone to the second side: opened from the first", (watches_game(&name) == "s1") && (name == "side 1.tap"));

	// no list for no image yet, and the file can't be read
	restart("", "");
	watches_back("");
	while (!watches_list().isEmpty()) watches_del(0);
	for (bool there : {false, true}) {
		open("/a/a.tap", "a3");
		open("", "");
		if (there) {
			watches_back("");
			watches_add(watch("X"));
		} else {
			QFile f(file());		// the empty one goes
			f.open(QFile::ReadOnly);
			QByteArray text = f.readAll();
			f.close();
			text.replace("\"hash\": \"\"", "\"hash\": \"gone\"");
			f.open(QFile::WriteOnly);
			f.write(text);
			f.close();
		}
		watches_back("a3");
		block(true);
		watches_back("");
		watches_add(watch("Y"));
		open(there ? "/e/2.tap" : "/e/1.tap", there ? "e2" : "e1");
		block(false);
		watches_close();
		check(there ? "a late list lent whole" : "a late list not doubled", list() == (there ? "X,Y" : "Y"));
		open("", "");
		watches_back("");
		check("...and kept whole", list() == (there ? "X,Y" : "Y"));
		while (!watches_list().isEmpty()) watches_del(0);
	}

	std::printf("%d failures\n", failures);
	return failures ? 1 : 0;
}
