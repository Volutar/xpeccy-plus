// GetFinalPathNameByHandleW is Vista's; a 32-bit MinGW defaults below it (Qt 5 needs Windows 7)
#if defined(_WIN32) && (!defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0600))
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QStringList>
#include <QHash>
#include <QSet>
#include <QMutex>

#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#else
#include <chrono>
#include <stdio.h>
#endif

#include "vfat_scan.h"
#include "pathways.h"
#include "szxmount.h"
#include "xcore.h"
#include "pacing.h"
#include "npsync.h"
#include "../libxpeccy/xlog.h"

// Host folder -> synthetic FAT32 volume. The scan and the host side of the guest's
// writes live here so libxpeccy stays free of platform code; vfat.c only ever sees
// a tree and calls through vfHost.

#define VFS_MAXDEPTH	16		// deeper folders are left out
#define VFS_MAXNODES	200000		// and so is anything past this many entries: the scan holds the gui
#define VFS_ROOM	(256u * 2048)	// a folder taking writes has this much free room at least, in sectors
#define VFS_SLOW_NS	1000000000LL	// a read this long is said while it goes on (vfat_scan_notify)
#define VFS_SLOW_EVERY	1024		// entries between looks at the clock
#define VFS_STOP_EVERY	64		// ...and between asks whether to stop

static void (*vfsSlow)(const QString&, bool) = NULL;

void vfat_scan_notify(void (*hook)(const QString& path, bool on)) {
	vfsSlow = hook;
}

// == the host side, all paths UTF-8 ==

static QString vfh_str(const char* path) {
	return QString::fromUtf8(path);
}

static int vfh_mkdir(void*, const char* path) {
	return QDir().mkdir(vfh_str(path)) ? 0 : -1;
}

#ifdef _WIN32
// Qt takes any path ending in ".lnk" for a shell shortcut and answers for its target, even with
// no file there: whether a file exists, its size and time, and renames are asked of Windows.
static bool vfh_attr(const QString& path, WIN32_FILE_ATTRIBUTE_DATA* d) {
	return GetFileAttributesExW(path_wide(path).c_str(), GetFileExInfoStandard, d) != 0;
}

// in seconds, cut as QFileInfo::lastModified() gives them: a host file's time is compared
// with the one the scan took
static long long vfh_mtime(const FILETIME& when) {
	unsigned long long t = ((unsigned long long)when.dwHighDateTime << 32) | when.dwLowDateTime;
	return ((long long)(t / 10000) - 11644473600000LL) / 1000;
}

#endif

static FILE* vfh_open(void*, const char* path, const char* mode) {
#ifdef _WIN32
	return _wfopen(path_wide(vfh_str(path)).c_str(), QString(mode).toStdWString().c_str());
#else
	return fopen(QFile::encodeName(vfh_str(path)).constData(), mode);
#endif
}

static int vfh_kind(void*, const char* path) {
#ifdef _WIN32
	WIN32_FILE_ATTRIBUTE_DATA d;
	if (!vfh_attr(vfh_str(path), &d)) return 0;
	return (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 1;
#else
	QFileInfo inf(vfh_str(path));
	if (!inf.exists() && !inf.isSymLink()) return 0;
	return inf.isDir() ? 2 : 1;
#endif
}

static int vfh_rename(void* ctx, const char* from, const char* to) {
	if (vfh_kind(ctx, to)) return -1;		// a plain rename() would take its place
#ifdef _WIN32
	return MoveFileW(path_wide(vfh_str(from)).c_str(), path_wide(vfh_str(to)).c_str()) ? 0 : -1;
#else
	return QDir().rename(vfh_str(from), vfh_str(to)) ? 0 : -1;
#endif
}

static int vfh_replace(void*, const char* from, const char* to) {
#ifdef _WIN32
	return MoveFileExW(path_wide(vfh_str(from)).c_str(), path_wide(vfh_str(to)).c_str(), MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
#else
	return ::rename(QFile::encodeName(vfh_str(from)).constData(), QFile::encodeName(vfh_str(to)).constData());
#endif
}

static int vfh_remove(void*, const char* path, int isdir) {
	QString p = vfh_str(path);
	if (conf.fold.trash && !p.section('/', -1).startsWith(VF_TMPMARK)) {	// a temporary file of ours is not the user's
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
#ifdef _WIN32
		// the trash is a shell operation, which wants COM on the thread asking
		static thread_local bool com = false;
		if (!com) {
			CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
			com = true;
		}
#endif
		if (QFile::moveToTrash(p)) return 0;
#endif
		// no trash there: the file stays, and comes back on the next read of the folder
		xlog(XLG_DISK, XLL_WARN, "folder: %s could not go to the trash, kept", path);
		return -1;
	}
	return (isdir ? QDir().rmdir(p) : QFile::remove(p)) ? 0 : -1;
}

static int vfh_truncate(void*, const char* path, long long size) {
	QFile file(vfh_str(path));
	return file.resize(size) ? 0 : -1;
}

static int vfh_empty(void*, const char* path) {
	return path_names(vfh_str(path), true, 1).isEmpty() ? 1 : 0;
}

static void vfh_settime(void*, const char* path, unsigned int mtime) {
	QFile file(vfh_str(path));
	if (file.open(QIODevice::ReadWrite))
		file.setFileTime(QDateTime::fromMSecsSinceEpoch((qint64)mtime * 1000), QFileDevice::FileModificationTime);
}

static int vfh_stat(void*, const char* path, long long* size, long long* mtime) {
#ifdef _WIN32
	WIN32_FILE_ATTRIBUTE_DATA d;
	if (!vfh_attr(vfh_str(path), &d)) return -1;
	*size = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 0 : (((long long)d.nFileSizeHigh << 32) | d.nFileSizeLow);
	*mtime = vfh_mtime(d.ftLastWriteTime);
#else
	QFileInfo inf(vfh_str(path));
	if (!inf.exists()) return -1;
	*size = inf.size();
	*mtime = inf.lastModified().toMSecsSinceEpoch() / 1000;	// as the scan takes it
#endif
	return 0;
}

// a case-blind disk answers for another case of a name too, and Windows for an 8.3 alias:
// the name as the host keeps it must be this one
static int vfh_exact(void* ctx, const char* path) {
	if (!vfh_kind(ctx, path)) return 0;
	QString p = vfh_str(path);
	QString name = QFileInfo(p).fileName();
#ifdef _WIN32
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW(path_wide(p).c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return 0;
	FindClose(h);
	return (QString::fromWCharArray(fd.cFileName) == name) ? 1 : 0;
#else
	return QDir(QFileInfo(p).path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).contains(name) ? 1 : 0;
#endif
}

static unsigned int vfh_clock(void*) {
	using namespace std::chrono;
	return (unsigned int)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static const vfHost vfs_host = {
	NULL, vfh_open, vfh_mkdir, vfh_rename, vfh_replace, vfh_remove, vfh_truncate, vfh_kind, vfh_empty, vfh_settime, vfh_stat,
	vfh_exact, vfh_clock
};

// == the scan ==

// what a scan had to leave out
struct vfsDrop {
	int deep = 0;			// folders past VFS_MAXDEPTH
	int full = 0;			// entries past VF_MAXDENTS in their folder
	int big = 0;			// files too big for FAT
	bool count = false;		// stopped at VFS_MAXNODES
	unsigned long long bytes = 0;	// what the files hold
	long long start = 0;		// when the read began
	bool slow = false;		// it took long last time
	bool told = false;		// ...and it has been said to take long
	bool quiet = false;		// nothing said on the screen
	unsigned looked = 0;		// entries seen, taken or not
	std::function<bool()> stop;	// true ends the scan, with no volume
	bool stopped() const {return stop && stop();}
};

// a read past VFS_SLOW_NS is said once; a folder that took that long last time, at once
// (a card image is made of a folder on a thread of its own)
static QSet<QString> vfsSlowRoots;
static QMutex vfsSlowLock;

static void vfs_slow_check(const QString& root, vfsDrop& drop) {
	if (!vfsSlow || drop.told || drop.quiet) return;
	if (!drop.slow && (paceClockNs() - drop.start <= VFS_SLOW_NS)) return;
	drop.told = true;
	vfsSlow(root, true);
}

// the shares a folder's junctions were let into, by its whole name (vfs_key): read again, it keeps
// what it had though the user goes there no more, or a refresh would take that part out under the
// guest. No more of them than folders mounted in the run
static QHash<QString, QStringList> vfsShares;
static QMutex vfsSharesLock;

static QString vfs_key(const QString& root) {
	return root.isEmpty() ? root : QDir::cleanPath(QFileInfo(root).absoluteFilePath());
}

static QStringList vfs_shares(const QString& root) {
	const QStringList known = szx_net_shares();
	QMutexLocker lock(&vfsSharesLock);
	return known + vfsShares.value(vfs_key(root));
}

static void vfs_shares_keep(const QString& root, const PathWays& ways) {
	if (ways.taken().isEmpty()) return;
	QMutexLocker lock(&vfsSharesLock);
	QStringList& had = vfsShares[vfs_key(root)];
	had += ways.taken();
	had.removeDuplicates();
}

struct vfsDir {
	int idx;
	QString path;
	int depth;
	PathWays* ways;
};

// A file of the System/Next folder beside the program that is not shown on a card that takes no
// writes: its autoexec.1st runs the welcome pages, which such a card can never switch
// off, so it boots to the menu
static bool vfs_hidden(const QString& dir, const QString& name) {
	static const QString rel = "nextzxos/autoexec.1st";
	if (conf.path.sysnextDir.empty() || name.compare("autoexec.1st", Qt::CaseInsensitive)) return false;
	QString hide = QDir(QString::fromLocal8Bit(conf.path.sysnextDir.c_str())).absoluteFilePath(rel);
	return QFileInfo(hide) == QFileInfo(QDir(dir).filePath(name));
}

// where a folder really is, junctions followed, in one spelling to compare: Qt's
// canonical path does not see through a junction
static QString real_dir(const QString& path) {
#ifdef _WIN32
	HANDLE h = CreateFileW(path_wide(path).c_str(), 0,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
	if (h != INVALID_HANDLE_VALUE) {
		wchar_t buf[4096];
		DWORD n = GetFinalPathNameByHandleW(h, buf, 4096, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
		CloseHandle(h);
		if (n && (n < 4096)) {
			QString res = QString::fromWCharArray(buf, n);
			if (res.startsWith("\\\\?\\UNC\\")) res = "\\\\" + res.mid(8);
			else if (res.startsWith("\\\\?\\")) res = res.mid(4);
			return QDir::fromNativeSeparators(res).toLower();
		}
	}
	return QDir::cleanPath(QFileInfo(path).absoluteFilePath()).toLower();
#else
	QString res = QFileInfo(path).canonicalFilePath();
	return res.isEmpty() ? QDir::cleanPath(QFileInfo(path).absoluteFilePath()) : res;
#endif
}

QString vfat_real_dir(const QString& path) {
	return real_dir(path);
}

QList<vfatEntry> vfat_list(const QString& dir, PathWays* ways, bool sorted) {
	QList<vfatEntry> res;
#ifdef _WIN32
	path_each(dir, QString(), [&](const QString& name, const WIN32_FIND_DATAW& fd) {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) return true;
		if (path_is_link(fd) && ((fd.dwReserved0 == IO_REPARSE_TAG_SYMLINK) || ways->leftOut(dir + "/" + name))) return true;
		const bool folder = fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
		res.append({name, folder, folder ? 0 : (((long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow), vfh_mtime(fd.ftLastWriteTime)});
		return true;
	});
	if (sorted) std::sort(res.begin(), res.end(), [](const vfatEntry& a, const vfatEntry& b) {
		return (a.dir != b.dir) ? a.dir : (a.name < b.name);
	});
#else
	Q_UNUSED(ways)
	const QFileInfoList list = QDir(dir).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::System,
		sorted ? QDir::SortFlags(QDir::Name | QDir::DirsFirst) : QDir::SortFlags(QDir::Unsorted));
	for (const QFileInfo& inf : list)
		if (!inf.isSymLink() && (inf.isDir() || inf.isFile()))
			res.append({inf.fileName(), inf.isDir(), inf.size(), inf.lastModified().toMSecsSinceEpoch() / 1000});
#endif
	return res;
}

// what the names in a folder start with: a drive's root ends in a slash as it is
static QString dir_slash(const QString& dir) {
	return dir.endsWith('/') ? dir : dir + "/";
}

// The folders a tree was gone into. One reached a second time - a junction back up the tree,
// two to one place - is taken once, and a junction into the tree itself not at all:
// deleting one copy would take the file from the other.
struct vfsSeen {
	QStringList tops;		// the root, and a folder from elsewhere put in it
	QSet<QString> dirs;

	explicit vfsSeen(const QString& root) {top(root);}
	void top(const QString& path) {
		const QString real = real_dir(path);
		if (!tops.isEmpty() && dir_slash(real).startsWith(dir_slash(tops.first()))) return;	// in the root too, by its own name
		tops.append(real);
		dirs.insert(real);
	}
	// name in the folder that really is in, at path
	bool take(const QString& in, const QString& name, const QString& path) {
		const QString real = real_dir(path);
		if (dirs.contains(real)) return false;
#ifdef _WIN32
		const bool link = (real != (dir_slash(in) + name).toLower());
#else
		const bool link = (real != dir_slash(in) + name);
#endif
		for (const QString& one : tops)
			if (link && real.startsWith(dir_slash(one))) return false;
		dirs.insert(real);
		return true;
	}
};

void vfat_walk(const QString& root, const std::function<bool(const vfatEntry&)>& take) {
	PathWays ways(root, [root]() {return vfs_shares(root);}, true);
	vfsSeen seen(root);
	QList<QPair<QString, int>> queue;		// a folder and how deep it is
	queue.append(qMakePair(root, 0));
	while (!queue.isEmpty()) {
		const QPair<QString, int> cur = queue.takeFirst();
		const QString real = real_dir(cur.first);
		for (const vfatEntry& ent : vfat_list(cur.first, &ways, false)) {
			const QString path = cur.first + "/" + ent.name;
			if (ent.dir && ((cur.second >= VFS_MAXDEPTH) || !seen.take(real, ent.name, path))) continue;
			if (!take(ent)) return;
			if (ent.dir) queue.append(qMakePair(path, cur.second + 1));
		}
	}
}

// breadth first, so whatever a limit cuts off is the deepest level and never
// the loader in the root
static void vfat_scan_tree(vFat* vf, const QString& root, const QString& sub, const QString& subName, const QString* only, bool writable, bool restore,
		bool home, vfsDrop& drop, PathWays& rootWays, PathWays& subWays) {
	QList<vfsDir> queue;
	vfsSeen seen(root);
	queue.append({0, root, 0, &rootWays});
	if (!sub.isEmpty()) {
		// a folder from elsewhere: the guest sees it in the root, the host side leaves it be
		QByteArray name = subName.toUtf8();
		int idx = vfat_add(vf, 0, name.constData(), 0, QFileInfo(sub).lastModified().toMSecsSinceEpoch() / 1000, 1);
		if (idx >= 0) {
			vfat_pin(vf, idx, QDir::cleanPath(QFileInfo(sub).absoluteFilePath()).toUtf8().constData());
			if (!only) {
				if (home) vfat_home(vf, idx);
				seen.top(sub);
				queue.append({idx, sub, 1, &subWays});
			} else {
				// the folder is not listed: the one file is asked for by its name
				vf->node[idx].cut = 1;
				QFileInfo inf(QDir(sub).filePath(*only));
				if (!only->isEmpty() && inf.isFile() && (inf.size() <= VF_MAXFILE)) {
					if (vfat_add(vf, idx, only->toUtf8().constData(), (unsigned int)inf.size(), inf.lastModified().toMSecsSinceEpoch() / 1000, 0) >= 0)
						drop.bytes += inf.size();
				}
			}
		}
	}
	for (int q = 0; q < queue.size(); q++) {
		vfsDir cur = queue[q];			// a copy: appending moves the list
		QString curReal = real_dir(cur.path);
		vfs_slow_check(root, drop);		// one folder of thousands is a long listing of its own
		const QDir dir(cur.path);
		const QList<vfatEntry> list = vfat_list(cur.path, cur.ways);
		if (drop.stopped()) return;
		for (vfatEntry ent : list) {
			if (!(drop.looked % VFS_STOP_EVERY) && drop.stopped()) return;
			if (!(++drop.looked % VFS_SLOW_EVERY)) vfs_slow_check(root, drop);
			if (vf->nodes >= VFS_MAXNODES) {
				drop.count = true;
				return;
			}
			// hidden anywhere but on Windows: left out there too, the card is the same on every host.
			// Ours below have a dot too: none is put back in System/Next
			if (vf->baseFirst && (cur.ways == &rootWays) && ent.name.startsWith('.')) continue;
			if (ent.name.startsWith(VF_TMPMARK)) {		// left by an interrupted sync
				// ours are where the volume writes: its root, or its home - none on a program's card
				// with no home, whose folder takes nothing
				char* back = (restore && writable && (cur.idx == vf->home) && (!home || vf->home))
					? vfat_tmp_restore(vf, ent.name.toUtf8().constData()) : NULL;
				if (!back) continue;
				ent.name = QString::fromUtf8(back);
				free(back);
				if (vfh_stat(NULL, (cur.path + "/" + ent.name).toUtf8().constData(), &ent.size, &ent.mtime)) continue;
			}
			unsigned int mtime = (unsigned int)ent.mtime;
			unsigned long long size = (unsigned long long)ent.size;
			const QString path = dir.absoluteFilePath(ent.name);
			QByteArray name = ent.name.toUtf8();
			int idx;
			if (ent.dir) {
				if (cur.depth >= VFS_MAXDEPTH) {
					drop.deep++;
					continue;
				}
				if (!seen.take(curReal, ent.name, path)) continue;
				idx = vfat_add(vf, cur.idx, name.constData(), 0, mtime, 1);
				if (idx >= 0) queue.append({idx, path, cur.depth + 1, cur.ways});
			} else {
				if ((cur.depth == 1) && !writable && vfs_hidden(cur.path, ent.name)) continue;
				if (size > VF_MAXFILE) {
					drop.big++;
					continue;
				}
				idx = vfat_add(vf, cur.idx, name.constData(), (unsigned int)size, mtime, 0);
				if (idx >= 0) drop.bytes += size;
			}
			if (idx == VF_FULL) drop.full++;
			else if (idx < 0) return;
		}
	}
}

// sub: one more folder, put in the root as subName (a name the root does not have), with
// only that file of it if only is given (none if it is empty); sectors: the volume's size,
// 0 for what it holds plus room to write in when writable. build false: the tree alone, and
// *cut says whether the entries' limit cut it short; home: sub, whole, is the volume's home;
// baseFirst: as vFat.baseFirst; quiet: the log alone is told; stop: true ends it, NULL then
static vFat* vfat_scan_in(const QString& path, bool writable, const QString& sub, const QString& subName, const QString* only, unsigned int sectors,
		bool build = true, bool* cut = NULL, bool home = false, bool baseFirst = false, bool quiet = false,
		const std::function<bool()>& stop = nullptr) {
	QFileInfo inf(path);
	if (!inf.isDir() || !inf.isReadable()) return NULL;
	vFat* vf = vfat_create();
	if (!vf) return NULL;
	vf->baseFirst = baseFirst ? 1 : 0;
	QByteArray lpath = QDir::cleanPath(inf.absoluteFilePath()).toUtf8();
	vfat_set_root(vf, lpath.constData(), &vfs_host);
	unsigned int mtime = inf.lastModified().toMSecsSinceEpoch() / 1000;
	vfsDrop drop;
	drop.start = paceClockNs();
	drop.quiet = quiet;
	drop.stop = stop;
	{
		QMutexLocker lock(&vfsSlowLock);
		drop.slow = vfsSlowRoots.contains(path);
	}
	vfat_add(vf, -1, "", 0, mtime, 1);		// root
	PathWays rootWays(path, [path]() {return vfs_shares(path);}, true), subWays(sub, [sub]() {return vfs_shares(sub);}, true);
	vfat_scan_tree(vf, path, sub, subName, only, writable, build, home, drop, rootWays, subWays);
	if (drop.stopped()) {		// at the program's end too: nothing static is touched from here
		vfat_free(vf);
		return NULL;
	}
	vfs_shares_keep(path, rootWays);
	vfs_shares_keep(sub, subWays);
	{
		QMutexLocker lock(&vfsSlowLock);
		if (paceClockNs() - drop.start > VFS_SLOW_NS) vfsSlowRoots.insert(path);
		else vfsSlowRoots.remove(path);
	}
	if (drop.told) vfsSlow(path, false);
	QStringList why;
	if (drop.count) why << QString("everything after %0 entries").arg(VFS_MAXNODES);
	if (drop.deep) why << QString("%0 folders deeper than %1").arg(drop.deep).arg(VFS_MAXDEPTH);
	if (drop.full) why << QString("%0 names exceed the limit of %1 per folder").arg(drop.full).arg(VF_MAXDENTS);
	if (drop.big) why << QString("%0 files of 4G and over").arg(drop.big);
	if (!why.isEmpty()) {
		xlog(XLG_DISK, XLL_WARN, "folder %s: %i entries taken, left out %s", lpath.constData(), vf->nodes - 1, qPrintable(why.join(", ")));
		if (conf.zx && build && !quiet) conf.zx->msg = (char*)" folder only partly fits ";
	}
	if (!build) {
		if (cut) *cut = drop.count;
		return vf;
	}
	// room to write in: as much again as it holds, and VFS_ROOM at least
	unsigned long long minsec = sectors;
	if (!sectors && writable) {
		minsec = (drop.bytes / VF_SECSIZE) * 2 + VFS_ROOM;
		if (minsec > 0x7fffffffull) minsec = 0x7fffffffull;
	}
	if (!vfat_build(vf, (unsigned int)minsec)) {
		xlog(XLG_DISK, XLL_WARN, "folder %s: more than a 32G disk holds, not mounted", lpath.constData());
		if (conf.zx && !quiet) conf.zx->msg = (char*)" folder too big for a disk ";
		vfat_free(vf);
		return NULL;
	}
	vf->writable = writable ? 1 : 0;
	vf->hold = (writable && !conf.fold.asked) ? 1 : 0;	// the first write asks first (MainWin::folderAsk)
	xlog(XLG_DISK, XLL_DEBUG, "folder %s: %i entries, %s", lpath.constData(), vf->nodes - 1, writable ? "read/write" : "read only");
	return vf;
}

vFat* vfat_scan(const QString& path, bool writable, const QString& sub, const QString& subName, const QString* only) {
	return vfat_scan_in(path, writable, sub, subName, only, 0);
}

// for an image made of the folder: laid out as a volume that takes writes
vFat* vfat_scan_sized(const QString& path, unsigned int sectors) {
	return vfat_scan_in(path, true, QString(), QString(), NULL, sectors);
}

// The Next's card for a program from elsewhere: System/Next's folder base, which never gets a
// write, with the program's folder sub in its root as subName - the one part that follows the
// guest, at once, nothing asked - or, cut (only), its file alone; with no home (cut, or no sub:
// a program inside System/Next itself) all of it stays in memory. System/Next's part of it is the
// same for every program and on every computer: a netplay guest makes it of its own (npcard.h).
static vFat* vfat_scan_launch(const QString& base, const QString& sub, const QString& subName, const QString* only, bool baseFirst) {
	vFat* vf = vfat_scan_in(base, true, sub, subName, only, 0, true, NULL, true, baseFirst);
	if (!vf) return NULL;
	vf->hold = 0;
	vf->own = 1;
	if (!vf->home) vfat_read_only(vf, "a program's card with no place to save");
	return vf;
}

vFat* vfat_scan_base(const QString& base, unsigned int sectors, const std::function<bool()>& stop) {
	return vfat_scan_in(base, true, QString(), QString(), NULL, sectors, true, NULL, false, true, true, stop);
}

// the card sdc_mount_launch put in last, to read again as it was made
static struct {
	SDCard* sdc = NULL;
	QString base, sub, name, only;
	bool cut = false;
	bool baseFirst = true;
} launch;

bool sdc_mount_launch(SDCard* sdc, const QString& base, const QString& sub, const QString& subName, const QString* only, int* entries,
		std::function<bool(vFat*)> ok, bool baseFirst) {
	if (!sdc) return false;
	vfat_leave(sdc->vfat);
	char* msg = conf.zx ? conf.zx->msg : NULL;
	vFat* vf = vfat_scan_launch(base, sub, subName, only, baseFirst);
	if (!vf) {
		vfat_stay(sdc->vfat);
		return false;
	}
	if (ok && !ok(vf)) {		// refused as made: the card in stays as it is, its notice unsaid
		if (conf.zx) conf.zx->msg = msg;
		vfat_free(vf);
		vfat_stay(sdc->vfat);
		return false;
	}
	if (entries) *entries = vfat_pin_entries(vf, vfat_pin_node(vf, subName.toUtf8().constData()));
	sdcSetFolder(sdc, base.toLocal8Bit().constData(), vf);
	launch.sdc = sdc;
	launch.base = base;
	launch.sub = sub;
	launch.name = subName;
	launch.only = only ? *only : QString();
	launch.cut = (only != NULL);
	launch.baseFirst = baseFirst;
	return true;
}

// closed too (sdcCloseFile at exit): the config still keeps the user's card, not this one
bool sdc_launch_in(SDCard* sdc) {
	return sdc && (launch.sdc == sdc) && sdc->image && (QString::fromLocal8Bit(sdc->image) == launch.base);
}

// the Next's own card, made in the Next SD Card window: it takes writes and asks nothing
static bool vfs_own(const QString& path) {
	if (!conf.next.own || conf.next.card.empty()) return false;
	return QFileInfo(path) == QFileInfo(QString::fromLocal8Bit(conf.next.card.c_str()));
}

// every volume a folder serves, NULL where there is none
static void fold_volumes(Computer* comp, vFat** vf) {
	vf[0] = comp->sdc->vfat;
	vf[1] = comp->div->card[0]->vfat;
	vf[2] = comp->div->card[1]->vfat;
	vf[3] = comp->ide->master->vfat;
	vf[4] = comp->ide->slave->vfat;
}

vFat* fold_waiting(Computer* comp) {
	vFat* vf[5];
	fold_volumes(comp, vf);
	for (int i = 0; i < 5; i++) {
		if (vfat_waiting(vf[i])) return vf[i];
	}
	return NULL;
}

// again: the volume is still there to try once more
static QString fold_failed(const QString& root, const QString& names, int what, bool again) {
	QStringList says;
	if (what & VFN_COPY) says << "What could not be saved in place is in the top level, with (recovered) in its name.";
	if (what & VFN_MOVED) says << "What could not be moved is in the top level.";
	if (what & VFN_MEMORY) says << "What could not be saved is still in memory.";
	if (what & VFN_LOST) says << "What could not be saved is lost.";
	if (what & VFN_BESIDE) says << "The machine's version of a file also changed on the computer is beside it.";
	if (what & VFN_KEPT) says << "What could not be deleted is still there.";
	if (what & VFN_UNREAD) says << "Xpeccy+ did not write to a file the computer could not read.";
	if (again && (what & (VFN_COPY | VFN_MEMORY | VFN_MOVED))) says << "Xpeccy+ will try again.";
	return QString("Not everything the machine wrote got into the folder\n%0\n\n%1\n\n%2").arg(root, names, says.join('\n'));
}

// what volumes that went had to tell: they may go on the emulation's thread
static QMutex goneLock;
static QStringList goneNews;

static void fold_gone(const char* folder, const char* names, int what) {
	const QString msg = fold_failed(QDir::toNativeSeparators(QString::fromUtf8(folder ? folder : "")), QString::fromUtf8(names), what, false);
	QMutexLocker lock(&goneLock);
	goneNews << msg;
}

static const bool goneTold = (vfat_set_last(fold_gone), true);

QString fold_news(Computer* comp) {
	{
		QMutexLocker lock(&goneLock);
		if (!goneNews.isEmpty()) return goneNews.takeFirst();
	}
	vFat* vf[5];
	fold_volumes(comp, vf);
	for (int i = 0; i < 5; i++) {
		const char* why = "";
		int what = 0;
		// a sync may be on its way: the names are its own till it ends
		if (!vfat_unheard(vf[i])) continue;
		emu_lock();		// waits: fast mode gives a mere try no turn
		int k = vfat_news(vf[i], &why, &what);
		const QString names = QString::fromUtf8(why);
		emu_unlock();
		if (!k) continue;
		// a program's card follows its home alone: that is the folder the news are of
		const char* top = vf[i]->home ? vf[i]->node[vf[i]->home].hroot : vf[i]->root;
		QString root = QDir::toNativeSeparators(QString::fromUtf8(top ? top : ""));
		if (k == 1)
			return QString("The folder\n"
				"%0\n"
				"is no longer written to: %1.\n\n"
				"What the machine writes now stays in memory only. It is lost when you reload the folder "
				"or close the emulator.").arg(root).arg(names);
		return fold_failed(root, names, what, !vfat_detached(vf[i]));
	}
	return QString();
}

void fold_release(Computer* comp) {
	vFat* vf[5];
	fold_volumes(comp, vf);
	for (int i = 0; i < 5; i++)
		vfat_release(vf[i]);
}

void fold_read_only(Computer* comp, const char* why) {
	vFat* vf[5];
	fold_volumes(comp, vf);
	for (int i = 0; i < 5; i++) {
		if (!vf[i] || vf[i]->home) continue;	// a program's card writes beside the program, as it was asked to
		if (vfs_own(QString::fromUtf8(vf[i]->root ? vf[i]->root : "")))
			vfat_release(vf[i]);	// never on hold today; were it, a No must not leave it asking
		else
			vfat_read_only(vf[i], why);
	}
}

// What the guest wrote to the volume going goes to its folder before the folder is read
// again: the machine is held for it, so the quiet spell that would carry it never comes.
void sdc_mount(SDCard* sdc, const QString& path) {
	if (!sdc) return;
	if (launch.sdc == sdc) launch.sdc = NULL;
	vfat_leave(sdc->vfat);
	if (path.isEmpty()) {
		sdcSetImage(sdc, "");
	} else if (QFileInfo(path).isDir()) {
		bool own = vfs_own(path);
		vFat* vf = vfat_scan(path, own || conf.fold.rw);
		if (vf && own) vf->hold = 0;
		sdcSetFolder(sdc, path.toLocal8Bit().constData(), vf);
	} else {
		sdcSetImage(sdc, path.toLocal8Bit().constData());
	}
}

// A folder of thousands of entries takes seconds to read: not for a machine that has no
// slot for it, nor for a card that is about to be taken out again
void sdc_mount_later(SDCard* sdc, const QString& path) {
	if (!sdc) return;
	if (launch.sdc == sdc) launch.sdc = NULL;
	if (!QFileInfo(path).isDir()) {
		sdc_mount(sdc, path);
		return;
	}
	vfat_leave(sdc->vfat);
	sdcSetUnread(sdc, path.toLocal8Bit().constData());
}

static void sdc_mount_again(SDCard* sdc) {
	if (sdc_launch_in(sdc)) {		// a program's card is made again, not read as a plain folder
		QString only = launch.only;
		if (sdc_mount_launch(sdc, launch.base, launch.sub, launch.name, launch.cut ? &only : NULL, NULL, nullptr, launch.baseFirst)) return;
		// reads as no card, still the program's: the user's stays aside, and the next read tries again
		xlog(XLG_DISK, XLL_WARN, "next: the program's card could not be made again");
		sdcSetUnread(sdc, launch.base.toLocal8Bit().constData());
		return;
	}
	QString path = QString::fromLocal8Bit(sdc->image);	// own the path: mounting frees it
	const bool kept = sdc->vfat && (sdc->vfat->frozen == vfatWhyNetplay) && np_sync_on();
	sdc_mount(sdc, path);
	if (kept && sdc->vfat) {		// read-only as it was
		sdc->vfat->hold = 0;
		sdc->vfat->frozen = vfatWhyNetplay;
	}
}

void sdc_remount(SDCard* sdc) {
	if (!sdc || !sdc->image || sdc->mem) return;		// a card in memory has nothing to read again
	const int held = sdc->vfat ? sdc->vfat->guestsHold : 0;
	const int lock = sdc->lock;		// the same card: its switch as it was
	sdc_mount_again(sdc);
	sdcSetLock(sdc, lock);
	if (sdc->vfat) sdc->vfat->guestsHold = held;
}

bool sdc_mount_over(SDCard* sdc, const QString& sub, const QString& subName, const QString* only, int* entries) {
	if (!sdc || !sdc->image || !sdc->vfat) return false;
	QString path = QString::fromLocal8Bit(sdc->image);
	vfat_leave(sdc->vfat);
	vFat* vf = vfat_scan(path, sdc->vfat->writable, sub, subName, only);
	if (!vf) {
		vfat_stay(sdc->vfat);
		return false;
	}
	if (entries) *entries = vfat_pin_entries(vf, vfat_pin_node(vf, subName.toUtf8().constData()));
	vf->hold = sdc->vfat->hold;		// read again, not mounted anew: asked or not, as it was
	vf->frozen = sdc->vfat->frozen;		// and made read-only or not
	const int lock = sdc->lock;
	sdcSetFolder(sdc, path.toLocal8Bit().constData(), vf);
	sdcSetLock(sdc, lock);
	return true;
}

void ide_mount(IDE* ide, int dev, const QString& path) {
	if (!ide) return;
	vfat_leave((dev == IDE_MASTER) ? ide->master->vfat : ide->slave->vfat);
	if (path.isEmpty()) {
		ideSetImage(ide, dev, "");
	} else if (QFileInfo(path).isDir()) {
		ideSetFolder(ide, dev, path.toLocal8Bit().constData(), vfat_scan(path, conf.fold.rw));
	} else {
		ideSetImage(ide, dev, path.toLocal8Bit().constData());
	}
}

// The folder a volume serves changed on the host, the machine running: what the guest wrote
// goes to the folder first, then only what the folder changed goes into the volume
QString fold_refresh(vFat* vf, vfRefresh* r) {
	memset(r, 0x00, sizeof(vfRefresh));
	if (!vf || !vf->root) return QString();
	if (vf->home || (launch.sdc && (launch.sdc->vfat == vf)))
		return QString("A program's card is not refreshed. Open the program again.");
	vfat_flush(vf);
	int res = vfat_refresh_ready(vf);		// before the scan: a refused one reads nothing
	if (res == VFR_STUCK) {		// once more: a guest mid-save, or what the user has cleared since
		vfat_sync(vf, 1);
		res = vfat_refresh_ready(vf);
	}
	if (res == VFR_OK) {
		QString path = QString::fromUtf8(vf->root);
		bool cut = false;
		vFat* fresh = vfat_scan_in(path, vf->writable, QString(), QString(), NULL, 0, false, &cut);
		if (!fresh) return QString("The folder\n%0\ncannot be read.").arg(QDir::toNativeSeparators(path));
		if (cut) {
			vfat_free(fresh);
			return QString("The folder has more than %0 entries. Eject it and open it again.").arg(VFS_MAXNODES);
		}
		res = vfat_refresh(vf, fresh, VFS_MAXDEPTH, r);
		vfat_free(fresh);
		if (r->added || r->removed || r->changed) {
			x_media_writes++;	// rewind cannot go back past it
			// the Next's card reads otherwise all over: a netplay host hashes it afresh
			if (conf.zx && conf.zx->sdc && (conf.zx->sdc->vfat == vf)) sdc_new_gen(conf.zx->sdc);
		}
	}
	switch (res) {
		case VFR_OK:
			return QString();
		case VFR_WRITES:
			return QString("Some of what the machine wrote is not in the folder yet. A refresh would lose it.");
		case VFR_STUCK: {
			QString what = QString::fromUtf8(vfat_stuck(vf));
			return QString("Some of what the machine wrote could not be saved to the folder%0. Eject it and open it again.")
				.arg(what.isEmpty() ? QString() : QString(" (%0)").arg(what));
		}
		case VFR_DETACHED:
			return QString("The folder is no longer written to. Eject it and open it again.");
		case VFR_FULL:
			return QString("The folder's changes do not fit on the disk. Eject it and open it again.");
		case VFR_PART:
			return QString("%0 of the folder's changes could not be put on the disk. Eject it and open it again "
				"to see them all.").arg(r->left);
	}
	return QString("There is no memory left to refresh the folder.");
}

QString sdc_refresh(SDCard* sdc, vfRefresh* r) {
	return fold_refresh(sdc ? sdc->vfat : NULL, r);
}

QString ide_refresh(IDE* ide, int dev, vfRefresh* r) {
	return fold_refresh(ide ? ((dev == IDE_MASTER) ? ide->master->vfat : ide->slave->vfat) : NULL, r);
}

// a folder is read only with an IDE interface set (one out behind a divMMC counts)
void ide_mount_later(IDE* ide, int dev, const QString& path) {
	if (!ide) return;
	if ((ide->cfg != IDE_NONE) || !QFileInfo(path).isDir()) {
		ide_mount(ide, dev, path);
		return;
	}
	vfat_leave((dev == IDE_MASTER) ? ide->master->vfat : ide->slave->vfat);
	ideSetUnread(ide, dev, path.toLocal8Bit().constData());
}

// an interface just set: a folder kept unread is read now
void ide_read_pending(IDE* ide) {
	if (!ide || (ide->cfg == IDE_NONE)) return;
	if (ide_unread(ide, IDE_MASTER)) ide_mount(ide, IDE_MASTER, QString::fromLocal8Bit(ide->master->image));
	if (ide_unread(ide, IDE_SLAVE)) ide_mount(ide, IDE_SLAVE, QString::fromLocal8Bit(ide->slave->image));
}

void ide_remount(IDE* ide) {
	if (!ide) return;
	QString mpath = ide->master->image ? QString::fromLocal8Bit(ide->master->image) : QString();
	QString spath = ide->slave->image ? QString::fromLocal8Bit(ide->slave->image) : QString();
	if (!mpath.isEmpty()) ide_mount_later(ide, IDE_MASTER, mpath);
	if (!spath.isEmpty()) ide_mount_later(ide, IDE_SLAVE, spath);
}
