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

static QList<xWatch> list;		// changed under emu_lock, watches_take() reads it
static std::vector<xExpr> codes;	// the expressions compiled, a watch each; under emu_lock only
static unsigned codesLabels = 0;	// labels_gen() they were compiled at
static const cpuCore* codesCore = nullptr;
static xWatchPlace place;
static std::atomic<unsigned> listGen{1};
static std::atomic<int> shownCnt{0};
static unsigned loads = 0;		// lists taken from the file
// the image the list is for, both empty: none. The path is the one it was opened by: another
// side of the same game has the same hash
static QString ownHash;
static QString ownPath;
static QString seenHash;		// game_now() when it was last looked at
static QString seenPath;

// what the file does not have yet: tried again once a second (watches_follow)
static bool unread = false;		// it could not be read: its watches go before those here
static bool unsaved = false;
static bool told = false;		// in the log already
static QElapsedTimer tried;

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
static bool file_read(QJsonArray* to) {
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
		*to = doc.object().value("lists").toArray();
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

// By the bytes, then by the path: a program built again has other bytes. -1: none
static int file_find(const QJsonArray& lists, const QString& hash, const QString& path) {
	for (int i = 0; i < lists.size(); i++) {
		const QJsonObject obj = lists.at(i).toObject();
		if (obj.value("hash").toString() != hash) continue;
		if (!hash.isEmpty() || (path.isEmpty() && obj.value("path").toString().isEmpty())) return i;
	}
	if (path.isEmpty()) return -1;
	for (int i = 0; i < lists.size(); i++) {
		const QString p = lists.at(i).toObject().value("path").toString();
		if (!p.isEmpty() && path_same(p, path)) return i;
	}
	return -1;
}

// after a change of the list, still under the lock
static void list_changed() {
	int n = 0;
	for (const xWatch& w : list)
		if (w.shown) n++;
	codes.clear();			// compiled when next read
	shownCnt = n;
	listGen++;
}

// add: those here follow the file's, and the place here stays
static void list_load(const QJsonObject& obj, bool add) {
	QList<xWatch> got;
	xWatchPlace plc;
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
		got.append(w);
	}
	if (obj.contains("corner")) {
		plc.set = true;
		plc.corner = name_id(cornerNames, WCR_COUNT, obj.value("corner").toString());
		plc.x = obj.value("x").toDouble();
		plc.y = obj.value("y").toDouble();
	}
	EmuLock lock;
	list = add ? got + list : got;
	if (!add || !place.set) place = plc;
	loads++;
	list_changed();
}

// the image's list; one with none has the list made with no image in
static QJsonObject own_list(const QJsonArray& lists) {
	int at = file_find(lists, ownHash, ownPath);
	if ((at < 0) && !ownPath.isEmpty()) at = file_find(lists, QString(), QString());
	return (at < 0) ? QJsonObject() : lists.at(at).toObject();
}

// false: not now
static bool file_sync() {
	tried.start();
	QLockFile lock(watches_path() + ".lock");
	lock.setStaleLockTime(10000);
	if (!lock.tryLock(0) && (lock.error() == QLockFile::LockFailedError)) return false;	// another copy writes it
	QJsonArray lists;
	if (!file_read(&lists)) return false;
	if (unread) {
		list_load(own_list(lists), true);
		unread = false;
	}
	if (!unsaved) return true;
	QJsonArray arr;
	for (const xWatch& w : list) {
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
	obj.insert("hash", ownHash);
	obj.insert("path", QDir::fromNativeSeparators(ownPath));
	obj.insert("watches", arr);
	if (place.set) {
		obj.insert("corner", cornerNames[place.corner]);
		obj.insert("x", place.x);
		obj.insert("y", place.y);
	}
	const int at = file_find(lists, ownHash, ownPath);
	if (at < 0) lists.append(obj);
	else lists.replace(at, obj);

	QJsonObject all;
	all.insert("lists", lists);
	QSaveFile file(watches_path());
	if (!file.open(QFile::WriteOnly) || (file.write(QJsonDocument(all).toJson()) < 0) || !file.commit()) {
		file_trouble("write", file.errorString());
		return false;
	}
	unsaved = false;
	told = false;
	return true;
}

static void list_save() {
	unsaved = true;
	file_sync();
}

// ------------------------------------------------------------------ the list

// An image with no list of its own takes the one made with no image in; it is saved as
// the image's at its first change.
static void list_pick() {
	QJsonArray lists;
	unread = !file_read(&lists);
	unsaved = false;
	list_load(own_list(lists), false);
}

void watches_init() {
	list_pick();
}

// A game only forgotten - a reset, its tape or disk out - keeps its list
void watches_follow() {
	if ((unread || unsaved) && (!tried.isValid() || tried.hasExpired(1000))) file_sync();
	const xGame game = game_now();
	if (game.image.isEmpty() || ((game.image == seenPath) && (game.hash == seenHash))) return;
	seenPath = game.image;
	seenHash = game.hash;
	if (!ownPath.isEmpty()) {
		if (!game.hash.isEmpty() && (game.hash == ownHash)) return;
		if (path_same(game.image, ownPath)) {		// built again
			ownHash = game.hash;
			return;
		}
	}
	if (unsaved) file_sync();
	ownHash = game.hash;
	ownPath = game.image;
	list_pick();
}

const QList<xWatch>& watches_list() {
	return list;
}

void watches_add(const xWatch& w) {
	{
		EmuLock lock;
		list.append(w);
		list_changed();
	}
	list_save();
}

void watches_set(int idx, const xWatch& w) {
	if ((idx < 0) || (idx >= list.size())) return;
	{
		EmuLock lock;
		list[idx] = w;
		list_changed();
	}
	list_save();
}

void watches_del(int idx) {
	if ((idx < 0) || (idx >= list.size())) return;
	{
		EmuLock lock;
		list.removeAt(idx);
		list_changed();
	}
	list_save();
}

void watches_put(const QList<xWatch>& other) {
	watches_follow();		// the image that came with them has the list
	{
		EmuLock lock;
		list = other;
		loads++;
		list_changed();
	}
	list_save();
}

xWatchPlace watches_place() {
	return place;
}

void watches_place_set(const xWatchPlace& p) {
	place = p;
	place.set = true;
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
	if (((int)codes.size() != list.size()) || (codesLabels != labels_gen()) || (codesCore != comp->cpu->core)) {
		codesLabels = labels_gen();
		codesCore = comp->cpu->core;
		codes.clear();
		for (int i = 0; i < list.size(); i++)
			codes.push_back(xexpr_compile(list.at(i).exp.toLocal8Bit().constData()));
	}
	for (int i = 0; i < list.size(); i++) {
		const xWatch& w = list.at(i);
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
	for (const xWatch& w : static_cast<const QList<xWatch>&>(list)) {
		if (!w.shown || (i >= vals.val.size())) continue;
		res.append({w.name.isEmpty() ? w.exp : w.name, value_text(w, vals.val[i++])});
	}
	return res;
}
