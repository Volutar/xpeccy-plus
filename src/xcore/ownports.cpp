#include "ownports.h"

#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSysInfo>

#include <memory>
#include <mutex>

#ifndef _WIN32
	#include <cerrno>
	#include <csignal>
	#include <unistd.h>
#endif

static std::mutex ownMtx;
static struct {
	int port = 0;
	std::unique_ptr<QLockFile> lock;	// what the other copies see
} ownPorts[OWN_PORT_COUNT];

// xpeccy-port-<port>-<user>.lock: a user's file is not another's to take over or remove
static QString port_lock_name(int port, const QString& user) {
	return QString("xpeccy-port-%1-%2.lock").arg(port).arg(user);
}

static QString port_lock_user() {
#ifdef _WIN32
	return "0";		// the folder is the user's own
#else
	return QString::number(getuid());
#endif
}

static std::unique_ptr<QLockFile> port_lock(const QString& name) {
	std::unique_ptr<QLockFile> lock(new QLockFile(QDir::temp().filePath(name)));
	lock->setStaleLockTime(0);		// held as long as its program runs, however long
	return lock;
}

void own_port_set(int who, int port) {
	std::lock_guard<std::mutex> hold(ownMtx);
	if (ownPorts[who].port == port) return;
	ownPorts[who].lock.reset();
	ownPorts[who].port = port;
	if (!port) return;
	ownPorts[who].lock = port_lock(port_lock_name(port, port_lock_user()));
	ownPorts[who].lock->tryLock(100);	// (another copy looks at it with a lock of its own)
}

// a running program holds it
static bool port_lock_live(const QString& name) {
	std::unique_ptr<QLockFile> lock = port_lock(name);
	if (lock->tryLock(0) || (lock->error() != QLockFile::LockFailedError)) return false;
#ifndef _WIN32
	// left by a copy another user ran on this computer: not this one's to remove
	qint64 pid = 0;
	QString host, app;
	if (lock->getLockInfo(&pid, &host, &app) && (pid > 0) && (host.isEmpty() || (host == QSysInfo::machineHostName()))
		&& kill((pid_t)pid, 0) && (errno == ESRCH)) return false;
#endif
	return true;
}

bool own_port(int port) {
	std::lock_guard<std::mutex> hold(ownMtx);
	for (const auto& own : ownPorts)
		if (own.port == port) return true;
#ifdef _WIN32
	const QString name = port_lock_name(port, port_lock_user());
	return QFileInfo::exists(QDir::temp().filePath(name)) && port_lock_live(name);
#else
	const QStringList found = QDir::temp().entryList({port_lock_name(port, "*")}, QDir::Files | QDir::Hidden | QDir::System);
	for (const QString& name : found)
		if (port_lock_live(name)) return true;
	return false;
#endif
}
