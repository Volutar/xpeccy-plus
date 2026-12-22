#include "dlglinks.h"

#if defined(_WIN32) && defined(HAVE_QT_ENGINE)

#include <private/qabstractfileengine_p.h>
#include <private/qfsfileengine_p.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>
#include <QThread>

#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#define TS_NONE TS_NONE_		// ours is a sound chip setting
#include <shobjidl.h>
#include <shlobj.h>
#undef TS_NONE

#include "../libxpeccy/filetypes/szx.h"
#include "../xcore/pathlinks.h"
#include "../xcore/szxmount.h"

static QMutex dlkMutex;
static QStringList dlkShares;

#define DLK_MAX	0x100000	// bytes of a shortcut that is read: they have a few thousand

struct dlkLink {
	QString name;
	bool read;		// settled while the file does not change; else tried again at the next listing
	QStringList to;		// each name in it that a look at it may go to; none: no way to tell
};
typedef QList<dlkLink> dlkLinks;

// The ways from one folder's listing. What they need is found at its first link or shortcut
struct dlkWays {
	QString dir;
	QString where;		// the last network name on the way to the folder; a local one: the folder
	QStringList known;	// the shares to go through: the user's and those on the way to the folder
	PathLinks seen;
	bool ready = false;

	void start() {
		if (ready) return;
		ready = true;
		{
			QMutexLocker lk(&dlkMutex);
			known = dlkShares;
		}
		path_leads(dir, &where, [this](const QString& name) {
			known.append(szx_net_share(name));
			return true;
		}, &seen);
	}
	// to a share not known, or by a way that cannot be read; a shortcut's or a link's alike
	bool away(const QString& path) {
		start();
		QString to;
		return path_leads(path, &to, [this](const QString& name) {return known.contains(szx_net_share(name));}, &seen) != PLK_HERE;
	}
	bool away(const QStringList& list) {
		for (const QString& path : list)
			if (away(path)) return true;
		return false;
	}
};

// A name out of a shortcut as whole ones: a relative one is taken from each of the folders.
// False: it cannot be told where it leads
static bool dlk_whole(QString to, const QStringList& from, QStringList* res) {
	static const QRegularExpression whole("^(//[?.]/|/\\?\\?/)?([a-z]:/)?", QRegularExpression::CaseInsensitiveOption);
	to = path_slashes(to);
	if (to.contains('"')) return false;			// no name has one
	const int root = whole.match(to).capturedLength();
	if (to.indexOf(':', root) >= 0) return false;		// a URL, a shell name ("::{...}"), "C:name"
	if (szx_shortcut(to)) return false;			// another shortcut, not read further
	if (root || to.startsWith("//")) {
		res->append(to);
		return true;
	}
	if (to.startsWith('/')) return false;			// from the root of a drive it does not name
	for (const QString& dir : from) res->append(dir + "/" + to);
	return true;
}

// ...as it is written and with its %variables% filled in. A ",0" after an icon stays: the shell takes
// it for a part of the name too
static bool dlk_add(QString to, const QStringList& from, QStringList* res) {
	static const QRegularExpression lead("^[\\s@]+");		// a resource's name
	const int end = to.indexOf(QChar(0));
	if (end >= 0) to.truncate(end);
	to.remove(lead);
	if (to.isEmpty()) return true;
	if (!dlk_whole(to, from, res)) return false;
	if (!to.contains('%')) return true;
	const std::wstring src = to.toStdWString();
	std::vector<wchar_t> buf(ExpandEnvironmentStringsW(src.c_str(), NULL, 0) + 1);
	const DWORD len = ExpandEnvironmentStringsW(src.c_str(), buf.data(), (DWORD)buf.size());
	return len && (len <= buf.size()) && dlk_whole(QString::fromWCharArray(buf.data()), from, res);
}

// The names written in the file as text, by [MS-SHLLINK], found before the shell is given any of
// it: the ID list and the link info are passed over, the shell tells them in dlk_target().
// False: not a shortcut, a broken one, or a name in it that cannot be judged
static bool dlk_parts(const QByteArray& raw, const QString& dir, QStringList* res) {
	const unsigned char* p = (const unsigned char*)raw.constData();
	const unsigned size = raw.size();
	QStringList from(dir);			// a relative name's: the shortcut's folder, then its working one too
	unsigned pos = 0x4c;
	if ((size < pos) || (rd_dword(p) != pos)) return false;
	const unsigned flags = rd_dword(p + 0x14);
	if (flags & 1) {			// the ID list
		if (size - pos < 2) return false;
		pos += 2 + rd_word(p + pos);
	}
	if (flags & 2) {			// the link info
		if ((pos > size) || (size - pos < 4) || (rd_dword(p + pos) > size - pos)) return false;
		pos += rd_dword(p + pos);
	}
	for (unsigned bit = 4; bit <= 0x40; bit <<= 1) {		// name, path, working folder, arguments, icon
		if (!(flags & bit)) continue;
		if ((pos > size) || (size - pos < 2)) return false;
		const unsigned len = rd_word(p + pos), bytes = (flags & 0x80) ? len * 2 : len;
		pos += 2;
		if (size - pos < bytes) return false;
		const QByteArray str = raw.mid(pos, bytes);
		const QString txt = (flags & 0x80) ? QString((const QChar*)str.constData(), len) : QString::fromLocal8Bit(str);
		pos += bytes;
		if (((bit == 8) || (bit == 0x40)) && !dlk_add(txt, from, res)) return false;
		if (bit == 0x10) {
			QStringList work;
			if (!dlk_add(txt, from, &work)) return false;
			*res += work;
			from += work;
		}
	}
	while ((pos < size) && (size - pos >= 4)) {
		const unsigned len = rd_dword(p + pos);
		if (len < 4) break;
		if (len > size - pos) return false;
		const unsigned sig = (len >= 0x314) ? rd_dword(p + pos + 4) : 0;
		if ((sig == 0xa0000001) || (sig == 0xa0000007)) {		// the target, the icon
			wchar_t txt[261] = {0};
			memcpy(txt, p + pos + 268, 520);
			if (!dlk_add(QString::fromLocal8Bit(raw.mid(pos + 8, 260)), from, res)) return false;
			if (!dlk_add(QString::fromWCharArray(txt), from, res)) return false;
		}
		pos += len;
	}
	return pos <= size;
}

// The target as the shell tells it from what is in memory; res empty: it does not say it.
// False: the shell could not be asked
static bool dlk_target(const QByteArray& raw, const QString& dir, QStringList* res) {
	IShellLinkW* sl = NULL;			// one per shortcut: nothing of the last one is left in it
	IPersistStream* ps = NULL;
	IStream* stm = NULL;
	const LARGE_INTEGER start = {};
	const bool asked = SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))
		&& SUCCEEDED(sl->QueryInterface(IID_IPersistStream, (void**)&ps)) && SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &stm))
		&& SUCCEEDED(stm->Write(raw.constData(), raw.size(), NULL)) && SUCCEEDED(stm->Seek(start, STREAM_SEEK_SET, NULL));
	const HRESULT load = asked ? ps->Load(stm) : E_FAIL;
	bool told = SUCCEEDED(load);
	int names = 0;
	for (DWORD how : {(DWORD)SLGP_RAWPATH, (DWORD)SLGP_UNCPRIORITY}) {
		wchar_t buf[2048] = {0};
		if (!told || FAILED(sl->GetPath(buf, 2048, NULL, how)) || !buf[0]) continue;
		names++;
		told = (wcslen(buf) < 2047) && dlk_add(QString::fromWCharArray(buf), QStringList(dir), res);
	}
	if (stm) stm->Release();
	if (ps) ps->Release();
	if (sl) sl->Release();
	if (!told || !names) res->clear();
	return asked && (load != E_OUTOFMEMORY);
}

// Read here, not by the shell: given a file's name, it looks at the path from the file's folder at
// once. It gets the bytes alone, and only when no name in them leads away
static void dlk_read(dlkWays* ways, dlkLink* one) {
	QFile file(ways->dir + "/" + one->name);
	if (!file.open(QIODevice::ReadOnly)) return;
	if (file.size() > DLK_MAX) {
		one->read = true;
		return;
	}
	const QByteArray raw = file.readAll();
	if (file.error() != QFileDevice::NoError) return;
	QStringList to;
	if (dlk_parts(raw, ways->dir, &to)) {
		to.removeDuplicates();
		if (ways->away(to)) return;		// the way may be another by the next listing
		if (!dlk_target(raw, ways->dir, &to)) return;
		to.removeDuplicates();
		one->to = to;
	}
	one->read = true;
}

// Where the shortcuts of a folder lead, kept while none of them changes (stamp). Only as they
// say it: a disk or a link on the way may be another by the next listing
static dlkLinks dlk_shortcuts(dlkWays* ways, const QStringList& names, const QString& stamp, bool keep) {
	static QHash<QString, QPair<QString, dlkLinks>> kept;		// by folder: the stamp and what they say
	dlkLinks links;
	if (keep) {
		QMutexLocker lk(&dlkMutex);
		const auto have = kept.constFind(ways->dir);
		if ((have != kept.constEnd()) && (have->first == stamp)) links = have->second;
	}
	bool news = links.isEmpty();
	if (news)
		for (const QString& name : names) links.append({name, false, QStringList()});
	bool began = false;
	HRESULT co = E_FAIL;
	for (dlkLink& one : links) {
		if (one.read) continue;
		if (!began) co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
		began = true;
		dlk_read(ways, &one);
		news |= one.read;
	}
	if (SUCCEEDED(co)) CoUninitialize();
	if (keep && news) {
		QMutexLocker lk(&dlkMutex);
		if (kept.size() > 500) kept.clear();
		kept.insert(ways->dir, qMakePair(stamp, links));
	}
	return links;
}

// The names in a folder but those to leave out (dlglinks.h). A link is judged before anything
// opens it: Qt, the shell and dlk_read() would all go through it
static QStringList dlk_names(const QString& dir) {
	QStringList res, shortcuts;
	QString stamp;
	dlkWays ways;
	ways.dir = dir;
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileExW(path_wide(dir + "/*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
	if (h == INVALID_HANDLE_VALUE) return res;
	bool keep = true;
	do {
		const QString name = QString::fromWCharArray(fd.cFileName);
		const bool folder = fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
		const bool link = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(fd.dwReserved0);
		const bool shortcut = name.endsWith(".lnk", Qt::CaseInsensitive);
		if (link && (shortcut || !folder) && ways.away(dir + "/" + name)) continue;
		res.append(name);
		if (!shortcut || folder) continue;
		shortcuts.append(name);
		stamp += QString("%1|%2|%3|%4\n").arg(name).arg(fd.ftLastWriteTime.dwHighDateTime).arg(fd.ftLastWriteTime.dwLowDateTime).arg(fd.nFileSizeLow);
		if (link) keep = false;		// its time is not that of the shortcut it leads to
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	if (shortcuts.isEmpty()) return res;
	ways.start();
	QSet<QString> out;
	for (const dlkLink& one : dlk_shortcuts(&ways, shortcuts, ways.where + "\n" + stamp, keep))
		if (!one.read || one.to.isEmpty() || ways.away(one.to)) out.insert(one.name);
	if (out.isEmpty()) return res;
	QStringList left;
	for (const QString& name : res)
		if (!out.contains(name)) left.append(name);
	return left;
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

// a folder listed without what is to be left out, looked for only as it is listed itself
class dlkFolder : public QFSFileEngine {
public:
	dlkFolder(const QString& path) : QFSFileEngine(path), dir(path) {}
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
	using QFSFileEngine::beginEntryList;
	IteratorUniquePtr beginEntryList(const QString& path, dlkFlags flags, const QStringList& masks) override {
		return std::make_unique<dlkIter>(path, flags, masks, dlk_names(dir));
	}
#else
	Iterator* beginEntryList(dlkFlags flags, const QStringList& masks) override {return new dlkIter(flags, masks, dlk_names(dir));}
#endif
private:
	QString dir;
};

class dlkHandler : public QAbstractFileEngineHandler {
public:
	dlkMade create(const QString& path) const override {
		// the thread a dialog's list is read in, and no other look at a file
		QThread* thread = QThread::currentThread();
		if (!thread || !thread->inherits("QFileInfoGatherer")) return dlkMade();
		const DWORD attr = GetFileAttributesW(path_wide(path).c_str());
		if ((attr == INVALID_FILE_ATTRIBUTES) || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return dlkMade();
		return dlkMade(new dlkFolder(path));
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
