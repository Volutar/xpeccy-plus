// zxdb-bench: the online library's list and its search, the app's own source over a small
// list made up for it (list.txt), and the names of its files on the disk and in a URL.

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <zlib.h>

#include "../../../src/xcore/zxdb.h"

static void find(const zxdbList& list, const char* text, int machine = ZXM_ANY, char group = 0) {
	zxdbQuery query;
	query.text = text;
	query.machine = machine;
	query.group = group;
	std::printf("\"%s\"", text);
	if (machine) std::printf(" machine %d", machine);
	if (group) std::printf(" group %c", group);
	std::printf(":");
	for (int idx : list.find(query)) std::printf(" %s;", list.at(idx).title.c_str());
	std::printf("\n");
}

static void load(const char* what, const std::string& data) {
	zxdbList list;
	std::string err;
	const bool ok = list.load(data.data(), data.size(), &err);
	std::printf("%s: %s, %d entries", what, ok ? "ok" : err.c_str(), list.size());
	if (list.size() == 1)
		std::printf(", %d files, map [%s]", (int)list.files(0).size(), list.map(0).c_str());
	std::printf("\n");
}

// the list the program comes with: "ok" whatever dump it is of
static std::string shipped(const char* path) {
	std::ifstream in(path, std::ios::binary);
	const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	zxdbList list;
	std::string err;
	if (!list.load(data.data(), data.size(), &err)) return err;
	if (list.size() < 20000) return "too few entries: " + std::to_string(list.size());
	int screens = 0, maps = 0;
	for (int i = 0; i < list.size(); i++) {
		const std::vector<zxdbFile> files = list.files(i);
		if (files.size() && files.back().screen) screens++;
		if (!list.map(i).empty()) maps++;
		if (files.empty() || files[0].screen) return "no file: " + list.at(i).title;
		for (const zxdbFile& file : files)
			if ("/" + zxdb_local(file.path) != file.path) return "changed on the disk: " + file.path;
	}
	if ((screens < 20000) || (maps < 2000)) return "too few screens or maps: " + std::to_string(screens) + ", " + std::to_string(maps);
	return "ok";
}

static void news(const std::string& text) {
	std::string date, sha;
	const bool ok = zxdb_news(text, &date, &sha);
	std::printf("%s: %s %.8s\n", ok ? "ok" : "no", date.c_str(), sha.c_str());
}

static std::string packed(const std::string& plain) {
	std::vector<unsigned char> pack(plain.size() + 1000);
	z_stream zs = {};
	deflateInit2(&zs, 9, Z_DEFLATED, 15 + 16, 9, Z_DEFAULT_STRATEGY);
	zs.next_in = (Bytef*)plain.data();
	zs.avail_in = (uInt)plain.size();
	zs.next_out = pack.data();
	zs.avail_out = (uInt)pack.size();
	deflate(&zs, Z_FINISH);
	const std::string res((char*)pack.data(), pack.size() - zs.avail_out);
	deflateEnd(&zs);
	return res;
}

static void image(const std::string& data, const std::string& start) {
	std::string sha = start;
	sha.resize(40, '0');
	std::printf("%s: %d\n", start.c_str(), zxdb_image(data.data(), data.size(), sha));
}

// the hashes the program comes with, against the list: a game of each has a .pok
static std::string images(const char* path, const char* listPath) {
	std::ifstream in(path, std::ios::binary), from(listPath, std::ios::binary);
	const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	const std::string text((std::istreambuf_iterator<char>(from)), std::istreambuf_iterator<char>());
	zxdbList list;
	std::string err;
	if (!list.load(text.data(), text.size(), &err)) return err;
	const int idx = list.entry(zxdb_image(data.data(), data.size(), "072c6c4d282b0000000000000000000000000000"));
	if (idx < 0) return "a known image is not known";
	if (list.poke(idx).empty()) return "no .pok: " + list.at(idx).title;
	return list.at(idx).title;
}

int main(int argc, char** argv) {
	if (argc != 4) return 2;
	std::ifstream in(argv[1], std::ios::binary);
	std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	std::string plain;
	for (char ch : text)
		if (ch != '\r') plain += ch;		// a CRLF checkout
	if (plain.empty()) return 2;

	const std::string gzip = packed(plain);

	std::printf("== load\n");
	load("plain", plain);
	load("gzip", gzip);
	load("gzip cut short", gzip.substr(0, gzip.size() / 2));
	load("no end of line", plain.substr(0, plain.size() - 1));
	load("empty", "");
	load("another file", "PK\3\4 not a list\n");
	load("a newer format", "V\t2\t2030-01-01\nE\t1\tTitle\n");
	load("broken lines", "F\t/pub/x\nE\nE\t\n\t\nV\t1\nE\t5\tTitle\nF\nF\t\nS\nW\nW\t\n");

	zxdbList list;
	std::string err;
	if (!list.load(gzip.data(), gzip.size(), &err)) return 1;

	std::printf("== entries\n");
	std::printf("dump %s\n", list.date().c_str());
	for (int i = 0; i < list.size(); i++) {
		const zxdbEntry& ent = list.at(i);
		std::printf("%d %s, %d, %s, %s, by %s, %s, %d/%d\n", ent.id, ent.title.c_str(), ent.year, list.machineName(ent.machine).c_str(),
			list.genreName(ent.genre).c_str(), ent.authors.c_str(), ent.publisher.c_str(), ent.score, ent.votes);
		for (const zxdbFile& file : list.files(i))
			std::printf("  %s %ld [%s] [%s]%s\n", file.path.c_str(), file.size, file.release.c_str(), file.note.c_str(), file.screen ? " screen" : "");
		if (!list.map(i).empty()) std::printf("  map %s\n", zxdb_map(list.map(i)).c_str());
	}

	std::printf("== cheats\n");
	for (int i = 0; i < list.size(); i++)
		if (!list.poke(i).empty()) std::printf("%d %s\n", list.at(i).id, list.poke(i).c_str());
	std::printf("entry 5: %d, 77: %d\n", list.entry(5), list.entry(77));
	for (const char* path : {"/pub/sinclair/games/b/BlueRobot.tzx.zip", "/pub/sinclair/games/b/BlueRobot48.tap.zip",
			"/zxdb/sinclair/entries/0000003/R-Jump.tap.zip", "/zxdb/sinclair/entries/0000003/R-Jump.tap",
			"/pub/sinclair/screens/load/b/scr/BlueRobot.scr", ""})
		std::printf("[%s]: %d\n", path, list.holder(path));
	const std::string known = packed("# hashes\nV\t1\n7 0123456789ab 0123456789ac\n12 abcdefabcdef\n");
	for (const char* sha : {"0123456789ab", "0123456789ac", "abcdefabcdef", "bcdefabcdef0", "0123456789ad"}) image(known, sha);
	std::printf("no hash: %d, cut short: %d, a newer format: %d\n", zxdb_image(known.data(), known.size(), ""),
		zxdb_image(known.data(), known.size() / 2, "0123456789ab0000000000000000000000000000"),
		zxdb_image(packed("#\nV\t2\n7 0123456789ab\n").data(), packed("#\nV\t2\n7 0123456789ab\n").size(), "0123456789ab0000000000000000000000000000"));

	std::printf("== find\n");
	find(list, "");
	find(list, "robot");
	find(list, "blue robot");
	find(list, "BLUE  Robot ii");
	find(list, "robot blue");
	find(list, "robot blu");
	find(list, "robots world");
	find(list, "robot's");
	find(list, "rjump");
	find(list, "r jump");
	find(list, "RJ+");
	find(list, "bot");
	find(list, "microbot");
	find(list, "crobo");
	find(list, "1985");
	find(list, "robot 1985");
	find(list, "bob");
	find(list, "zoe nahodny");
	find(list, "Zoë NÁHODNÝ jump");
	find(list, "каталог");
	find(list, "КАТАЛОГ город");
	find(list, "nothing like it");
	find(list, "+");

	std::printf("== filters\n");
	find(list, "", ZXM_48);
	find(list, "", ZXM_128);
	find(list, "", ZXM_PENTAGON);
	find(list, "", ZXM_NEXT);
	find(list, "", ZXM_TIMEX);
	find(list, "", ZXM_ANY, 'd');
	find(list, "robot", ZXM_ANY, 'g');
	find(list, "robot", ZXM_48, 'g');

	std::printf("== paths\n");
	for (const char* path : {"/pub/sinclair/games/i/IK+(TheHitSquad).tzx.zip", "/zxdb/sinclair/pokes/s/Sabre Wulf (1984)(Ultimate).pok",
			"/pub/a/What?.tap.zip", "/pub/a/../../x.zip", "/pub/a/AUX.tap.zip", "/pub/a/com1.zip", "/pub/a/Company.zip",
			"/pub/a/aux .zip", "/pub/a/conin$.zip", "/pub/a/COM\xc2\xb2.zip", "/pub/a/COM12.zip",
			"/pub/a/dot./x.zip", "/pub/C:/x\\y.zip", "/pub/a/100%#1.zip", ""})
		std::printf("%s\n  %s\n  %s\n", path, zxdb_local(path).c_str(), zxdb_url(path).c_str());
	std::printf("%s\n", zxdb_page(2259).c_str());

	std::printf("== images\n%s\n", images(argv[3], argv[2]).c_str());

	std::printf("== news\n");
	for (const std::string& data : {plain, gzip, gzip.substr(0, 300), std::string("V\t1\t2026-01-02"), std::string("V\t1\t2026-1-2 \n"),
			std::string("V\t1"), std::string("no list"), std::string()})
		std::printf("date [%s]\n", zxdb_date(data.data(), data.size()).c_str());
	const std::string sha(64, 'a');
	news("2026-12-12 " + sha + "\n");
	news("2026-12-12 " + sha + "\r\nmore");
	news("2026-12-12 " + sha);
	news("2026-12-12 " + sha + "a\n");
	news("2026-12-12 " + sha.substr(1) + "\n");
	news("2026-12-12 " + sha.substr(1) + "G\n");
	news("2026/12/12 " + sha + "\n");
	news("<html>");
	news("");

	std::printf("== shipped\n");
	std::printf("%s\n", shipped(argv[2]).c_str());
	return 0;
}
