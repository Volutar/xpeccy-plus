#include "watches.h"
#include "saves.h"
#include "xcore.h"
#include "xexpr.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>

#include <atomic>

static const char* const cornerNames[WCR_COUNT] = {"left-top", "right-top", "left-bottom", "right-bottom"};

// what the file still has to give it
enum {WRD_NONE = 0, WRD_ALL, WRD_PLACE};	// WRD_ALL: its watches too, they go before those here

// a game's watches
struct xWatchSet {
	QString hash;			// its image's; empty: the list for no image
	QStringList was;		// the hashes of the builds before
	QString from;			// the hash its record in the file has: that one is written over
	QStringList paths;		// where that was opened from, the last one last; the game's other sides first
	QString name;			// the file's, of a session's game never opened here
	QList<xWatch> watches;
	xWatchPlace place;
	QJsonObject seen;		// its watches and place as last read or written
	int unread = WRD_NONE;
	bool own = false;		// not the list for no image, lent to a game with none
	bool unsaved = false;
	bool check = false;		// from memory while the file could not be read: does it have this one
	bool opened = true;		// the last path is where it was opened from, not the side in now
};
#define PATHS_MAX 16
#define WAS_MAX 64

static xWatchSet cur;		// its watches change under emu_lock, watches_take() reads them
static QList<xWatchSet> owed;	// of the games before, not in the file yet or the file can't be read
static std::vector<xExpr> codes;	// the expressions compiled, a watch each; under emu_lock only
static unsigned codesLabels = 0;	// labels_gen() they were compiled at
static const cpuCore* codesCore = nullptr;
static std::atomic<unsigned> listGen{1};
static std::atomic<int> shownCnt{0};
static unsigned loads = 0;		// lists put in place of another
static QString seenPath;		// game_now() when it was last looked at
static QString seenHash;
static unsigned seenSerial = 0;

#define RETRY_MIN 1000
#define RETRY_MAX 60000
static bool told = false;		// in the log already
static QElapsedTimer tried;
static QByteArray damagedText;		// the file when it was damaged, and since when it is the same
static QElapsedTimer damagedAt;
static int retry = RETRY_MIN;		// ms till the file is tried again (watches_follow)

// ------------------------------------------------------------------ the file

static QString watches_path() {
	return QDir(QString::fromLocal8Bit(conf.path.confDir.c_str())).filePath("watches.json");
}

static void file_trouble(const char* what, const QString& why) {
	if (!told) xlog(XLG_FILE, XLL_WARN, "can't %s watches.json: %s", what, why.toLocal8Bit().constData());
	told = true;
}

static QJsonObject list_json(const xWatchSet& s) {
	QJsonArray arr;
	for (const xWatch& w : s.watches) {
		QJsonObject one;
		one.insert("type", watchTypes[w.type]);
		one.insert("expression", w.exp);
		if (!w.name.isEmpty()) one.insert("name", w.name);
		one.insert("size", watchSizes[w.size]);
		one.insert("format", watchFormats[w.format]);
		one.insert("shown", w.shown);
		arr.append(one);
	}
	QJsonObject obj;
	obj.insert("watches", arr);
	if (s.place.set) {
		obj.insert("corner", cornerNames[s.place.corner]);
		obj.insert("x", s.place.x);
		obj.insert("y", s.place.y);
	}
	return obj;
}

static QJsonObject set_json(const xWatchSet& s) {
	QJsonObject obj = list_json(s);
	obj.insert("hash", s.hash);
	if (!s.was.isEmpty()) obj.insert("was", QJsonArray::fromStringList(s.was));
	obj.insert("paths", QJsonArray::fromStringList(s.paths));
	return obj;
}

// the last of them, no more than most
static QStringList strings_read(const QJsonValue& val, int most) {
	const QJsonArray arr = val.toArray();
	QStringList res;
	for (int i = qMax(0, int(arr.size()) - most); i < arr.size(); i++) res.append(arr.at(i).toString());
	return res;
}

static xWatchSet set_read(const QJsonObject& obj) {
	xWatchSet s;
	s.hash = obj.value("hash").toString();
	s.from = s.hash;
	s.was = strings_read(obj.value("was"), WAS_MAX);
	s.paths = strings_read(obj.value("paths"), PATHS_MAX);
	for (const QJsonValue& v : obj.value("watches").toArray()) {
		if (s.watches.size() >= WATCH_MAX) break;
		const QJsonObject one = v.toObject();
		xWatch w;
		w.exp = one.value("expression").toString();
		w.name = one.value("name").toString();
		if (!watch_fit(&w)) continue;
		w.type = qMax(0, watch_word_id(watchTypes, one.value("type").toString()));
		w.size = qMax(0, watch_word_id(watchSizes, one.value("size").toString()));
		w.format = qMax(0, watch_word_id(watchFormats, one.value("format").toString()));
		w.shown = one.value("shown").toBool();
		s.watches.append(w);
	}
	if (obj.contains("corner")) {
		s.place.set = true;
		s.place.corner = qMax(0, watch_word_id(cornerNames, obj.value("corner").toString()));
		s.place.x = obj.value("x").toDouble();
		s.place.y = obj.value("y").toDouble();
	}
	s.seen = list_json(s);
	return s;
}

// FR_DAMAGED: read, and no list of watches in it: a slip of the hand, or half of it written yet
enum {FR_FAILED = 0, FR_READ, FR_DAMAGED};

// Read anew each time: another copy of the program may have changed it
static int file_load(QList<xWatchSet>* to, QByteArray* text) {
	QFile file(watches_path());
	if (!file.exists()) return FR_READ;
	if (file.open(QFile::ReadOnly)) *text = file.readAll();
	if (file.error() != QFile::NoError) {
		file_trouble("read", file.errorString());
		return FR_FAILED;
	}
	QJsonParseError err;
	const QJsonValue lists = QJsonDocument::fromJson(*text, &err).object().value("lists");
	if (!lists.isArray()) {
		file_trouble("read", (err.error == QJsonParseError::NoError) ? QString("no lists in it")
			: QString("%1 at byte %2").arg(err.errorString()).arg(err.offset));
		if (!damagedAt.isValid() || (*text != damagedText)) damagedAt.start();
		damagedText = *text;
		return FR_DAMAGED;
	}
	damagedAt.invalidate();
	for (const QJsonValue& v : lists.toArray()) to->append(set_read(v.toObject()));
	return FR_READ;
}

// false: it is there and can't be read now
static bool file_read(QList<xWatchSet>* to) {
	QByteArray text;
	return file_load(to, &text) == FR_READ;
}

// a damaged one stays beside the new, and so do those before it
static bool file_aside() {
	const QString bad = watches_path() + ".bad";
	QString to = bad;
	for (int i = 2; QFileInfo::exists(to); i++) to = bad + QString::number(i);
	QFile file(watches_path());
	if (!file.rename(to)) {
		file_trouble("rename", file.errorString());
		return false;
	}
	xlog(XLG_FILE, XLL_WARN, "watches.json is damaged, kept as %s", QFileInfo(to).fileName().toLocal8Bit().constData());
	return true;
}

// one file: by the text first, the disk is asked only about the same name (a share that is
// off keeps it waiting)
static bool path_same(const QString& a, const QString& b) {
	const QString ca = QDir::cleanPath(QDir::fromNativeSeparators(a));
	const QString cb = QDir::cleanPath(QDir::fromNativeSeparators(b));
	if (ca == cb) return true;
	if (QFileInfo(ca).fileName().compare(QFileInfo(cb).fileName(), Qt::CaseInsensitive) != 0) return false;
	return same_image(a, b);
}

static bool path_known(const QStringList& paths, const QString& path) {
	for (const QString& one : paths)
		if (path_same(one, path)) return true;
	return false;
}

// How surely a kept list is the one looked for. By the bytes first: a program built again has
// others, and is known by its path
enum {SM_HASH = 0, SM_PATH, SM_SIDE, SM_COUNT};

static bool set_match(const xWatchSet& kept, const xWatchSet& s, int how) {
	if (how == SM_HASH) return kept.hash == s.hash;
	if (kept.hash.isEmpty() || s.hash.isEmpty() || s.paths.isEmpty() || kept.paths.isEmpty()) return false;
	if (how == SM_PATH) return path_same(kept.paths.last(), s.paths.last());
	return path_known(kept.paths, s.paths.last());
}

static int set_find(const QList<xWatchSet>& sets, const xWatchSet& s, int* how = nullptr) {
	for (int m = 0; m < SM_COUNT; m++) {
		if (how) *how = m;
		for (int i = 0; i < sets.size(); i++)
			if (set_match(sets.at(i), s, m)) return i;
	}
	return -1;
}

static int hash_find(const QList<xWatchSet>& sets, const QString& hash) {
	for (int i = 0; i < sets.size(); i++)
		if (sets.at(i).hash == hash) return i;
	return -1;
}

static void set_rehash(xWatchSet* s, const QString& hash) {
	if (s->hash == hash) return;
	s->was.removeAll(hash);
	s->was.append(s->hash);
	while (s->was.size() > WAS_MAX) s->was.removeFirst();
	s->hash = hash;
}

// true: the paths are others now. opened: from here now, not the next side put in
static bool path_add(xWatchSet* s, const QString& path, bool opened = true) {
	const bool known = path_known(s->paths, path);
	if (known && (!opened || path_same(s->paths.last(), path))) return false;
	for (int i = s->paths.size() - 1; known && (i >= 0); i--)
		if (path_same(s->paths.at(i), path)) s->paths.removeAt(i);
	while (s->paths.size() >= PATHS_MAX) s->paths.removeFirst();
	if (opened) s->paths.append(QDir::fromNativeSeparators(path));
	else s->paths.prepend(QDir::fromNativeSeparators(path));
	return true;
}

// What the file has for it; a game with no list has the one for no image, and that is saved
// as the game's at its first change
static void set_take(xWatchSet* s, const QList<xWatchSet>& file, const QList<xWatchSet>& waiting) {
	xWatchSet got;
	const int at = set_find(file, *s);
	if (at >= 0) {
		got = file.at(at);
		s->own = true;
		const QStringList here = s->paths;
		s->paths = got.paths;
		const QString hash = s->hash;
		s->hash = got.hash;
		s->was = got.was;
		s->from = got.from;
		s->seen = got.seen;
		if (hash != got.hash) s->unsaved = true;	// the next build has neither the old bytes nor, moved, the path
		set_rehash(s, hash);
		for (const QString& one : here)
			if (path_add(s, one, s->opened)) s->unsaved = true;
	} else if (!s->hash.isEmpty()) {
		const int late = hash_find(waiting, QString());
		const int lent = hash_find(file, QString());
		if (late >= 0) got = waiting.at(late);
		else if (lent >= 0) got = file.at(lent);
	}
	if (s->unread != WRD_PLACE) s->watches = (got.watches + s->watches).mid(0, WATCH_MAX);
	if (!s->place.set) s->place = got.place;
	s->unread = WRD_NONE;
}

// after a change of the list, still under the lock
static void list_changed() {
	int n = 0;
	for (const xWatch& w : watches_list())
		if (w.shown) n++;
	codes.clear();			// compiled when next read
	shownCnt = n;
	listGen++;
}

static void list_put(const xWatchSet& s) {
	EmuLock lock;
	cur = s;
	loads++;
	list_changed();
}

// kept only while the file could not be read: it has them
static void owed_drop(const QList<xWatchSet>& file) {
	for (int i = owed.size() - 1; i >= 0; i--)
		if (!owed.at(i).unsaved && (hash_find(file, owed.at(i).from) >= 0)) owed.removeAt(i);
}

// last: the program closes, there is no next try
static bool sync_try(bool last) {
	QLockFile lock(watches_path() + ".lock");
	lock.setStaleLockTime(10000);
	if (!lock.tryLock(last ? 1000 : 0) && (lock.error() == QLockFile::LockFailedError)) return false;	// another copy writes it
	QList<xWatchSet> file;
	QByteArray text;
	const int got = file_load(&file, &text);
	if (got == FR_FAILED) return false;
	const bool damaged = (got == FR_DAMAGED);
	if (damaged) {
		bool write = cur.unsaved;
		for (const xWatchSet& one : owed) write |= one.unsaved;
		// another program may be writing it: put aside when it stays the same for a while
		if (!write || (!last && !damagedAt.hasExpired(RETRY_MIN))) return false;
	} else {
		owed_drop(file);
	}
	bool change = false;
	auto put = [&](xWatchSet& one) {
		// another copy of the program may have written it by the new bytes already
		int at = hash_find(file, one.hash);
		if ((at < 0) && !one.from.isEmpty()) at = hash_find(file, one.from);
		bool theirs = false;
		if (at >= 0) {
			const QJsonObject now = file.at(at).seen;
			const QJsonObject mine = list_json(one);
			if ((now != one.seen) && (now != mine)) {		// changed there since
				theirs = (mine == one.seen);
				if (theirs) {
					one.watches = file.at(at).watches;
					one.place = file.at(at).place;
				} else {
					xlog(XLG_FILE, XLL_WARN, "watches.json: another copy of Xpeccy+ changed the same list, this one's is kept");
				}
			}
			file.replace(at, one);
		} else {
			at = file.size();
			file.append(one);
		}
		file[at].from = one.hash;
		file[at].seen = list_json(one);
		change = true;
		return theirs;
	};
	// copies: nothing was read out of a damaged file, so till the new one is written they stay unread
	QList<xWatchSet> waiting = owed;
	xWatchSet mine = cur;
	for (bool none : {true, false}) {		// the one for no image first: the others may take it
		for (xWatchSet& one : waiting) {
			if (one.hash.isEmpty() != none) continue;
			if (one.unread) set_take(&one, file, waiting);
			put(one);
		}
	}
	bool other = mine.unread;		// another list than the one shown
	if (mine.unread) set_take(&mine, file, waiting);
	if (mine.check && !damaged) {
		const int at = hash_find(file, mine.from);
		if (at < 0) {
			mine.unsaved = true;
		} else if (!mine.unsaved && (file.at(at).seen != mine.seen)) {		// changed there since
			mine.watches = file.at(at).watches;
			mine.place = file.at(at).place;
			mine.seen = file.at(at).seen;
			other = true;
		}
		mine.check = false;
	}
	if (!damaged) {
		owed = waiting;
		if (other) list_put(mine);
		cur.unsaved = mine.unsaved;
		cur.check = false;
		other = false;
	}
	const bool write = mine.unsaved || (damaged && mine.own);
	if (write && put(mine)) other = true;
	if (!change) return true;
	QJsonArray lists;
	for (const xWatchSet& one : file) lists.append(set_json(one));
	QJsonObject all;
	all.insert("lists", lists);
	QSaveFile out(watches_path());
	bool ok = out.open(QFile::WriteOnly) && (out.write(QJsonDocument(all).toJson()) >= 0)
		&& out.flush();		// commit() does not see it fail, and puts a cut file in place
	if (ok && damaged) {
		if (!file_aside()) return false;
		cur.unsaved |= cur.own;		// no file has them now, should the write fail
		for (xWatchSet& one : owed) one.unsaved = true;
	}
	ok = ok && out.commit();
	if (!ok) {
		file_trouble("write", out.errorString());
		return false;
	}
	owed.clear();
	if (other) list_put(mine);
	if (write) {
		cur.from = cur.hash;
		cur.seen = list_json(cur);
	}
	cur.unsaved = cur.check = false;
	told = false;
	damagedAt.invalidate();
	return true;
}

static bool file_owed() {
	return cur.unread || cur.unsaved || cur.check || !owed.isEmpty();
}

// the wait till the next try is counted from this one's end: a share that is off holds it
static void file_sync(bool last = false) {
	const bool due = !tried.isValid() || tried.hasExpired(retry);		// an edit in between makes it no longer
	if (sync_try(last)) retry = RETRY_MIN;
	else if (due) retry = qMin(retry * 2, RETRY_MAX);
	tried.start();
}

static void list_save() {
	cur.own = true;
	cur.unsaved = true;
	file_sync();
}

// ------------------------------------------------------------------ the list

// Another list in place of this one, which is written now or later. opened: the path is where
// the game was opened from, not the side in now
static void list_pick(const QString& hash, const QString& path, bool opened = true) {
	if (cur.unsaved || cur.check) file_sync();
	xWatchSet s;
	s.hash = hash;
	if (!path.isEmpty()) path_add(&s, path);
	QList<xWatchSet> file;
	const bool read = file_read(&file);
	if (read) owed_drop(file);
	s.opened = opened;
	if (read && opened && cur.own && !cur.unread && set_match(cur, s, SM_PATH)
		&& (hash_find(owed, hash) < 0) && (hash_find(file, hash) < 0)) {	// what ran, built again
		const int mine = hash_find(file, cur.hash);
		if (!cur.unsaved && (mine >= 0)) {		// another copy may have changed it
			const xWatchSet one = file.at(mine);
			list_put(one);
		}
		set_rehash(&cur, hash);
		list_save();
		return;
	}
	if (cur.unsaved || cur.check || (!read && cur.own && !cur.unread)) owed.append(cur);
	int howOwed, howFile;
	const int at = set_find(owed, s, &howOwed);
	const int kept = set_find(file, s, &howFile);
	// the file's may be the older state of the same one
	const bool better = (at >= 0) && (kept >= 0) && (howFile < howOwed) && (owed.at(at).from != file.at(kept).hash);
	if ((at >= 0) && !better && (read || (howOwed == SM_HASH))) {
		s = owed.takeAt(at);
		if (s.hash != hash) s.unsaved = true;
		set_rehash(&s, hash);
		if (!path.isEmpty() && path_add(&s, path, opened)) s.unsaved = true;
		s.check = !s.unsaved;
	} else if (read) {
		set_take(&s, file, owed);
	} else {
		s.unread = WRD_ALL;
	}
	list_put(s);
	if (cur.unsaved || cur.check) file_sync();
}

// the hash its list goes by now: the game may have been built again since
static QString hash_now(const QString& hash, const QList<xWatchSet>* got = nullptr) {
	if (hash.isEmpty() || (hash == cur.hash) || (hash_find(owed, hash) >= 0)) return hash;
	if (cur.unsaved && (cur.from == hash)) return cur.hash;		// the file has its older state
	for (const xWatchSet& one : owed)
		if (one.from == hash) return one.hash;
	QList<xWatchSet> file;
	if (got) file = *got;
	else file_read(&file);
	if (hash_find(file, hash) >= 0) return hash;
	if (cur.was.contains(hash)) return cur.hash;
	QString now;
	for (const xWatchSet& one : owed + file) {
		if (!one.was.contains(hash) || (one.hash == now)) continue;
		if (!now.isEmpty()) return hash;	// one build of two programs
		now = one.hash;
	}
	return now.isEmpty() ? hash : now;
}

void watches_init() {
	list_pick(QString(), QString());
}

void watches_close() {
	if (file_owed()) file_sync(true);
}

static void game_seen(const xGame& game) {
	seenPath = game.image;
	seenHash = game.hash;
	seenSerial = game.serial;
}

// A game only forgotten - a reset, its tape or disk out - keeps its list
void watches_follow() {
	if (file_owed() && (!tried.isValid() || tried.hasExpired(retry))) file_sync();
	const xGame game = game_now();
	if (game.image.isEmpty()) return;
	const bool opened = (game.serial != seenSerial) || (game.hash != seenHash);
	if (!opened && (game.image == seenPath)) return;
	game_seen(game);
	if (game.hash == cur.hash) {
		if (path_add(&cur, game.image, opened) && cur.own) list_save();
		return;
	}
	if (!opened) return;			// a session's list over it, and only its side is another
	list_pick(game.hash, game.image);
}

void watches_back(const QString& hash) {
	const xGame game = game_now();
	game_seen(game);
	const QString now = hash_now(hash);
	if (now != cur.hash) list_pick(now, (now == game.hash) ? game.image : QString(), false);
}

QString watches_game(QString* name) {
	if (name) *name = cur.paths.isEmpty() ? cur.name : QFileInfo(cur.paths.last()).fileName();
	return cur.hash;
}

bool watches_of(const QString& image) {
	return path_known(cur.paths, image);
}

const QList<xWatch>& watches_list() {
	return cur.watches;
}

void watches_add(const xWatch& w) {
	if (cur.watches.size() >= WATCH_MAX) return;
	{
		EmuLock lock;
		cur.watches.append(w);
		list_changed();
	}
	list_save();
}

void watches_set(int idx, const xWatch& w) {
	if ((idx < 0) || (idx >= cur.watches.size())) return;
	{
		EmuLock lock;
		cur.watches[idx] = w;
		list_changed();
	}
	list_save();
}

void watches_del(int idx) {
	if ((idx < 0) || (idx >= cur.watches.size())) return;
	{
		EmuLock lock;
		cur.watches.removeAt(idx);
		list_changed();
	}
	list_save();
}

// one of them, or in one that is an archive
static bool path_opened(const QStringList& images, const QString& path) {
	const QString in = QDir::cleanPath(QDir::fromNativeSeparators(path));
	for (const QString& one : images)
		if (in.startsWith(QDir::cleanPath(QDir::fromNativeSeparators(one)) + "/", Qt::CaseInsensitive)) return true;
	return path_known(images, path);
}

void watches_put(const QList<xWatch>& other, const QString& hash, const QString& name, const QStringList& images) {
	watches_follow();		// the image that came with them has the list
	const xGame game = game_now();
	// built again since: the session's own image has other bytes now
	QList<xWatchSet> file;
	bool its = hash.isEmpty() || (hash == game.hash);
	if (!its) {
		file_read(&file);
		its = (hash_find(file, hash) < 0) && (QFileInfo(game.image).fileName().compare(name, Qt::CaseInsensitive) == 0)
			&& path_opened(images, game.image);
	}
	const QString now = its ? hash : hash_now(hash, &file);
	if (its && !game.image.isEmpty()) {
		if (game.hash != cur.hash) list_pick(game.hash, game.image, false);
	} else if (!hash.isEmpty() && (now != cur.hash)) {
		list_pick(now, (now == game.hash) ? game.image : QString(), false);
		cur.name = name;
	}
	{
		EmuLock lock;
		cur.watches = other.mid(0, WATCH_MAX);
		if (cur.unread) cur.unread = WRD_PLACE;
		loads++;
		list_changed();
	}
	list_save();
}

xWatchPlace watches_place() {
	return cur.place;
}

void watches_place_set(const xWatchPlace& p) {
	cur.place = p;
	cur.place.set = true;
	list_save();
}

unsigned watches_gen() {
	return listGen;
}

unsigned watches_loads() {
	return loads;
}

int watches_shown() {
	return shownCnt;
}

// ------------------------------------------------------------------ the values

int watch_byte(Computer* comp, int type, int adr) {
	if (type == WUT_RAM) return comp->mem->ramData[adr & comp->mem->ramMask];
	if (type == WUT_ROM) return comp->mem->romData[adr & comp->mem->romMask];
	return comp_peek(comp, adr, MEM_VIEW_READ, NULL);
}

void watches_take(Computer* comp, xWatchVals* to) {
	to->gen = listGen;
	to->val.clear();
	if (!shownCnt) return;
	// a label or a register not known when it was compiled may be now
	if (((int)codes.size() != cur.watches.size()) || (codesLabels != labels_gen()) || (codesCore != comp->cpu->core)) {
		codesLabels = labels_gen();
		codesCore = comp->cpu->core;
		codes.clear();
		for (int i = 0; i < cur.watches.size(); i++)
			codes.push_back(xexpr_compile(cur.watches.at(i).exp.toLocal8Bit().constData()));
	}
	for (int i = 0; i < cur.watches.size(); i++) {
		const xWatch& w = cur.watches.at(i);
		if (!w.shown) continue;
		bool err = !xexpr_ok(codes[i]);
		const int adr = err ? 0 : (int)xexpr_eval(codes[i], comp, &err, 0, 0, w.type);
		xWatchVal val;
		val.ok = !err;
		const int cnt = err ? 0 : (w.size == WSZ_DUMP) ? WATCH_DUMP : (w.size == WSZ_WORD) ? 2 : 1;
		for (int n = 0; n < cnt; n++) val.byte[n] = watch_byte(comp, w.type, adr + n);
		to->val.push_back(val);
	}
}

static QString value_text(const xWatch& w, const xWatchVal& v) {
	if (!v.ok) return "??";
	if (w.size == WSZ_DUMP) {
		QStringList bytes;
		for (unsigned char b : v.byte) bytes << gethexbyte(b);
		return bytes.join(' ');
	}
	const bool word = (w.size == WSZ_WORD);
	const int val = v.byte[0] | (word ? (v.byte[1] << 8) : 0);
	switch (w.format) {
		case WFM_DEC: return QString::number(val);
		case WFM_SIGNED: return QString::number(word ? (int)(short)val : (int)(signed char)val);
	}
	return dbg_hex(val, word ? 4 : 2);
}

QList<xWatchLine> watches_lines(const xWatchVals& vals) {
	QList<xWatchLine> res;
	if (vals.gen != listGen) return res;
	size_t i = 0;
	for (const xWatch& w : watches_list()) {
		if (!w.shown || (i >= vals.val.size())) continue;
		res.append({w.name.isEmpty() ? w.exp : w.name, value_text(w, vals.val[i++])});
	}
	return res;
}
