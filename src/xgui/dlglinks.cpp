#include "dlglinks.h"

#if defined(_WIN32) && defined(HAVE_QT_ENGINE)

#include <private/qabstractfileengine_p.h>
#include <private/qfsfileengine_p.h>

#include <QCoreApplication>
#include <QDir>
#include <QHash>
#include <QMutex>
#include <QSet>
#include <QThread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#define TS_NONE TS_NONE_		// ours is a sound chip setting
#include <shobjidl.h>
#include <shlobj.h>
#undef TS_NONE

#include "../xcore/pathlinks.h"
#include "../xcore/szxmount.h"

static QMutex dlkMutex;
static QStringList dlkShares;

// where a shortcut leads as it is written in it, the two ways it may say so: nothing is looked up
static bool dlk_targets(IShellLinkW* sl, IPersistFile* pf, const QString& path, QStringList* res) {
	if (FAILED(pf->Load(QDir::toNativeSeparators(path).toStdWString().c_str(), STGM_READ))) return false;
	for (DWORD how : {(DWORD)SLGP_RAWPATH, (DWORD)SLGP_UNCPRIORITY}) {
		wchar_t buf[2048] = {0};
		if (SUCCEEDED(sl->GetPath(buf, 2048, NULL, how)) && buf[0]) res->append(QString::fromWCharArray(buf));
	}
	return true;
}

// the names in a folder, by a pattern; stamp: ...with the time and size of each
static QStringList dlk_names(const QString& dir, const char* mask, QString* stamp = nullptr) {
	QStringList res;
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW(path_wide(dir + "/" + mask).c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return res;
	do {
		res.append(QString::fromWCharArray(fd.cFileName));
		if (stamp) *stamp += QString("%1|%2|%3|%4\n").arg(res.last()).arg(fd.ftLastWriteTime.dwHighDateTime).arg(fd.ftLastWriteTime.dwLowDateTime).arg(fd.nFileSizeLow);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return res;
}

// a share not among these, or a way that cannot be read
static bool dlk_away(const QString& path, const QStringList& known) {
	QString where;
	const int lead = szx_net_lead(path, &where);
	return (lead == PLK_BAD) || ((lead == PLK_NET) && !known.contains(szx_net_share(where)));
}

typedef QList<QPair<QString, QStringList>> dlkLinks;		// a shortcut's name, where it leads

// false: not all of them could be read
static bool dlk_read(const QString& dir, const QStringList& links, dlkLinks* res) {
	bool all = false;
	const HRESULT co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	IShellLinkW* sl = NULL;
	IPersistFile* pf = NULL;
	if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))
			&& SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf))) {
		all = true;
		for (const QString& name : links) {
			QStringList to;
			all &= dlk_targets(sl, pf, dir + "/" + name, &to);
			res->append(qMakePair(name, to));
		}
	}
	if (pf) pf->Release();
	if (sl) sl->Release();
	if (SUCCEEDED(co)) CoUninitialize();
	return all;
}

// The shortcuts of a folder to leave out. Asked for every folder in a listing: the pass by
// "*.lnk" costs a fifth of one by "*", and what they say is kept while none of them changes.
// Where that leads is followed each time: a disk or a link on the way may be another by now
static QSet<QString> dlk_strange(const QString& dir) {
	static QHash<QString, QPair<QString, dlkLinks>> kept;		// by folder: the stamp and what they say
	QSet<QString> res;
	QString stamp, where;
	const QStringList names = dlk_names(dir, "*.lnk", &stamp);
	if (names.isEmpty()) return res;
	const bool net = (szx_net_lead(dir, &where) == PLK_NET);
	stamp += where;
	QStringList known;
	dlkLinks links;
	{
		QMutexLocker lk(&dlkMutex);
		known = dlkShares;
		const auto have = kept.constFind(dir);
		if ((have != kept.constEnd()) && (have->first == stamp)) links = have->second;
	}
	if (links.isEmpty() && dlk_read(dir, names, &links)) {
		QMutexLocker lk(&dlkMutex);
		if (kept.size() > 500) kept.clear();
		kept.insert(dir, qMakePair(stamp, links));
	}
	if (net) known.append(szx_net_share(where));		// the folder's own
	for (const auto& one : links)
		for (const QString& to : one.second)
			if (dlk_away(to, known)) res.insert(one.first);
	return res;
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
typedef QDirListing::IteratorFlags dlkFlags;
typedef std::unique_ptr<QAbstractFileEngine> dlkMade;
#else
typedef QDir::Filters dlkFlags;
typedef QAbstractFileEngine* dlkMade;
#endif

class dlkIter : public QAbstractFileEngineIterator {
public:
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
	dlkIter(const QString& path, dlkFlags flags, const QStringList& masks, const QStringList& names)
		: QAbstractFileEngineIterator(path, flags, masks), list(names) {}
	bool advance() override {return ++pos < list.size();}
#else
	dlkIter(dlkFlags flags, const QStringList& masks, const QStringList& names)
		: QAbstractFileEngineIterator(flags, masks), list(names) {}
	bool hasNext() const override {return pos + 1 < list.size();}
	QString next() override {pos++; return currentFilePath();}
#endif
	QString currentFileName() const override {return ((pos >= 0) && (pos < list.size())) ? list.at(pos) : QString();}
private:
	QStringList list;
	int pos = -1;
};

// a folder listed without the shortcuts to leave out, which are looked for as it is listed
class dlkFolder : public QFSFileEngine {
public:
	dlkFolder(const QString& path) : QFSFileEngine(path), dir(path) {}
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
	using QFSFileEngine::beginEntryList;
	IteratorUniquePtr beginEntryList(const QString& path, dlkFlags flags, const QStringList& masks) override {
		return std::make_unique<dlkIter>(path, flags, masks, names());
	}
#else
	Iterator* beginEntryList(dlkFlags flags, const QStringList& masks) override {return new dlkIter(flags, masks, names());}
#endif
private:
	QString dir;
	QStringList names() const {
		const QSet<QString> out = dlk_strange(dir);
		QStringList res;
		for (const QString& name : dlk_names(dir, "*"))
			if (!out.contains(name)) res.append(name);
		return res;
	}
};

class dlkHandler : public QAbstractFileEngineHandler {
public:
	dlkMade create(const QString& path) const override {
		// the thread a dialog's list is read in, and no other look at a file
		QThread* thread = QThread::currentThread();
		if (!thread || !thread->inherits("QFileInfoGatherer")) return dlkMade();
		const DWORD attr = GetFileAttributesW(path_wide(path).c_str());
		if ((attr == INVALID_FILE_ATTRIBUTES) || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return dlkMade();
		// a folder that is a link to a computer not known: nothing in it is looked at till it is listed
		if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
			QMutexLocker lk(&dlkMutex);
			const QStringList known = dlkShares;
			lk.unlock();
			if (dlk_away(path, known)) return dlkMade(new dlkFolder(path));
		}
		return dlkMade(dlk_strange(path).isEmpty() ? nullptr : new dlkFolder(path));
	}
};

void dialog_filter_shortcuts() {
	const QStringList shares = szx_net_shares();
	{
		QMutexLocker lk(&dlkMutex);
		dlkShares = shares;
	}
	static dlkHandler* handler = nullptr;
	if (handler) return;
	handler = new dlkHandler;
	QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, []() {
		delete handler;			// Qt's own list of them goes before a static would
	});
}

#else

void dialog_filter_shortcuts() {}

#endif
