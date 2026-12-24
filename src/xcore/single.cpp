#ifdef _WIN32
// the pipe server's pid needs Vista's headers; Qt 5's MinGW asks for XP's
#if !defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0600)
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#endif

#include "single.h"
#include "../libxpeccy/xlog.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#ifdef _WIN32
	#include <windows.h>
#endif

#define SINGLE_DONE	"done\n"		// the files are open: whoever made them may delete them
#define SINGLE_FILE_MAX	200			// ...nor the name file: it has 79 characters
#define SINGLE_MAX	(1 << 20)		// a message no longer than that
#define SINGLE_WAIT	10000			// ms for a copy that is starting, or hung
#define SINGLE_CLOSING	3000			// ...for one that is closing
#define SINGLE_RETRY	2000			// ms between tries for the lock another copy has

int single_drive(const QString& val) {
	const int num = (val.size() == 1) ? QString("0123abcd").indexOf(val.toLower()) : -1;
	return (num < 0) ? -1 : (num & 3);
}

xSingleArgs single_args(const QStringList& args) {
	xSingleArgs res;
	int drv = 0;
	for (int i = 0; i < args.size(); i++) {
		const QString& arg = args[i];
		const bool more = (i + 1 < args.size());
		if ((arg == "-h") || (arg == "--help") || arg.startsWith("--bench") || arg.startsWith("--np-")) {
			res.own = true;
			res.listen = false;
		} else if ((arg == "--confdir") && more) {
			res.confdir = args[++i];
		} else if (arg == "--autostart") {
			res.run = 1;
		} else if (arg == "--no-autostart") {
			res.run = 0;
		} else if ((arg == "--disk") && more) {
			const int num = single_drive(args[++i]);
			if (num >= 0) drv = num;
		} else if (arg == "--no-update-check") {
			continue;
		} else if (arg.startsWith('-')) {
			res.own = true;
		} else if (!arg.isEmpty()) {
			res.files.append(qMakePair(drv, QFileInfo(arg).absoluteFilePath()));
		}
	}
	return res;
}

static struct {
	bool able = false;	// this start may listen
	bool closing = false;
	QString lockPath;
	QString sockName;	// Windows: the listening copy's own, see single_listen()
	QByteArray secret;	// ...as is this, empty elsewhere
	QString namePath;	// ...and the file others read it from
	std::unique_ptr<QFile> nameFile;	// that file, open while it listens: a temp cleaner cannot delete it
	std::unique_ptr<QLockFile> lock;	// held: this is the copy that listens
	QPointer<QLocalServer> srv;
	QPointer<QTimer> retry;
	QPointer<QObject> taken;	// owns the sockets whose files are taken: they outlive srv
	std::function<void(const xSingleArgs&)> fn;
	QList<xSingleArgs> early;	// came before there was a window for them
} sng;

static void single_let_go() {
	delete sng.retry;
	if (sng.nameFile) sng.nameFile->remove();
	sng.nameFile.reset();
	delete sng.srv;
	sng.lock.reset();		// last: a start that gets it is to find the name free
}

#ifndef __APPLE__

// the program's own path; an AppImage runs from a mount made anew each time
static QString program_path() {
	const QString dir = QCoreApplication::applicationDirPath();
	const QString mount = qEnvironmentVariable("APPDIR");
	const QString image = qEnvironmentVariable("APPIMAGE");
	if (!mount.isEmpty() && !image.isEmpty() && dir.startsWith(mount)) return QFileInfo(image).canonicalFilePath();
	return QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
}

// with no links in it, the same before the folder is there and after
static QString real_path(const QString& path) {
	QFileInfo inf(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
	QString rest;
	while (!inf.exists() && !inf.isRoot() && (inf.path() != inf.filePath())) {
		rest = "/" + inf.fileName() + rest;
		inf = QFileInfo(inf.path());
	}
	return QDir::cleanPath((inf.exists() ? inf.canonicalFilePath() : inf.filePath()) + rest);
}

// the desktop the window is on: a user may have two, and a file opens on the one it was opened from
static QString session_name() {
#ifdef _WIN32
	DWORD id = 0;
	ProcessIdToSessionId(GetCurrentProcessId(), &id);
	return QString::number(id);
#else
	return qEnvironmentVariable("WAYLAND_DISPLAY") + "\n" + qEnvironmentVariable("DISPLAY");
#endif
}

QString single_dir() {
#ifdef _WIN32
	// not %TEMP%, which may be shared
	const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
	return dir.isEmpty() ? dir : (dir + "/Temp");
#else
	return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
#endif
}

// The names go by the user, the desktop, the program and the settings folder. Not kept in that
// folder: a lock copied to another computer with it would never be taken over. false: no folder
// that is the user's alone, and another user could answer for the running copy.
static bool single_names(const QString& confdir) {
	QString key = program_path() + "\n" + real_path(confdir);
#ifdef _WIN32
	key = key.toLower();
#endif
	key += "\n" + QDir::homePath() + "\n" + session_name();
	const QString name = SINGLE_NAME + QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
	const QString dir = single_dir();
	if (dir.isEmpty()) return false;
	sng.lockPath = QDir(dir).filePath(name + ".lock");
#ifdef _WIN32
	QDir().mkpath(dir);
	sng.namePath = QDir(dir).filePath(name + ".pipe");
#else
	sng.sockName = QDir(dir).filePath(name + ".sock");
#endif
	return true;
}

static void single_take(QLocalSocket* sock) {
	if (sng.closing || (sock->bytesAvailable() > SINGLE_MAX)) {
		sock->abort();
		return;
	}
	if (!sock->canReadLine()) return;
	const QJsonObject obj = QJsonDocument::fromJson(sock->readLine()).object();
	if (obj.isEmpty()) {
		sock->abort();
		return;
	}
	xSingleArgs args;
	args.run = qBound(-1, obj["run"].toInt(-1), 1);
	args.token = obj["token"].toString().toUtf8();
	const QJsonArray files = obj["files"].toArray();
	for (const QJsonValue& val : files)
		args.files.append(qMakePair(val.toObject()["drive"].toInt() & 3, val.toObject()["path"].toString()));
	if (!sng.taken) sng.taken = new QObject(qApp);
	sock->setParent(sng.taken);
	const QPointer<QLocalSocket> from(sock);
	args.from = std::shared_ptr<void>(sock, [from](void*) {
		if (!from) return;
		from->write(SINGLE_DONE);
		from->flush();
	});
	xlog(XLG_APP, XLL_INFO, "another start hands over %i files", (int)args.files.size());
	if (sng.fn) {
		sng.fn(args);
	} else {
		sng.early.append(args);
	}
}

#ifdef _WIN32
static QByteArray random_hex() {
	quint32 rnd[4];
	QRandomGenerator::system()->fillRange(rnd);
	return QByteArray((const char*)rnd, sizeof(rnd)).toHex();
}
#endif

static bool single_listen() {
#ifdef _WIN32
	// A pipe keeps the access rights its first maker gave the name, and anyone may make one
	// first: a new name each time, told in a file of the user's own. So is a secret, which the
	// hello has: a crash leaves the file, and anyone may take a name that was seen.
	sng.sockName = SINGLE_NAME + QString::fromLatin1(random_hex());
	sng.secret = " " + random_hex();
#else
	QLocalServer::removeServer(sng.sockName);	// a crashed copy's: the lock says it is gone
#endif
	QLocalServer* srv = new QLocalServer(qApp);
	srv->setSocketOptions(QLocalServer::UserAccessOption);
	QString err;
	if (!srv->listen(sng.sockName)) err = srv->errorString();
#ifdef _WIN32
	if (err.isEmpty()) {
		sng.nameFile.reset(new QFile(sng.namePath));
		if (!sng.nameFile->open(QIODevice::WriteOnly) || (sng.nameFile->write(sng.sockName.toLatin1() + sng.secret) < 0) || !sng.nameFile->flush()) {
			err = sng.nameFile->errorString();
			sng.nameFile.reset();
		}
	}
#endif
	if (!err.isEmpty()) {
		xlog(XLG_APP, XLL_WARN, "single instance: %s", err.toLocal8Bit().constData());
		delete srv;
		sng.able = false;
		return false;
	}
	QObject::connect(srv, &QLocalServer::newConnection, srv, [srv]() {
		while (QLocalSocket* sock = srv->nextPendingConnection()) {
			QObject::connect(sock, &QLocalSocket::disconnected, sock, &QObject::deleteLater);
			if (sng.closing) {
				sock->abort();
				sock->deleteLater();
				continue;
			}
			QObject::connect(sock, &QLocalSocket::readyRead, sock, [sock]() {single_take(sock);});
			sock->write(SINGLE_HELLO + sng.secret + "\n");
			sock->flush();
		}
	});
	sng.srv = srv;
	return true;
}

// true: this copy has the lock now, and listens
static bool single_hold() {
	if (sng.lock) return true;
	std::unique_ptr<QLockFile> lock(new QLockFile(sng.lockPath));
	lock->setStaleLockTime(0);		// held as long as its program runs, however long
	if (!lock->tryLock(0)) {
		if (lock->error() != QLockFile::LockFailedError) sng.able = false;	// cannot be made there
		return false;
	}
	if (!single_listen()) return false;	// no one is to wait for a copy that does not answer
	sng.lock = std::move(lock);
	return true;
}

// where the running copy listens and what it proves itself with; false: not told yet
static bool single_find(QString* name, QByteArray* secret) {
	*name = sng.sockName;
	secret->clear();
	if (sng.namePath.isEmpty()) return true;
	QFile file(sng.namePath);
	if (!file.open(QIODevice::ReadOnly)) return false;
	// checked: a name with ".." in it could lead to a file instead of a pipe
	static const QRegularExpression good("^(" SINGLE_NAME "[0-9a-f]{32})( [0-9a-f]{32})\\z");
	const QRegularExpressionMatch found = good.match(QString::fromLatin1(file.read(SINGLE_FILE_MAX)));
	*name = found.captured(1);
	*secret = found.captured(2).toLatin1();
	return found.hasMatch();
}

#ifdef _WIN32
static DWORD server_pid(const QLocalSocket& sock) {
	ULONG pid = 0;
	return GetNamedPipeServerProcessId((HANDLE)sock.socketDescriptor(), &pid) ? pid : 0;
}
#endif

// the one at the other end is the one that has the lock, as far as pids tell
static bool has_lock(const QLocalSocket& sock) {
#ifdef _WIN32
	qint64 pid = 0;
	QString host, app;
	return QLockFile(sng.lockPath).getLockInfo(&pid, &host, &app) && (pid > 0) && (server_pid(sock) == (DWORD)pid);
#else
	Q_UNUSED(sock)
	return true;
#endif
}

// The files to the copy that has the lock. The files go only after its hello: what is written
// to a copy that hangs would be read, and opened, once it comes to.
static bool single_send(const xSingleArgs& args) {
	QJsonArray files;
	for (const QPair<int, QString>& file : args.files)
		files.append(QJsonObject{{"drive", file.first}, {"path", file.second}});
	const QJsonObject obj{{"files", files}, {"run", args.run}, {"token", qEnvironmentVariable("XDG_ACTIVATION_TOKEN")}};
	const QByteArray msg = QJsonDocument(obj).toJson(QJsonDocument::Compact) + "\n";
	QElapsedTimer time;
	time.start();
	qint64 end = SINGLE_WAIT;
	int none = 0;
	while (time.elapsed() < end) {
		if (single_hold() || !sng.able) return false;	// it has closed meanwhile
		// Windows says "locked" of a folder that cannot be written, too
		none = QFileInfo::exists(sng.lockPath) ? 0 : (none + 1);
		if (none > 5) sng.able = false;
		QString name;
		QByteArray secret;
		QLocalSocket sock;
		if (single_find(&name, &secret)) sock.connectToServer(name);
		if (!sock.waitForConnected(500)) {
			if (sock.error() == QLocalSocket::SocketAccessError) return false;	// run as administrator, say
		} else if (has_lock(sock)) {
			while (!sock.canReadLine() && (time.elapsed() < end) && sock.waitForReadyRead((int)qMax<qint64>(1, end - time.elapsed()))) {}
			const QByteArray hello = sock.canReadLine() ? sock.readLine() : QByteArray();
			if (hello == SINGLE_HELLO + secret + "\n") {
#ifdef _WIN32
				// only the program in front may put another there, and this start is it
				AllowSetForegroundWindow(server_pid(sock));
#endif
				sock.write(msg);
				sock.flush();
				// An archiver deletes the file as soon as this ends. A dialog there may keep it
				// waiting, so no limit: a file given up on would open there later too.
				while (!sock.canReadLine() && sock.waitForReadyRead(-1)) {}
				return sock.readLine() == SINGLE_DONE;	// or it has ended with the files still waiting
			}
			if (hello.isEmpty()) end = qMin<qint64>(end, time.elapsed() + SINGLE_CLOSING);	// hung up on: it is closing
			else if (!hello.startsWith(SINGLE_HELLO)) return false;	// another version
		}
		QThread::msleep(50);
	}
	return false;
}

bool single_start(const xSingleArgs& args, const QString& confdir, bool on) {
	const bool restart = qEnvironmentVariableIsSet(SINGLE_RESTART);
	qunsetenv(SINGLE_RESTART);
	sng.able = args.listen && single_names(confdir);
	if (!sng.able || !on || single_hold()) return false;
	return !args.own && !restart && single_send(args);
}

void single_apply(bool on) {
	if (!on) single_let_go();
	if (!on || !sng.able || sng.retry || single_hold()) return;
	// another copy listens: this one does once that has closed
	sng.retry = new QTimer(qApp);
	QObject::connect(sng.retry, &QTimer::timeout, sng.retry, []() {
		if (!sng.able || (!sng.closing && single_hold())) sng.retry->deleteLater();
	});
	sng.retry->start(SINGLE_RETRY);
}

#else

bool single_start(const xSingleArgs&, const QString&, bool) {
	return false;
}

void single_apply(bool) {
}

#endif

void single_closing(bool on) {
	sng.closing = on;
}

void single_stop() {
	single_let_go();
	delete sng.taken;
}

void single_on_files(std::function<void(const xSingleArgs&)> fn) {
	sng.fn = fn;
	const QList<xSingleArgs> early = sng.early;
	sng.early.clear();
	for (const xSingleArgs& args : early) fn(args);
}
