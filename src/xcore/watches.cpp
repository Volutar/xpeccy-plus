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

static const char* const typeNames[] = {"cpu", "ram", "rom"};		// WUT_*
static const char* const sizeNames[WSZ_COUNT] = {"byte", "word", "dump"};
static const char* const formatNames[WFM_COUNT] = {"hex", "decimal", "signed"};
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
	int unread = WRD_NONE;
	bool own = false;		// not the list for no image, lent to a game with none
	bool unsaved = false;
	bool opened = true;		// the last path is where it was opened from, not the side in now
};
#define PATHS_MAX 16
#define WAS_MAX 64

static xWatchSet cur;		// its watches change under emu_lock, watches_take() reads them
static QList<xWatchSet> owed;	// of the games before, not in the file yet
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
static int retry = RETRY_MIN;		// ms till the file is tried again (watches_follow)

// ------------------------------------------------------------------ the file

static QString watches_path() {
	return QDir(QString::fromLocal8Bit(conf.path.confDir.c_str())).filePath("watches.json");
}

static int name_id(const char* const* names, int cnt, const QString& name) {
	for (int i = 0; i < cnt; i++)
		if (name == QLatin1String(names[i])) return i;
	return 0;
}

static void file_trouble(const char* what, const QString& why) {
	if (!told) xlog(XLG_FILE, XLL_WARN, "can't %s watches.json: %s", what, why.toLocal8Bit().constData());
	told = true;
}

// Read anew each time: another copy of the program may have changed it. false: it is there
// and can't be read now, so it is not to be written over
static xWatchSet set_read(const QJsonObject&);
static bool file_read(QList<xWatchSet>* to) {
	QFile file(watches_path());
	if (!file.exists()) return true;
	if (!file.open(QFile::ReadOnly)) {
		file_trouble("read", file.errorString());
		return false;
	}
	const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
	const bool whole = (file.error() == QFile::NoError);
	if (!whole) file_trouble("read", file.errorString());
	file.close();
	if (!whole) return false;
	if (doc.isObject()) {
		for (const QJsonValue& v : doc.object().value("lists").toArray()) to->append(set_read(v.toObject()));
		return true;
	}
	// the next change writes the file anew: what makes no sense stays beside it
	const QString bad = watches_path() + ".bad";
	QFile::remove(bad);
	if (!file.rename(bad)) {
		file_trouble("rename", file.errorString());
		return false;
	}
	xlog(XLG_FILE, XLL_WARN, "watches.json is damaged, kept as watches.json.bad");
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

static xWatchSet set_read(const QJsonObject& obj) {
	xWatchSet s;
	s.hash = obj.value("hash").toString();
	s.from = s.hash;
	for (const QJsonValue& v : obj.value("was").toArray()) s.was.append(v.toString());
	for (const QJsonValue& v : obj.value("paths").toArray()) s.paths.append(v.toString());
	for (const QJsonValue& v : obj.value("watches").toArray()) {
		const QJsonObject one = v.toObject();
		xWatch w;
		w.exp = one.value("expression").toString();
		if (w.exp.isEmpty()) continue;
		w.type = name_id(typeNames, 3, one.value("type").toString());
		w.name = one.value("name").toString();
		w.size = name_id(sizeNames, WSZ_COUNT, one.value("size").toString());
		w.format = name_id(formatNames, WFM_COUNT, one.value("format").toString());
		w.shown = one.value("shown").toBool();
		s.watches.append(w);
	}
	if (obj.contains("corner")) {
		s.place.set = true;
		s.place.corner = name_id(cornerNames, WCR_COUNT, obj.value("corner").toString());
		s.place.x = obj.value("x").toDouble();
		s.place.y = obj.value("y").toDouble();
	}
	return s;
}

static QJsonObject set_json(const xWatchSet& s) {
	QJsonArray arr;
	for (const xWatch& w : s.watches) {
		QJsonObject one;
		one.insert("type", typeNames[w.type]);
		one.insert("expression", w.exp);
		if (!w.name.isEmpty()) one.insert("name", w.name);
		one.insert("size", sizeNames[w.size]);
		one.insert("format", formatNames[w.format]);
		one.insert("shown", w.shown);
		arr.append(one);
	}
	QJsonObject obj;
	obj.insert("hash", s.hash);
	if (!s.was.isEmpty()) obj.insert("was", QJsonArray::fromStringList(s.was));
	obj.insert("paths", QJsonArray::fromStringList(s.paths));
	obj.insert("watches", arr);
	if (s.place.set) {
		obj.insert("corner", cornerNames[s.place.corner]);
		obj.insert("x", s.place.x);
		obj.insert("y", s.place.y);
	}
	return obj;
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
static void set_take(xWatchSet* s, const QList<xWatchSet>& file) {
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
		if (hash != got.hash) s->unsaved = true;	// the next build has neither the old bytes nor, moved, the path
		set_rehash(s, hash);
		for (const QString& one : here)
			if (path_add(s, one, s->opened)) s->unsaved = true;
	} else if (!s->hash.isEmpty()) {
		const xWatchSet none;
		const int late = set_find(owed, none);
		const int lent = set_find(file, none);
		if (late >= 0) got = owed.at(late);
		else if (lent >= 0) got = file.at(lent);
	}
	if (s->unread != WRD_PLACE) s->watches = got.watches + s->watches;
	if (!s->place.set) s->place = got.place;
	s->unread = WRD_NONE;
}

// after a change of the list, still under the lock
static void list_changed() {
	int n = 0;
	for (const xWatch& w : cur.watches)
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

static bool sync_try(int wait) {
	QLockFile lock(watches_path() + ".lock");
	lock.setStaleLockTime(10000);
	if (!lock.tryLock(wait) && (lock.error() == QLockFile::LockFailedError)) return false;	// another copy writes it
	QList<xWatchSet> file;
	if (!file_read(&file)) return false;
	bool change = false;
	auto put = [&](const xWatchSet& one) {
		// another copy of the program may have written it by the new bytes already
		int at = hash_find(file, one.hash);
		if ((at < 0) && !one.from.isEmpty()) at = hash_find(file, one.from);
		if (at < 0) file.append(one);
		else file.replace(at, one);
		file[(at < 0) ? file.size() - 1 : at].from = one.hash;
		change = true;
	};
	for (bool none : {true, false}) {		// the one for no image first: the others may take it
		for (xWatchSet& one : owed) {
			if (one.hash.isEmpty() != none) continue;
			if (one.unread) set_take(&one, file);
			put(one);
		}
	}
	if (cur.unread) {
		xWatchSet one = cur;
		set_take(&one, file);
		list_put(one);
	}
	if (cur.unsaved) put(cur);
	if (!change) return true;
	QJsonArray lists;
	for (const xWatchSet& one : file) lists.append(set_json(one));
	QJsonObject all;
	all.insert("lists", lists);
	QSaveFile out(watches_path());
	if (!out.open(QFile::WriteOnly) || (out.write(QJsonDocument(all).toJson()) < 0) || !out.commit()) {
		file_trouble("write", out.errorString());
		return false;
	}
	owed.clear();
	if (cur.unsaved) cur.from = cur.hash;
	cur.unsaved = false;
	told = false;
	return true;
}

static bool file_owed() {
	return cur.unread || cur.unsaved || !owed.isEmpty();
}

// the wait till the next try is counted from this one's end: a share that is off holds it
static void file_sync(int wait = 0) {
	retry = sync_try(wait) ? RETRY_MIN : qMin(retry * 2, RETRY_MAX);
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
	if (cur.unsaved) file_sync();
	xWatchSet s;
	s.hash = hash;
	if (!path.isEmpty()) path_add(&s, path);
	QList<xWatchSet> file;
	const bool read = file_read(&file);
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
	if (cur.unsaved) owed.append(cur);
	int howOwed, howFile;
	const int at = set_find(owed, s, &howOwed);
	const int kept = set_find(file, s, &howFile);
	// the file's may be the older state of the same one
	const bool better = (at >= 0) && (kept >= 0) && (howFile < howOwed) && (owed.at(at).from != file.at(kept).hash);
	if ((at >= 0) && !better && (read || (howOwed == SM_HASH))) {
		s = owed.takeAt(at);
		set_rehash(&s, hash);
		if (!path.isEmpty()) path_add(&s, path, opened);
	} else if (read) {
		set_take(&s, file);
	} else {
		s.unread = WRD_ALL;
	}
	list_put(s);
	if (cur.unsaved) file_sync();
}

// the hash its list goes by now: the game may have been built again since
static QString hash_now(const QString& hash) {
	QList<xWatchSet> file;
	file_read(&file);
	if (hash.isEmpty() || (hash == cur.hash) || (hash_find(owed, hash) >= 0)) return hash;
	if (cur.unsaved && (cur.from == hash)) return cur.hash;		// the file has its older state
	for (const xWatchSet& one : owed)
		if (one.from == hash) return one.hash;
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
	if (file_owed()) file_sync(1000);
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
	file_read(&file);
	const bool its = hash.isEmpty() || ((hash_find(file, hash) < 0) && path_opened(images, game.image)
		&& (QFileInfo(game.image).fileName().compare(name, Qt::CaseInsensitive) == 0));
	const QString now = (hash == game.hash) ? hash : hash_now(hash);
	if (its && !game.image.isEmpty()) {
		if (game.hash != cur.hash) list_pick(game.hash, game.image, false);
	} else if (!hash.isEmpty() && (now != cur.hash)) {
		list_pick(now, (now == game.hash) ? game.image : QString(), false);
		cur.name = name;
	}
	{
		EmuLock lock;
		cur.watches = other;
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
	if (type == MEM_RAM) return comp->mem->ramData[adr & comp->mem->ramMask];
	if (type == MEM_ROM) return comp->mem->romData[adr & comp->mem->romMask];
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
	for (const xWatch& w : static_cast<const QList<xWatch>&>(cur.watches)) {
		if (!w.shown || (i >= vals.val.size())) continue;
		res.append({w.name.isEmpty() ? w.exp : w.name, value_text(w, vals.val[i++])});
	}
	return res;
}
