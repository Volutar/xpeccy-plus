// The download of ZXArt's list (zxart.h)

#include "zxart.h"

#include <algorithm>
#include <chrono>
#include <thread>

#include <QDate>
#include <QDir>
#include <QFile>

#include "download.h"
#include "fileput.h"
#include "log.h"

#define FEED_TRIES	3	// of a page
#define FEED_FAR	365	// days asked for if the list has no day to count from
#define FEED_BACK	3	// days the news go back if a few did not come
#define FEED_SHOW	5	// the list so far is shown and kept every so many pages

// a path for the user
static std::string feed_name(const std::string& path) {
	return QDir::toNativeSeparators(QString::fromStdString(path)).toStdString();
}

zxartFeed::~zxartFeed() {
	halt = true;
	if (worker.joinable()) worker.join();
}

// false: it is there and cannot be opened
static bool feed_load(const std::string& path, zxdbList* list) {
	QFile file(QString::fromStdString(path));
	if (!file.exists()) return true;
	if (!file.open(QFile::ReadOnly)) return false;
	const QByteArray data = file.readAll();
	std::string bad;
	if (!list->load(data.constData(), (size_t)data.size(), &bad)) xlog(XLG_NET, XLL_WARN, "zxart: %s: %s", path.c_str(), bad.c_str());
	return true;
}

bool zxartFeed::read(zxdbList* list, std::string* err) const {
	zxdbList came;
	*list = zxdbList();
	if (!feed_load(file, list)) *err = "Cannot read " + feed_name(file);
	feed_load(first, &came);
	if (came.empty() || (!list->empty() && !zxart_is_part(*list) && (zxart_base(*list) >= zxart_base(came)))) return false;
	const bool had = !list->empty();
	*list = std::move(came);
	return had;
}

void zxartFeed::start(int what) {
	if (state().on) return;
	if (worker.joinable()) worker.join();
	halt = false;
	{
		std::lock_guard<std::mutex> grd(lock);
		st = xState();
		st.on = true;
		st.news = (what == NEWS);
	}
	worker = xStdThread(&zxartFeed::run, this, what);
}

void zxartFeed::stop() {
	halt = true;
}

zxartFeed::xState zxartFeed::state() const {
	std::lock_guard<std::mutex> grd(lock);
	return st;
}

std::unique_ptr<zxdbList> zxartFeed::take() {
	std::lock_guard<std::mutex> grd(lock);
	return std::move(fresh);
}

bool zxartFeed::nap(int ms) {
	for (; (ms > 0) && !halt; ms -= 50)
		std::this_thread::sleep_for(std::chrono::milliseconds(std::min(ms, 50)));
	return !halt;
}

// on the disk, and for the window
bool zxartFeed::publish(const zxartList& list, std::string* err) {
	const std::string text = list.text();
	std::unique_ptr<zxdbList> made(new zxdbList);
	std::string bad;
	if (!made->load(text.data(), text.size(), &bad)) return true;	// nothing in it yet
	const std::string pack = zxdb_pack(text);
	if (pack.empty() || !file_put(QString::fromStdString(file), QByteArray(pack.data(), (int)pack.size()))) {
		*err = "Cannot write " + feed_name(file);
		return false;
	}
	std::lock_guard<std::mutex> grd(lock);
	fresh = std::move(made);
	return true;
}

// an error for the user, empty for none or a stop
std::string zxartFeed::pages(zxartList* list, int what) {
	const bool news = (what == NEWS);
	const QDate today = QDate::currentDate();
	int days = 0, start = 0, made = 0, total = 0;
	bool ahead = false;
	if (news) {
		const QDate last = QDate::fromString(QString::fromStdString(list->date), Qt::ISODate);
		// a day to come: the clock was ahead, and when the list was made is not known
		const qint64 past = last.isValid() ? last.daysTo(today) : -1;
		days = 2 + (int)((past < 0) ? FEED_FAR : past);		// the site's day may be another
		ahead = (past < 0);
	}
	{
		std::lock_guard<std::mutex> grd(lock);
		st.news = news;
		st.demos = !news && (list->part == ZXART_DEMOS);
	}
	std::string err;
	while (!halt) {
		if (!news) start = list->start;
		const std::string url = zxart_page_url(list->part, start, days);
		int got = -1;
		for (int i = 0; (got < 0) && (i < FEED_TRIES); i++) {
			if (i && !nap(wait)) return std::string();
			std::string reply;
			err.clear();
			const int code = dl_request("GET", url, "", "", 60, &halt, &reply, &err, true);
			bytes += reply.size();
			if (halt) return std::string();
			if (code != 200) {
				if (code) err = "ZXArt answered with error " + std::to_string(code);
				if ((code == 429) || (code == 503)) return err;		// it asks to be left alone
				continue;
			}
			std::string json;
			if (!zxdb_unpack(reply, &json, ZXART_MAX)) err = "ZXArt's answer is damaged";
			else got = list->add(json, start, news, &err);
		}
		if (got < 0) return err;
		total = got;
		start += ZXART_PAGE;
		const bool end = (start >= total);
		if (!news) {
			list->start = end ? 0 : start;
			if (end) list->part++;
		}
		made++;
		{
			std::lock_guard<std::mutex> grd(lock);
			const bool next = end && !news && (list->part == ZXART_ALL);
			st.demos = !news && (list->part == ZXART_DEMOS);
			st.done = next ? 0 : std::min(start, total);
			st.total = next ? 0 : total;
		}
		if (end && (news || (list->part == ZXART_WHOLE))) {
			if (!news && (list->size() < total - total / 100)) {	// some pages came twice, or are of something else
				list->part = ZXART_ALL;
				list->start = 0;
				return "ZXArt sent only a part of the list";
			}
			if (news && (list->missed <= ZXART_LOST)) {		// with more, all of it is asked for again
				const std::string upto = today.addDays(list->missed ? -FEED_BACK : 0).toString(Qt::ISODate).toStdString();
				if (ahead || (upto > list->date)) list->date = upto;
			}
			return std::string();
		}
		if ((what == MORE) && ((made % FEED_SHOW) == 1) && !publish(*list, &err)) return err;
		nap(pause);
	}
	return std::string();
}

void zxartFeed::run(int what) {
	zxartList list;
	std::string err;
	if (what != AGAIN) {
		zxdbList was;
		read(&was, &err);	// an error: another program may hold it, and it is not to be written over
		list.load(was);
	}
	// the news of no list, or of a part, would take the place of the one on the screen
	if ((what == NEWS) && err.empty() && (list.part != ZXART_WHOLE)) err = "The list is no longer on the disk";
	if ((what == MORE) && (list.part == ZXART_WHOLE)) what = NEWS;
	if (!err.empty()) {
		std::lock_guard<std::mutex> grd(lock);
		st.on = false;
		st.error = err;
		return;
	}
	const std::string today = QDate::currentDate().toString(Qt::ISODate).toStdString();
	if (list.date.empty()) list.date = today;
	if (what == AGAIN) list.part = ZXART_ALL;	// nothing is shown before the end: no demos first
	if (what != MORE) {
		// not of a day to come, but with the clock behind, not older than the one that came either
		zxdbList came;
		feed_load(first, &came);
		const std::string most = came.empty() ? today : std::max(today, zxart_base(came));
		if ((what == AGAIN) || (list.base > most)) list.base = most;
	}
	const int had = list.size();
	xlog(XLG_NET, XLL_INFO, "zxart: the list, %s, from %d programs", (what == NEWS) ? "news" : (what == AGAIN) ? "anew" : "on", had);
	bytes = 0;
	const auto since = std::chrono::steady_clock::now();
	err = pages(&list, what);
	const int secs = (int)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - since).count();
	// a list made anew takes the old one's place only once it is whole; news come whole or not at all
	const bool stopped = halt;
	const bool whole = !stopped && err.empty();
	std::string bad;
	if (((what == MORE) || whole) && !publish(list, &bad) && err.empty()) err = bad;
	xlog(XLG_NET, err.empty() ? XLL_INFO : XLL_WARN, "zxart: %d programs, %d not sent, %d KB in %d s, %s", list.size(), list.missed, (int)(bytes >> 10), secs,
		stopped ? "stopped" : err.empty() ? "done" : err.c_str());
	std::lock_guard<std::mutex> grd(lock);
	st.on = false;
	st.stopped = stopped;
	st.error = err;
}
