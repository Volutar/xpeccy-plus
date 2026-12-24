// Which command lines hand their files to the copy already running, and how they get there
// (src/xcore/single.cpp). The test starts itself for the other copy: "--send DIR FILE" ends
// with SENT when the running copy has opened the file.
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>
#include <memory>

#include "../../../src/xcore/single.h"

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

#ifndef __APPLE__
#define SENT	10

static bool wait_for(const std::function<bool()>& what, int ms = 20000) {
	QElapsedTimer time;
	time.start();
	while (!what() && (time.elapsed() < ms)) QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents | QEventLoop::AllEvents, 20);
	return what();
}

static void idle(int ms) {
	wait_for([]() {return false;}, ms);
}

#ifdef _WIN32
// the pipe's name as the running copy, this one, tells it
static QString name_file() {
	const QDir dir(single_dir());
	for (const QString& lock : dir.entryList({SINGLE_NAME "*.lock"}, QDir::Files)) {
		QFile file(dir.filePath(lock));
		if (file.open(QIODevice::ReadOnly) && (file.readLine().trimmed().toLongLong() == QCoreApplication::applicationPid()))
			return dir.filePath(lock.chopped(5) + ".pipe");
	}
	return QString();
}

static void put(const QString& path, const QByteArray& txt) {
	QFile file(path);
	if (file.open(QIODevice::WriteOnly)) file.write(txt);
}

// "--squat NAME": someone else's pipe on a name a crash has left. Says who comes and what is told.
static int squat(const QString& name) {
	QLocalServer srv;
	if (!srv.listen(name)) return 1;
	std::printf("up\n");
	std::fflush(stdout);
	while (srv.waitForNewConnection(20000)) {
		std::unique_ptr<QLocalSocket> sock(srv.nextPendingConnection());
		sock->write(SINGLE_HELLO " " + QByteArray(32, 'e') + "\n");
		sock->flush();
		const bool told = sock->waitForReadyRead(1000);
		std::printf(told ? "told\n" : "came\n");
		std::fflush(stdout);
	}
	return 0;
}
#endif

static void check_protocol() {
	QTemporaryDir dir;
	const QString self = QCoreApplication::applicationFilePath();
	QList<xSingleArgs> got;
	QString nameFile;
	auto start = [&](QProcess& proc) {proc.start(self, {"--send", dir.path(), "a.tap"});};
	auto up = [](QProcess& proc) {return proc.state() != QProcess::NotRunning;};
	auto over = [&](QProcess& proc, int code) {return wait_for([&]() {return !up(proc);}) && (proc.exitCode() == code);};

	check("the first start is an ordinary one", !single_start(single_args({}), dir.path(), true));
	{
		QProcess early;
		start(early);
		idle(700);
		single_on_files([&](const xSingleArgs& args) {got.append(args);});
		check("a file before there is a window for it", wait_for([&]() {return !got.isEmpty();}) && (got[0].files.size() == 1)
			&& got[0].files[0].second.endsWith("/a.tap") && (got[0].files[0].first == 0) && (got[0].run == -1));
		idle(500);
		check("its start waits for it to open", up(early));
		got.clear();
		check("...and ends once it has", over(early, SENT));
	}
	{
		QProcess held;
		start(held);
		wait_for([&]() {return !got.isEmpty();});
		single_apply(false);
		idle(500);
		check("the option off: the start waits on", up(held));
		QProcess own;
		start(own);
		check("...and the next is on its own", over(own, 0));
		got.clear();
		check("...the first ends as its file opens", over(held, SENT));
		single_apply(true);
	}
#ifdef _WIN32
	{
		const QString file = name_file();
		QFile was(file);
		was.open(QIODevice::ReadOnly);
		const QByteArray good = was.readAll();
		was.close();
		// what a crash leaves: a name no copy has, and its secret
		const QByteArray dead = SINGLE_NAME + QByteArray::number(QCoreApplication::applicationPid(), 16).rightJustified(32, 'd');
		const QByteArray left = dead + " " + QByteArray(32, 'a');
		QProcess other;
		other.start(self, {"--squat", dead});
		other.waitForReadyRead(20000);
		QByteArray said = other.readAll();
		put(file, left);
		QProcess proc;
		start(proc);
		wait_for([&]() {said += other.readAll(); return said.contains("came") || said.contains("told");});
		check("someone else on a dead name is told nothing", said.contains("came") && !said.contains("told") && up(proc));
		put(file, "..\\" + QDir::toNativeSeparators(self).toLatin1() + left.right(33));
		idle(300);
		check("a name that leads out of the pipes is no name", up(proc) && got.isEmpty());
		put(file, good);
		check("...and the running copy gets the file", wait_for([&]() {return !got.isEmpty();}));
		got.clear();
		check("...and its start ends", over(proc, SENT));
		other.kill();
		other.waitForFinished();
		// the same from the pid the lock has, as one used again after a crash: only the secret tells
		QLocalServer same;
		QByteArray told;
		int came = 0;
		QObject::connect(&same, &QLocalServer::newConnection, [&]() {
			QLocalSocket* sock = same.nextPendingConnection();
			came++;
			QObject::connect(sock, &QLocalSocket::readyRead, [&told, sock]() {told += sock->readAll();});
			sock->write(SINGLE_HELLO " " + QByteArray(32, 'e') + "\n");
			sock->flush();
		});
		check("a dead name is free to take", same.listen(dead));
		put(file, left);
		QProcess again;
		start(again);
		check("...with the lock's pid: told nothing without the secret", wait_for([&]() {return came > 1;}) && told.isEmpty() && up(again));
		put(file, good);
		check("...and the running copy gets the file", wait_for([&]() {return !got.isEmpty();}) && told.isEmpty());
		got.clear();
		check("...and its start ends", over(again, SENT));
		check("the name file cannot be deleted while it listens", !QFile::remove(file) && QFile::exists(file));
		nameFile = file;
	}
#endif
	{
		single_closing(true);
		QProcess late;
		start(late);
		check("a closing copy takes no file", over(late, 0) && got.isEmpty());
		single_closing(false);
	}
	{
		QProcess left;
		start(left);
		wait_for([&]() {return !got.isEmpty();});
		single_stop();
		check("the copy ends with the file not open: its start opens it", over(left, 0));
		got.clear();
	}
#ifdef _WIN32
	check("the name file goes with it", !nameFile.isEmpty() && !QFile::exists(nameFile));
#endif
	QProcess next;
	start(next);
	check("no copy left: an ordinary start", over(next, 0));
}
#endif

int main(int ac, char** av) {
	QCoreApplication app(ac, av);
#ifndef __APPLE__
	if ((ac == 4) && !qstrcmp(av[1], "--send")) {
		const bool sent = single_start(single_args({av[3]}), av[2], true);
		single_stop();
		return sent ? SENT : 0;
	}
#endif
#ifdef _WIN32
	if ((ac == 3) && !qstrcmp(av[1], "--squat")) return squat(av[2]);
#endif
	const QString here = QDir::currentPath() + "/";

	xSingleArgs res = single_args({});
	check("nothing", !res.own && res.listen && res.files.isEmpty() && (res.run == -1) && res.confdir.isEmpty());
	res = single_args({"game.tap", "", "sub/game.zip/Side B.tzx"});
	check("files, their full paths", !res.own && (res.files.size() == 2) && (res.files[0].second == here + "game.tap")
		&& (res.files[1].second == here + "sub/game.zip/Side B.tzx"));
	res = single_args({"--disk", "b", "data.trd", "--disk", "0", "boot.trd", "--disk", "D", "c.trd", "--disk", "x", "d.trd"});
	check("--disk for the files after it", !res.own && (res.files.size() == 4) && (res.files[0].first == 1)
		&& (res.files[1].first == 0) && (res.files[2].first == 3) && (res.files[3].first == 3));
	check("--autostart", single_args({"--autostart", "a.tap"}).run == 1);
	check("--no-autostart", single_args({"a.tap", "--no-autostart"}).run == 0);
	res = single_args({"--confdir", "cfg", "--no-update-check", "a.tap"});
	check("--confdir", !res.own && (res.confdir == "cfg") && (res.files.size() == 1));

	const QStringList own = {"--new-instance", "-m", "-d", "-s", "--fullscreen", "--no-gl", "--sdcard", "--poke", "-l", "-f", "--pc",
		"--bp", "--brk", "--control", "--control-port", "--dezog", "--video-out", "--wav-out", "--host", "--join", "--log", "-c",
		"--update-from", "--no-such-option", "--disk", "--confdir"};	// the last two with no value
	for (const QString& arg : own) {
		res = single_args({"a.tap", arg});
		check(qPrintable(arg + ": a copy of its own"), res.own && res.listen);
	}
	for (const QString& arg : QStringList{"-h", "--help", "--bench", "--bench-hash", "--np-host", "--np-local"}) {
		res = single_args({arg, "10"});
		check(qPrintable(arg + ": and no one's to hand files to"), res.own && !res.listen);
	}
#ifndef __APPLE__
	check_protocol();
#endif
	std::printf("%d failures\n", failures);
	return failures != 0;
}
