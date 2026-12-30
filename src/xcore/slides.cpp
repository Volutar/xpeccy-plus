// The slide show's pictures (slides.h)

#include "slides.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <random>

#include "fileput.h"
#include "zxdb.h"

#define SLIDE_BAD	5	// files in a row that are no picture: something is wrong there
#define SLIDE_DRY	3
#define SLIDE_PAGES	20	// of an author's
#define SLIDE_HELD	20	// pictures in memory

static bool slide_read(const QByteArray& data, const std::string& name, xZxPic* pic) {
	return !data.isEmpty() && zxpic_read((const unsigned char*)data.constData(), (size_t)data.size(), name, pic);
}

static std::mt19937& slide_rand() {
	static std::mt19937 gen{std::random_device{}()};
	return gen;
}

QString slide_name(const zxartPic& pic) {
	QString res = QString::fromStdString(pic.title);
	if (!pic.authors.empty()) res += (res.isEmpty() ? "" : " - ") + QString::fromStdString(pic.authors);
	if (pic.year) res += QString(", %0").arg(pic.year);
	return res;
}

void xSlides::start(const zxartWant& what) {
	stop();
	want = what;
	on = waiting = more = true;
	work();
}

void xSlides::stop() {
	on = waiting = asking = more = offline = failed = false;
	asked = next = dry = bad = at = shown = 0;
	pics.clear();
	pool.clear();
	seen.clear();
	bytes.clear();
	order.clear();
}

void xSlides::go(int by) {
	if (!on) return;
	int to = at + by;
	if (to < 0) {
		if (more || pics.empty()) return;	// where it ends is not known yet
		to = (int)pics.size() - 1;
	}
	at = std::min(to, (int)pics.size());
	waiting = true;
	work();
}

void xSlides::stay() {
	if (!waits()) return;
	const auto it = std::find_if(pics.begin(), pics.end(), [this](const zxartPic& pic) {return pic.id == shown;});
	if (it == pics.end()) return;
	at = int(it - pics.begin());
	waiting = false;
}

// ------------------------------------------------------------------ the disk

// a folder a picture, by its number on the site
QString xSlides::place(const zxartPic& pic) const {
	const std::string local = zxdb_local(pic.path);
	return local.empty() ? QString() : folder + "/" + QString::fromStdString(local);
}

QByteArray xSlides::have(const zxartPic& pic) {
	const auto it = bytes.find(pic.id);
	if (it != bytes.end()) return it->second;
	const QString path = place(pic);
	if (path.isEmpty()) return QByteArray();
	QFile in(path);
	xZxPic got;
	if ((QFileInfo(path).size() > SLIDE_FILE_MAX) || !in.open(QFile::ReadOnly)) return QByteArray();
	const QByteArray data = in.readAll();
	return slide_read(data, pic.path, &got) ? data : QByteArray();
}

void xSlides::keep(int id, const QByteArray& data) {
	if (!bytes.count(id)) order.push_back(id);
	bytes[id] = data;
	if (order.size() <= SLIDE_HELD) return;
	bytes.erase(order.front());
	order.pop_front();
}

// ------------------------------------------------------------------ the queue

void xSlides::drop(int idx) {
	pics.erase(pics.begin() + idx);
	if (at > idx) at--;
}

void xSlides::work() {
	while (on && waiting) {
		if (at >= (int)pics.size()) {
			if (more) break;
			if (pics.empty()) {
				const QString why = offline ? gone : want.author ? "ZXArt has no such pictures by this author" : "ZXArt has no such pictures";
				stop();
				end(why);
				return;
			}
			at = 0;			// over again
		}
		const zxartPic pic = pics[at];
		const QByteArray data = have(pic);
		xZxPic got;
		if (slide_read(data, pic.path, &got)) {
			waiting = false;
			shown = pic.id;
			show(pic, got);
		} else if (offline) {
			drop(at);
		} else {
			break;
		}
	}
	if (!on || asking || offline) return;
	const int need = waiting ? at : at + 1;
	if (need >= (int)pics.size()) {
		if (!more) return;
		asking = true;
		asked = 0;
		ask(zxart_pics_url(want, next), true);
	} else if (have(pics[need]).isEmpty()) {
		asking = true;
		asked = pics[need].id;
		ask(zxart_url(pics[need].path), false);
	}
}

void xSlides::answer(bool ok, int http, const QByteArray& data, const QString& err) {
	if (!on || !asking) return;
	asking = false;
	if (ok) {
		if (asked) file(data);
		else page(data);
	} else if (asked && ((http == 200) || (http == 404) || (http == 410))) {
		file(QByteArray());		// this one alone
	} else if (asked && !failed && (http != 429) && (http != 503)) {
		failed = true;			// a chance failure; the next one in a row is not
		file(QByteArray());
	} else {
		leave(err);
	}
	work();
}

void xSlides::file(const QByteArray& data) {
	const auto it = std::find_if(pics.begin(), pics.end(), [this](const zxartPic& pic) {return pic.id == asked;});
	if (it == pics.end()) return;
	xZxPic got;
	if (slide_read(data, it->path, &got)) {
		bad = 0;
		failed = false;
		keep(asked, data);
		const QString path = place(*it);
		if (!path.isEmpty() && QDir().mkpath(QFileInfo(path).path())) file_put(path, data);
		return;
	}
	// a chr$ may be of any size, and most are larger than the screen
	const bool large = !data.left(4).compare("chr$", Qt::CaseInsensitive);
	drop(int(it - pics.begin()));
	if (!large && (++bad >= SLIDE_BAD)) leave("ZXArt sent something other than its pictures");
}

void xSlides::page(const QByteArray& data) {
	std::vector<zxartPic> got;
	std::string err;
	int rows = 0;
	const int total = zxart_pics(data.toStdString(), &got, &rows, &err);
	if (total < 0) {
		leave(QString::fromStdString(err));
		return;
	}
	const bool rand = !want.author && (want.order == ZXPO_RANDOM);
	std::vector<zxartPic>& to = want.author ? pool : pics;
	const size_t was = to.size();
	for (const zxartPic& pic : got)
		if (want.fits(pic) && seen.insert(pic.id).second) to.push_back(pic);
	if (rand) {			// each page is of all of them anew
		dry = (to.size() > was) ? 0 : dry + 1;
		more = (total > ZXART_PICS) && (dry < SLIDE_DRY);
		return;
	}
	next += ZXART_PICS;
	more = rows && (next < total) && (!want.author || (next < SLIDE_PAGES * ZXART_PICS));
	if (!want.author || more) return;
	if (want.order == ZXPO_RANDOM) std::shuffle(pool.begin(), pool.end(), slide_rand());
	else if (want.order == ZXPO_YEAR) std::stable_sort(pool.begin(), pool.end(), [](const zxartPic& a, const zxartPic& b) {return a.year < b.year;});
	pics.swap(pool);
}

// no more requests in this show: those of the queue that are here, then the rest of the disk's
void xSlides::leave(const QString& why) {
	offline = true;
	gone = why;
	more = false;
	pics.insert(pics.end(), pool.begin(), pool.end());
	pool.clear();
	for (int i = (int)pics.size() - 1; i >= 0; i--)
		if (have(pics[i]).isEmpty()) drop(i);
	std::set<int> there;
	for (const zxartPic& pic : pics) there.insert(pic.file);
	std::vector<zxartPic> kept;
	const QDir dir(folder + "/zxart/picture");
	for (const QString& num : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
		const int number = num.toInt();
		if ((number <= 0) || there.count(number)) continue;
		const QStringList names = QDir(dir.filePath(num)).entryList(QDir::Files);
		if (names.isEmpty()) continue;
		zxartPic pic = {};
		pic.file = number;
		pic.id = -number;		// its page is not known
		pic.border = -1;
		pic.title = QFileInfo(names.first()).completeBaseName().toStdString();
		pic.path = "/zxart/picture/" + num.toStdString() + "/" + names.first().toStdString();
		kept.push_back(pic);
	}
	std::shuffle(kept.begin(), kept.end(), slide_rand());
	pics.insert(pics.end(), kept.begin(), kept.end());
	if (pics.empty()) {
		stop();
		end(why);
		return;
	}
	lost(why);
}
