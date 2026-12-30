// The slide show's pictures (src/xcore/slides.cpp, the pictures of zxart.cpp) against answers
// made here: the order, repeats, bad files, a site that is gone.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

#include "../../../src/xcore/download.h"
#include "../../../src/xcore/slides.h"

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

bool dl_local_http(const std::string&) {return false;}		// zxart.cpp's: the site itself

static std::string row(int id, const char* type, const char* year = "\"1999\"", double votes = 4.5, const char* title = "Pic") {
	char buf[400];
	std::snprintf(buf, sizeof(buf), "{\"id\":%d,\"fileId\":%d,\"title\":\"%s %d\",\"type\":\"%s\",\"pictureBorder\":9,\"year\":%s,"
		"\"votes\":%g,\"authors\":[{\"name\":\"A &amp; B\"},{\"name\":\"C\"}]}", id, id, title, id, type, year, votes);
	return buf;
}

static std::string rows(int from, int to, const char* year = "\"1999\"", double votes = 4.5) {
	std::string res;
	for (int i = from; i < to; i++) res += (res.empty() ? "" : ",") + row(i, "standard", year, votes);
	return res;
}

static std::string list(const std::string& in, int total, bool author = false) {
	return (author ? "{\"total\":" : "{\"totalAmount\":") + std::to_string(total) + (author ? ",\"items\":[" : ",\"pictures\":[") + in + "]}";
}

static void answers() {
	std::vector<zxartPic> got;
	std::string err;
	int n = 0;
	check("a search's answer", zxart_pics(list(row(5, "gigascreen") + "," + row(6, "sca") + "," + row(7, "chr$", "null"), 788), &got, &n, &err) == 788
		&& (n == 3) && (got.size() == 2) && (got[0].authors == "A & B, C") && (got[0].year == 1999) && !got[0].border && !got[1].year);
	check("...the paths", (got[0].path == "/zxart/picture/5/A & B - Pic 5 (1999).img") && (got[1].path == "/zxart/picture/7/A & B - Pic 7.ch$")
		&& (zxart_url(got[0].path) == "https://zxart.ee/file/id:5"));
	check("...the name shown", zxart_caption(got[0].title, got[0].authors, got[0].year) == "Pic 5 - A & B, C, 1999");
	got.clear();
	check("an author's", (zxart_pics(list(row(5, "mlt", "2001"), 1, true), &got, &n, &err) == 1) && (got.size() == 1) && (got[0].year == 2001));
	got.clear();
	check("a name that would leave the folder", (zxart_pics(list(row(5, "mc", "1", 4, "../../\\u0000x"), 1), &got, &n, &err) == 1)
		&& (zxdb_local(got[0].path).find("..") == std::string::npos || zxdb_local(got[0].path).find("../") == std::string::npos));
	for (const char* bad : {"", "[]", "{}", "<html>", "{\"totalAmount\":\"5\",\"pictures\":[]}", "{\"totalAmount\":5}", "{\"totalAmount\":-1,\"pictures\":[]}",
			"{\"totalAmount\":5e9,\"pictures\":[]}", "{\"total\":5,\"pictures\":[]}"})
		if (zxart_pics(bad, &got, &n, &err) != -1) check(bad, false);
	got.clear();
	check("rows of nonsense", (zxart_pics("{\"totalAmount\":9,\"pictures\":[1,null,{},{\"id\":-5,\"fileId\":2,\"type\":\"standard\"},{\"id\":\"7\",\"type\":[]}]}", &got, &n, &err) == 9)
		&& got.empty());
	std::vector<zxartAuthor> who;
	check("authors", zxart_authors("{\"items\":[{\"id\":2256,\"title\":\"Gas13 (Russia)\",\"type\":\"author\"},{\"id\":0,\"title\":\"x\"},5]}", &who, &err)
		&& (who.size() == 1) && (who[0].id == 2256) && !zxart_authors("{}", &who, &err));
	check("their address", zxart_authors_url("a b&c=\xd0\xb0") == "https://zxart.ee/entity-lookup/?types=author,authorAlias&query=a%20b%26c%3D%D0%B0");
	zxartWant want;
	want.from = 1995;
	want.to = 1999;
	want.rating = 4.5;
	want.order = ZXPO_BEST;
	check("the pictures' address", zxart_pics_url(want, 200) == "https://zxart.ee/picture-search/?rating=4.5&startYear=1995&endYear=1999"
		"&sortParameter=votes&sortOrder=desc&start=200&limit=100");
	want.author = 2256;
	check("...an author's", zxart_pics_url(want, 0) == "https://zxart.ee/pictures-data/?action=picturesByElement&elementId=2256&start=0&limit=100"
		"&sortColumn=votes&sortDir=desc");
}

// ------------------------------------------------------------------ the show

static QByteArray scr(int fill) {
	return QByteArray(6912, (char)fill);
}

struct Show {
	xSlides src;
	std::vector<int> shown;
	std::string url;
	bool isList = false;
	int asked = 0, lost = 0, ended = 0;
	explicit Show(const QString& dir) : src(dir) {
		src.ask = [this](const std::string& what, bool l) {url = what; isList = l; asked++;};
		src.show = [this](const zxartPic& pic, const xZxPic&) {shown.push_back(pic.id);};
		src.lost = [this](const QString&) {lost++;};
		src.end = [this](const QString&) {ended++;};
	}
	int file() const {return isList ? 0 : std::stoi(url.substr(url.rfind(':') + 1));}
	void give(const std::string& json) {url.clear(); src.answer(true, 200, QByteArray::fromStdString(json), QString());}
	void pic() {url.clear(); src.answer(true, 200, scr(1), QString());}
	void fail(int http) {url.clear(); src.answer(false, http, QByteArray(), "no");}
	int last() const {return shown.empty() ? 0 : shown.back();}
};

static zxartWant best() {
	zxartWant want;
	want.order = ZXPO_BEST;
	return want;
}

static void shows() {
	QTemporaryDir tmp;
	const QString dir = tmp.path();
	{
		Show s(dir);
		s.src.start(best());
		check("the list first", s.isList && (s.url.find("start=0&") != std::string::npos));
		s.give(list(rows(1, 4), 3));
		check("then a picture", (s.file() == 1) && s.shown.empty() && s.src.waits());
		s.pic();
		check("shown, and the next read ahead", (s.last() == 1) && (s.file() == 2) && !s.src.waits());
		s.src.go(1);
		check("not here yet: waited for, asked for once", (s.shown.size() == 1) && s.src.waits() && (s.asked == 3));
		s.pic();
		s.pic();
		s.src.go(1);
		s.src.go(1);
		check("the last, then over again with no request", (s.shown == std::vector<int>{1, 2, 3, 1}) && (s.asked == 4));
		s.src.go(-1);
		check("back from the first", s.last() == 3);
	}
	{
		Show s(dir);
		s.src.start(best());
		s.give(list(rows(1, 4), 3));
		check("kept on the disk", (s.last() == 1) && (s.asked == 1));
		QFile cut(QDir(dir + "/zxart/picture/2").filePath(QDir(dir + "/zxart/picture/2").entryList(QDir::Files).first()));
		cut.resize(100);
		s.src.go(1);
		check("...cut there: asked for again", (s.file() == 2) && s.src.waits());
		s.fail(404);
		check("not on the site: the next one", s.last() == 3);
		s.src.go(1);
		s.src.go(1);
		s.src.stop();
		s.src.answer(true, 200, scr(1), QString());
		s.src.go(1);
		check("stopped: nothing more", (s.last() == 3) && !s.src.running() && !s.ended);
	}
	{
		Show s(dir);
		s.src.start(best());
		s.give(list(rows(10, 110), 250));
		s.src.go(-1);
		check("back from the first while more may come: nothing", s.src.waits() && (s.file() == 10));
		s.pic();
		for (int i = 0; i < 99; i++) {
			s.src.go(1);
			if (!s.isList) s.pic();
		}
		check("the next page", (s.last() == 109) && s.isList && (s.url.find("start=100&") != std::string::npos));
		s.src.go(1);
		s.give(list(rows(108, 112), 250));
		check("...its repeats skipped", s.file() == 110);
		s.fail(503);
		check("the site is busy: on with those kept, no request more", (s.lost == 1) && !s.ended && s.last() && !s.src.waits());
		const int was = s.asked;
		std::set<int> all;
		for (int i = 0; i < 300; i++) {
			s.src.go(1);
			all.insert(s.last());
		}
		check("...each of them", (s.asked == was) && (all.size() == 102) && !all.count(2));
	}
	{
		Show s(tmp.filePath("none"));
		s.src.start(best());
		s.fail(0);
		check("no network and nothing kept: the end", (s.ended == 1) && !s.lost && !s.src.running());
		s.src.start(best());
		s.give(list("", 0));
		check("nothing found: the end", s.ended == 2);
		s.src.start(best());
		s.give(list(rows(1, 51), 50));
		for (int i = 0; i < 4; i++) s.give("<html>");
		check("four files are no pictures: the fifth is asked for", s.file() == 5);
		s.give("<html>");
		check("...it too: the end", s.ended == 3);
		s.src.start(best());
		s.give("<html>");
		check("not a list: the end", s.ended == 4);
		s.src.start(best());
		s.give(list(rows(1, 21), 20));
		for (int i = 0; i < 19; i++) s.give(std::string("chr$\x80\x24\x09", 7));
		check("chr$ larger than the screen: skipped, the site is well", (s.file() == 20) && (s.ended == 4));
	}
	{
		Show s(tmp.filePath("rand"));
		zxartWant want;
		s.src.start(want);
		s.give(list(rows(1, 101), 150));
		s.pic();
		for (int i = 0; i < 99; i++) {
			s.src.go(1);
			if (!s.isList) s.pic();
		}
		check("at random: another page from the start", s.isList && (s.url.find("sortOrder=rand&start=0&") != std::string::npos));
		for (int i = 0; i < 3; i++) s.give(list(rows(1, 101), 150));
		check("...three with nothing new are enough", s.url.empty());
		s.src.go(1);
		check("...and it goes round", s.last() == 1);
	}
	{
		Show s(tmp.filePath("author"));
		zxartWant want = best();
		want.author = 7;
		want.order = ZXPO_YEAR;
		want.from = 1990;
		s.src.start(want);
		s.give(list(rows(1, 51, "2005") + "," + rows(51, 101, "\"1980\""), 130, true));
		check("an author's: all the pages first", s.isList && (s.url.find("start=100&") != std::string::npos));
		s.give(list(rows(101, 111, "1995") + "," + rows(111, 131, "1995", 3.9), 130, true));
		check("...sifted, in order", s.file() == 101);
		s.pic();
		for (int i = 0; i < 59; i++) {
			s.src.go(1);
			s.pic();
		}
		check("...all of them by year", (s.shown.size() == 60) && (s.shown[9] == 110) && (s.shown[10] == 1) && (s.last() == 50));
	}
}

static void fails() {
	QTemporaryDir tmp;
	Show s(tmp.path());
	s.src.start(best());
	s.give(list(rows(1, 9), 8));
	s.pic();
	s.fail(500);
	check("one failure: the next picture is asked for", (s.file() == 3) && !s.lost);
	s.pic();
	s.src.go(1);
	s.fail(0);
	check("...one more after a good one too", (s.file() == 5) && !s.lost);
	s.fail(0);
	check("two in a row: the disk's", (s.lost == 1) && s.url.empty());
	Show t(tmp.path());
	t.src.start(best());
	t.fail(0);
	check("a picture of the disk alone has no page", (t.lost == 1) && (t.last() < 0));
	QTemporaryDir other;
	QDir(other.path()).mkpath("zxart/picture/7");
	QFile junk(other.path() + "/zxart/picture/7/x.scr");
	junk.open(QFile::WriteOnly);
	junk.write("junk");
	junk.close();
	Show u(other.path());
	QString why;
	u.src.end = [&why](const QString& text) {why = text;};
	u.src.start(best());
	u.fail(0);
	check("only a damaged one is kept: why the site is not asked", why == "no");
}

static void holds() {
	QTemporaryDir tmp;
	Show s(tmp.path());
	s.src.start(best());
	s.src.stay();
	check("held before the first picture: it is still due", s.src.waits());
	s.give(list(rows(1, 6), 5));
	s.pic();
	s.src.go(1);
	s.src.go(1);
	s.src.stay();
	check("held while the next is on its way: none is due", !s.src.waits());
	s.pic();
	check("...and as it comes the first one stays", s.last() == 1);
	s.src.go(1);
	check("...then goes on", s.last() == 2);
}

int main(int argc, char** argv) {
	QCoreApplication app(argc, argv);
	answers();
	shows();
	holds();
	fails();
	std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
