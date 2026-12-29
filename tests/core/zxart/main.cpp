// ZXArt in the Online Library (src/xcore/zxart.cpp, zxartfeed.cpp): the site's answers read,
// bad ones too, the list made and kept, and its download, over a site made up here.
#include <QDate>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "../../../src/xcore/download.h"
#include "../../../src/xcore/zxart.h"

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

// ------------------------------------------------------------------ the site

static int siteTotal = 2500, siteDemos = 1200;
static int siteFail;		// so many requests from now on fail
static int siteCode = 500;	// ...with this, 0: no connection
static int siteStop;		// the feed is stopped at this request
static bool siteShort;		// a page has a row less than asked for
static int siteEmpty;		// pages from this one on have no rows
static int siteRows = 1000;	// in a page, whatever was asked for
static bool siteSame;		// every page is the first one
static int siteNews = 2, siteNewsRows = 2;	// counted, and sent
static int siteNewId = 9000;
static zxartFeed* siteFeed;
static std::vector<std::string> asked;

static std::string row(int id, const std::string& more = std::string()) {
	return "{\"id\":" + std::to_string(id) + ",\"title\":\"Prog " + std::to_string(id) + "\",\"year\":" + std::to_string(1985 + id % 40)
		+ ",\"rootCategoriesInfo\":[{\"id\":" + ((id <= siteDemos) ? "204819" : "92177") + "}]" + more + "}";
}

static std::string page(const std::string& rows, int total) {
	return "{\"totalAmount\":" + std::to_string(total) + ",\"responseStatus\":\"success\",\"responseData\":{\"zxProd\":[" + rows + "]}}";
}

bool dl_local_http(const std::string&) {return false;}

int dl_request(const std::string&, const std::string& url, const std::string&, const std::string&, int,
		const std::atomic<bool>* stop, std::string* reply, std::string* error, bool packed) {
	asked.push_back(url);
	reply->clear();
	error->clear();
	if (siteStop && ((int)asked.size() == siteStop)) siteFeed->stop();
	if (*stop) return 0;
	if (siteFail) {
		siteFail--;
		if (!siteCode) *error = "No connection to zxart.ee";
		return siteCode;
	}
	const int start = std::atoi(url.c_str() + url.find("start:") + 6);
	const bool demos = url.find("Category=204819") != std::string::npos;
	std::string rows;
	int total = demos ? siteDemos : siteTotal;
	if (url.find("AddedDays") != std::string::npos) {
		total = siteNews;
		for (int i = 0; i < siteNewsRows; i++) rows += (i ? "," : "") + row(i ? siteNewId + i : 1);
	} else {
		for (int i = siteSame ? 0 : start; (i < (siteSame ? 0 : start) + siteRows) && (i < total) && !(siteEmpty && ((int)asked.size() >= siteEmpty)); i++) {
			if (siteShort && (i == 7)) continue;
			rows += (rows.empty() ? "" : ",") + row(i + 1);
		}
	}
	*reply = page(rows, total);
	if (packed) *reply = zxdb_pack(*reply);
	return 200;
}


// ------------------------------------------------------------------ the answers

static int add(zxartList* list, const std::string& json, int from = 0, bool news = false) {
	std::string err;
	const int res = list->add(json, from, news, &err);
	return ((res < 0) == err.empty()) ? -2 : res;
}

static zxdbList shown(const zxartList& list) {
	zxdbList res;
	std::string err;
	const std::string text = list.text();
	res.load(text.data(), text.size(), &err);
	return res;
}

static bool load(zxartList* list, const std::string& data) {
	zxdbList was;
	std::string err;
	was.load(data.data(), data.size(), &err);
	return list->load(was);
}

static std::vector<int> found(const zxdbList& list, const char* text) {
	zxdbQuery query;
	query.text = text;
	std::vector<int> res;
	for (int idx : list.find(query)) res.push_back(list.at(idx).id);
	return res;
}

static void answers() {
	zxartList list;
	list.date = "2026-12-29";
	check("a page", add(&list, page(row(5, ",\"groupsInfo\":[{\"id\":1,\"title\":\"Techno|Lab\"}],\"publishersInfo\":[{\"title\":\"Techno|Lab\"},{\"title\":\"B\\tC\\nD\"}]")
		+ "," + row(6), 2)) == 2 && (list.size() == 2));
	const zxdbList one = shown(list);
	check("its names on one line", (one.size() == 2) && (one.at(0).publisher == "Techno/Lab, B C D"));
	check("rated first, first", found(one, "") == std::vector<int>({5, 6}));
	check("by group and year", found(one, "techno 1990") == std::vector<int>({5}));
	check("its type", one.genreName(one.at(0).genre) == "Demoscene");

	check("a row twice", (add(&list, page(row(5), 2), 1000) == 2) && (list.size() == 2));
	check("a page in place of the list", add(&list, "<html>Sorry</html>") == -1);
	check("cut", add(&list, page(row(7), 9).substr(0, 60)) == -1);
	check("empty", add(&list, "") == -1);
	check("an array", add(&list, "[1,2]") == -1);
	check("no total", add(&list, "{\"responseStatus\":\"success\"}") == -1);
	check("an endless total", add(&list, page("", 2000000000)) == -1);
	check("an error", add(&list, "{\"responseStatus\":\"fail\",\"totalAmount\":1}") == -1);
	check("wrong types", (add(&list, page("1,null,[],{\"id\":\"x\",\"title\":\"a\"},{\"id\":-4,\"title\":\"a\"},{\"id\":1e30,\"title\":\"a\"},{\"id\":8,\"title\":[]},"
		"{\"id\":9,\"title\":\"Odd\",\"year\":\"1990\",\"groupsInfo\":5,\"rootCategoriesInfo\":{\"id\":1}}", 9)) == 9) && (list.size() == 3));
	zxartList big;
	big.date = list.date;
	check("a long title", (add(&big, page("{\"id\":3,\"title\":\"" + std::string(10 << 20, 'a') + "\"}", 1)) == 1) && (shown(big).at(0).title.size() == 200));
	check("a title of many lines", (add(&big, page("{\"id\":4,\"title\":\"X\\nE\\t77\\tFake\"}", 1)) == 1) && (shown(big).size() == 2));

	zxartList again;
	list.part = ZXART_ALL;
	list.start = 3000;
	check("kept and read", load(&again, zxdb_pack(list.text())) && (again.text() == list.text()) && (again.part == ZXART_ALL) && (again.start == 3000));
	list.part = ZXART_WHOLE;
	check("a whole one", load(&again, list.text()) && (again.part == ZXART_WHOLE) && !zxart_is_part(shown(list)));
	const std::string pack = zxdb_pack(list.text());
	check("a list cut short", !load(&again, pack.substr(0, pack.size() / 2)) && !again.size());
	add(&list, page(row(6) + "," + row(10), 2), 0, true);
	check("news are last, the known in place", found(shown(list), "prog") == std::vector<int>({6, 5, 10}));
	list.missed = 0;
	check("news with nothing in them", (add(&list, page("", 5), 0, true) == -1) && !list.missed);
	check("news a few short", (add(&list, page(row(11), 5), 0, true) == 5) && (list.missed == 4));
	check("the days of the list and of its news", [&]() {
		list.base = "2026-12-01";
		return load(&again, zxdb_pack(list.text())) && (again.date == "2026-12-29") && (again.base == "2026-12-01") && (zxart_base(shown(again)) == "2026-12-01")
			&& (zxdb_date(again.text().data(), again.text().size()) == "2026-12-29") && !zxart_is_part(shown(again));
	}());
	check("half a page", add(&list, page(row(5), 500)) == -1);
}

static bool opens(const std::string& name) {
	const size_t dot = name.rfind('.');
	const std::string ext = (dot == std::string::npos) ? "" : name.substr(dot);
	return (ext == ".zip") || (ext == ".tap") || (ext == ".trd") || (ext == ".TRD") || (ext == ".$C");
}

static void files() {
	std::vector<zxdbFile> got;
	std::string err;
	auto rel = [](const std::string& body) {return "{\"releases\":[" + body + "]}";};
	check("releases", zxart_files(rel("{\"id\":1,\"title\":\"Shop\",\"fileName\":\"\",\"isDownloadable\":false,\"prodLegalStatus\":\"insales\"},"
		"{\"id\":514822,\"fileName\":\"un spoken#1.zip\",\"isDownloadable\":true,\"year\":2024,\"version\":\"1.1\",\"releaseType\":\"bugfix\",\"downloadUrl\":\"https://evil.example/x\","
		"\"screenshots\":[{\"id\":7,\"fileName\":\"a.gif\"},{\"id\":8,\"fileName\":\"b.SCR\"},{\"id\":9,\"fileName\":\"c.png\"},{\"id\":7,\"fileName\":\"a.gif\"}]}"), opens, &got, &err) && (got.size() == 5));
	if (got.size() != 5) return;
	check("what can be had first", got[0].denied.empty() && !got[1].denied.empty() && got[2].screen);
	check("its text", (got[0].release == "2024") && (got[0].note == "Bug fix, version 1.1"));
	check("our address, not the answer's", zxart_url(got[0].path) == "https://zxart.ee/releasefile/id:514822/un%20spoken%231.zip");
	check("the .scr of the screens", zxart_url(got[2].path) == "https://zxart.ee/screenshot/id:8/b.SCR");
	check("...first, each once", (got[3].path == "/zxart/screen/9/c.png") && (got[4].path == "/zxart/screen/7/a.gif") && got[4].screen);
	check("a gigascreen before a JPEG", zxart_files(rel("{\"id\":4,\"fileName\":\"a.tap\",\"isDownloadable\":true,\"screenshots\":[{\"id\":5,\"fileName\":\"a.jpg\"},{\"id\":6,\"fileName\":\"6.img\"}]}"), opens, &got, &err)
		&& (got.size() == 3) && (got[1].path == "/zxart/screen/6/6.img"));
	check("a JPEG if there is nothing else", zxart_files(rel("{\"id\":4,\"fileName\":\"a.tap\",\"isDownloadable\":true,\"screenshots\":[{\"id\":5,\"fileName\":\"a.JPG\"},{\"id\":6,\"fileName\":\"b.s81\"}]}"), opens, &got, &err)
		&& (got.size() == 2) && (got[1].path == "/zxart/screen/5/a.JPG"));
	check("names that climb", zxart_files(rel("{\"id\":2,\"fileName\":\"../../../x.zip\",\"isDownloadable\":true},{\"id\":3,\"fileName\":\"..\",\"isDownloadable\":true}"), opens, &got, &err)
		&& (got.size() == 2) && (zxdb_local(got[0].path) == "zxart/2/.._.._.._x.zip") && zxdb_local(got[1].path).empty());
	check("what opens first", zxart_files(rel("{\"id\":1,\"fileName\":\"a.pdf\",\"isDownloadable\":true},{\"id\":2,\"fileName\":\"b.zip\",\"isDownloadable\":true,\"formats\":[{\"format\":\"mp3\"}]},"
		"{\"id\":3,\"fileName\":\"c.TRD\",\"isDownloadable\":true,\"formats\":[{\"format\":\"trd\"}]},{\"id\":4,\"fileName\":\"d.$C\",\"isDownloadable\":true}"), opens, &got, &err) && (got.size() == 4)
		&& (got[0].path == "/zxart/3/c.TRD") && (got[1].path == "/zxart/4/d.$C") && (got[2].path == "/zxart/2/b.zip") && got[2].denied.empty() && !got[3].denied.empty());
	check("no releases", zxart_files(rel(""), opens, &got, &err) && got.empty());
	check("wrong types in releases", zxart_files(rel("5,{\"id\":[]},{\"id\":4,\"fileName\":{},\"isDownloadable\":true,\"screenshots\":\"x\"}"), opens, &got, &err) && got.empty());
	zxartAbout told;
	check("what is said of one", zxart_details("{\"h1\":\"256-byte intro \\\"Amiga\\\" by nik, made for Multi 2026\",\"generatedDescription\":\"<p>One &amp; <b>two</b><\\/p>\\n<p>Three<br>four<\\/p>\","
		"\"party\":{\"title\":\"Multi 2026\",\"place\":7,\"compoLabel\":\"Intro 256b\"},\"authors\":[{\"title\":\"nik\"},{\"title\":\"Ann\"}],\"tabs\":{\"hasDescription\":true}}", &told, &err)
		&& (told.text == "256-byte intro \"Amiga\" by nik, made for Multi 2026\nBy Ann\nMulti 2026, Intro 256b: place 7") && (told.story == "One & two\nThree\nfour") && told.more);
	check("...little of it", zxart_details("{\"h1\":\"Game\",\"party\":null,\"authors\":7,\"tabs\":[]}", &told, &err) && (told.whole() == "Game") && !told.more);
	check("...none", !zxart_details("{\"errorMessage\":\"x\"}", &told, &err) && !zxart_details("<p>", &told, &err) && !err.empty());
	std::string story;
	check("the authors' own words", zxart_story("{\"description\":\"a <b\\r\\nc\\r\\n\\r\\n d\",\"htmlDescription\":false}", &story, &err) && (story == "a <b c\nd"));
	check("...cut", zxart_story("{\"description\":\"" + std::string(500, 'a') + " " + std::string(5000, 'b') + "\"}", &story, &err) && (story == std::string(500, 'a') + "..."));
	auto html = [&err](const std::string& body) {
		std::string got;
		return zxart_story("{\"description\":\"" + body + "\",\"htmlDescription\":true}", &got, &err) ? got : "bad: " + err;
	};
	std::string word;
	for (int i = 0; i < 60; i++) word += "<p style='margin: 0cm 0cm 10pt; line-height: 115%'><span lang='EN-US' style='font-size: 12pt'>Word here.</span></p>";
	check("no piece of a tag", html(word).find('<') == std::string::npos);
	check("blocks, cells, a style", html("Intro<p>First<P>Second<ul><li>a<li>b</ul><table><tr><td>Code</td><td>nik</td></tr></table><style>p {x}</style>, 1 < 2")
		== "Intro\nFirst\nSecond\na\nb\nCode nik\n, 1 < 2");
	check("entities", html("&laquo;x&raquo; it&rsquo;s &#39;y&#x27; &#8212; &amp;lt; &#0; &#xd800; &what; a&b") == "\xc2\xab" "x\xc2\xbb it\xe2\x80\x99s 'y' \xe2\x80\x94 &lt; &#0; &#xd800; &what; a&b");
	std::string smile = "x";
	for (int i = 0; i < 400; i++) smile += "\xf0\x9f\x98\x80";
	check("no half of a character", html(smile).substr(html(smile).size() - 7) == "\xf0\x9f\x98\x80...");
	check("a name inside a word", zxart_details("{\"h1\":\"Annihilation by nik-o\",\"authors\":[{\"title\":\"Ann\"},{\"title\":\"nik-o\"}]}", &told, &err) && (told.text == "Annihilation by nik-o\nBy Ann"));
	check("no list of releases", !zxart_files("{\"releases\":7}", opens, &got, &err) && !zxart_files("<p>", opens, &got, &err) && !err.empty());
	check("bad paths", zxart_url("/zxart/12x/a").empty() && zxart_url("/zxart//a").empty() && zxart_url("/zxart/12").empty() && zxart_url("/pub/a").empty());
}

// ------------------------------------------------------------------ the download

static std::string run(zxartFeed* feed, int what) {
	asked.clear();
	siteFeed = feed;
	feed->start(what);
	for (int i = 0; feed->state().on && (i < 1000); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
	siteFail = siteStop = 0;
	return feed->state().on ? "it hangs" : feed->state().error;
}

static zxartList kept(const QString& path) {
	zxartList res;
	QFile file(path);
	if (file.open(QFile::ReadOnly)) load(&res, file.readAll().toStdString());
	return res;
}

static void feeds() {
	QTemporaryDir dir;
	const QString path = dir.path() + "/zxart.txt.gz";
	zxartFeed feed(path.toStdString(), std::string());
	feed.pause = feed.wait = 1;

	siteFail = 1000;
	siteCode = 0;
	check("no network", (run(&feed, zxartFeed::MORE) == "No connection to zxart.ee") && (asked.size() == 3) && !QFile::exists(path) && !feed.take());
	siteFail = 1000;
	siteCode = 503;
	check("a site that is busy is left alone", !run(&feed, zxartFeed::MORE).empty() && (asked.size() == 1));
	siteCode = 500;

	siteStop = 4;		// two pages of demos, one of all
	check("stopped", run(&feed, zxartFeed::MORE).empty() && (kept(path).part == ZXART_ALL) && (kept(path).start == 1000));
	check("...and shown", [&]() {auto list = feed.take(); return list && zxart_is_part(*list) && (list->size() == 1200);}());
	check("no news of a part", !run(&feed, zxartFeed::NEWS).empty() && asked.empty() && (kept(path).start == 1000));
	siteFail = 2;
	check("on from there, two errors on the way", run(&feed, zxartFeed::MORE).empty() && (asked.size() == 4)
		&& (asked[0].find("start:1000/") != std::string::npos) && (kept(path).size() == 2500) && (kept(path).part == ZXART_WHOLE));

	zxartList old = kept(path);
	old.date = "2026-01-01";
	const std::string text = zxdb_pack(old.text());
	QFile file(path);
	file.open(QFile::WriteOnly);
	file.write(text.data(), (qint64)text.size());
	file.close();
	check("what was added", run(&feed, zxartFeed::MORE).empty() && (asked.size() == 1) && (asked[0].find("AddedDays=") != std::string::npos)
		&& (kept(path).size() == 2501) && (kept(path).date > old.date));

	// a list of some other day than today
	auto keep = [&path](zxartList list, const std::string& date) {
		list.date = date;
		const std::string pack = zxdb_pack(list.text());
		QFile out(path);
		out.open(QFile::WriteOnly);
		out.write(pack.data(), (qint64)pack.size());
	};
	const std::string today = kept(path).date;
	keep(kept(path), "2026-01-01");
	siteNews = 6;
	siteNewId = 9100;
	check("news short: taken, and asked for again", run(&feed, zxartFeed::NEWS).empty() && (kept(path).size() == 2502) && (kept(path).date == "2026-01-01"));
	siteNewsRows = 0;
	check("news with no rows", !run(&feed, zxartFeed::NEWS).empty() && (asked.size() == 3) && (kept(path).date == "2026-01-01"));
	siteNews = 3;
	siteNewsRows = 2;
	const std::string back = QDate::currentDate().addDays(-3).toString(Qt::ISODate).toStdString();
	check("one the site never sends: only the last days are asked for again", run(&feed, zxartFeed::NEWS).empty() && (kept(path).date == back));
	keep(kept(path), today);
	check("...and the day does not go back", run(&feed, zxartFeed::NEWS).empty() && (kept(path).date == today));
	keep(kept(path), "2026-01-01");
	siteNews = 1;
	siteNewsRows = 0;
	check("...nor is there anything else", run(&feed, zxartFeed::NEWS).empty() && (kept(path).date == back));
	siteNews = siteNewsRows = 2;
	keep(kept(path), "2099-01-01");
	check("a list of a day to come", run(&feed, zxartFeed::NEWS).empty() && (asked[0].find("AddedDays=367;") != std::string::npos) && (kept(path).date == today));

	siteTotal = 3000;
	siteRows = 500;
	check("anew, half of each page: the old one stays", !run(&feed, zxartFeed::AGAIN).empty() && (kept(path).size() == 2502));
	siteRows = 1000;
	siteSame = true;
	check("anew, one page again and again: the old one stays", !run(&feed, zxartFeed::AGAIN).empty() && (kept(path).size() == 2502));
	siteSame = false;
	siteTotal = 2500;

	siteEmpty = 2;
	check("anew, empty pages: the old one stays", !run(&feed, zxartFeed::AGAIN).empty() && (asked.size() == 4) && (kept(path).size() == 2502));
	siteEmpty = 0;
	siteStop = 3;
	check("anew, stopped: the old one stays", run(&feed, zxartFeed::AGAIN).empty() && (kept(path).size() == 2502) && (kept(path).part == ZXART_WHOLE) && feed.state().stopped);
	siteTotal = 2400;
	siteShort = true;
	check("anew: what is gone is gone", run(&feed, zxartFeed::AGAIN).empty() && (asked.size() == 3) && (kept(path).size() == 2399));

	siteFeed = nullptr;
	{
		zxartFeed slow(path.toStdString(), std::string());
		slow.pause = 60000;
		slow.start(zxartFeed::AGAIN);
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	check("closed as it goes on", kept(path).size() == 2399);
}

// the list that comes with the program, and the user's own
static void shipped() {
	QTemporaryDir dir;
	const QString own = dir.path() + "/own.gz", came = dir.path() + "/came.gz";
	zxartFeed feed(own.toStdString(), came.toStdString());
	feed.pause = feed.wait = 1;
	auto put = [](const QString& path, int id, const std::string& date, const std::string& base, int part) {
		zxartList list;
		add(&list, page(row(id), 1));
		list.date = date;
		list.base = base;
		list.part = part;
		const std::string pack = zxdb_pack(list.text());
		QFile out(path);
		out.open(QFile::WriteOnly);
		out.write(pack.data(), (qint64)pack.size());
	};
	auto passed = [&feed]() {		// the user's own, for the one that came
		zxdbList list;
		std::string err;
		return feed.read(&list, &err);
	};
	auto spoil = [](const QString& path) {	// the head stays good
		QFile file(path);
		file.open(QFile::ReadWrite);
		file.resize(file.size() - 12);
	};
	auto shows = [&feed]() {
		zxdbList list;
		std::string err;
		feed.read(&list, &err);
		return (!list.empty() && err.empty()) ? list.at(0).id : 0;
	};
	check("no list at all", shows() == 0);
	put(came, 100, "2026-06-01", "", ZXART_WHOLE);
	check("the one that came", (shows() == 100) && !passed());
	put(own, 200, "2026-06-20", "", ZXART_ALL);
	check("...before a part", (shows() == 100) && passed());
	put(own, 200, "2026-06-20", "2026-05-01", ZXART_WHOLE);
	check("...before an older one with news", (shows() == 100) && passed());
	put(own, 200, "2026-06-20", "2026-06-01", ZXART_WHOLE);
	check("the same one with news", (shows() == 200) && !passed());
	put(own, 200, "2026-06-20", "", ZXART_WHOLE);
	check("the user's own downloaded later", (shows() == 200) && !passed());
	spoil(own);
	check("...its end damaged: the one that came, and it is said", (shows() == 100) && passed());
	put(own, 200, "2026-06-20", "2026-05-01", ZXART_WHOLE);
	spoil(came);
	check("the one that came damaged: the user's own, an older one too", (shows() == 200) && !passed());
	put(came, 100, "2026-06-01", "", ZXART_WHOLE);
	QFile bad(own);
	bad.open(QFile::WriteOnly);
	bad.write("<html>");
	bad.close();
	check("the user's own is something else", (shows() == 100) && passed());

	put(own, 200, "2026-06-20", "", ZXART_ALL);
	check("Continue with a part: news to the one that came", run(&feed, zxartFeed::MORE).empty() && (asked.size() == 1) && (kept(own).base == "2026-06-01"));
	{
		QFile::remove(own);
		QDir().mkdir(own);		// there, and cannot be opened
		zxdbList list;
		std::string err;
		feed.read(&list, &err);
		check("the user's own cannot be read: said, and the other shown", !err.empty() && (list.size() == 1) && !run(&feed, zxartFeed::NEWS).empty() && asked.empty());
		QDir().rmdir(own);
	}
	siteNews = siteNewsRows = 2;
	const QByteArray was = [&came]() {QFile file(came); file.open(QFile::ReadOnly); return file.readAll();}();
	check("news to the one that came", run(&feed, zxartFeed::NEWS).empty() && (asked.size() == 1) && (kept(own).size() == 3)
		&& (kept(own).date > "2026-06-01") && (kept(own).base == "2026-06-01") && (shows() == 1));
	check("...which stays as it was", [&]() {QFile file(came); file.open(QFile::ReadOnly); return file.readAll() == was;}());
	check("news again: the day of the whole list stays", run(&feed, zxartFeed::NEWS).empty() && (kept(own).base == "2026-06-01"));
	check("anew: a day of its own", run(&feed, zxartFeed::AGAIN).empty() && (kept(own).size() == siteTotal - 1) && (kept(own).base == kept(own).date));
	put(own, 200, "2099-01-01", "", ZXART_WHOLE);
	check("made with the clock ahead: today, after the news", run(&feed, zxartFeed::NEWS).empty() && (kept(own).base == kept(own).date) && (kept(own).date < "2099-01-01"));
	put(came, 100, "2099-01-01", "", ZXART_WHOLE);
	check("the clock behind: the news stay", run(&feed, zxartFeed::NEWS).empty() && (kept(own).date < "2099-01-01") && (shows() == 1));
	check("...and a list made anew", run(&feed, zxartFeed::AGAIN).empty() && (shows() == 1) && (kept(own).size() == siteTotal - 1));

	zxdbList real;
	std::string err;
	QFile file(ZXART_LIST);
	const QByteArray data = file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
	check("library/zxart.txt.gz: whole, with no news in it", real.load(data.constData(), (size_t)data.size(), &err) && (real.size() > 50000)
		&& !zxart_is_part(real) && (zxart_base(real) == real.date()));
}

int main() {
	answers();
	files();
	feeds();
	shipped();
	std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
