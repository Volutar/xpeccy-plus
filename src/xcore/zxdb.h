#pragma once

// The online library's list: what library/zxdb.txt.gz holds (tools/zxdb_index.py makes it
// from ZXDB and says its format), searched in memory. No Qt and no window here: File >
// Online Library shows it, and so may a file browser. All text is UTF-8.

#include <cstddef>
#include <string>
#include <vector>

struct zxdbFile {
	std::string path;	// on the server, "/pub/sinclair/games/e/Elite.tzx.zip"; ZXArt's: zxart_files()
	long size = 0;		// packed, 0 when not known
	std::string release;	// "The Hit Squad, 1988"; empty for the first release
	std::string note;
	bool screen = false;	// a picture of its screen, a .scr or not, not the program
	std::string denied;	// why it cannot be downloaded; empty if it can
};

struct zxdbEntry {
	int id = 0;		// ZXDB's, the entry's page on Spectrum Computing too
	std::string title;
	int year = 0;		// 0 when not known
	int machine = 0;	// ZXDB's machinetypes, 0 when not known
	int genre = 0;
	std::string authors;	// "Jon Ritman, Bernie Drummond"
	std::string publisher;
	std::string aliases;	// other titles, split by '|'
	int score = 0;		// x100, 0 for none
	int votes = 0;
};

enum {ZXM_ANY = 0, ZXM_48, ZXM_128, ZXM_PENTAGON, ZXM_EVO, ZXM_NEXT, ZXM_TIMEX};

struct zxdbQuery {
	std::string text;	// words of a title, an author, a publisher, a year; empty: all
	int machine = ZXM_ANY;
	char group = 0;		// the G line's: g d p m c, 0 for any
};

class zxdbList {
	public:
		// the file's bytes, gzip or plain; false with err set, and the list empty
		bool load(const char* data, size_t size, std::string* err);
		bool empty() const {return list.empty();}
		int size() const {return (int)list.size();}
		const std::string& date() const {return made;}	// of the dump, "2026-12-12"
		const std::string& whole() const {return text;}	// the file, unpacked
		const zxdbEntry& at(int idx) const {return list[idx].entry;}
		std::vector<zxdbFile> files(int idx) const;		// the one to try first at the head, screens last
		std::string poke(int idx) const;	// its .pok on the server, empty for a program with none
		std::string map(int idx) const;		// for zxdb_map(), empty for a program with none
		int entry(int id) const;		// by its number, -1 for none
		int holder(const std::string& path) const;	// the one with this F file, -1 for none
		std::string machineName(int id) const;
		std::string genreName(int id) const;
		// indexes for at(), the best match first; of equal ones, the most voted for
		std::vector<int> find(const zxdbQuery& query) const;
	private:
		std::string line(int idx, char kind) const;	// the first of a kind, what follows its tab
		struct xRow {
			zxdbEntry entry;
			std::string title;	// its words folded, " head over heels"
			std::string names;	// the other titles so, a '|' between two
			std::string people;	// authors and publishers
			size_t files = 0;	// where its F, S, W and P lines are in text
			size_t end = 0;
		};
		struct xGenre {
			char group = 0;
			std::string name;
		};
		std::string text;
		std::string made;
		std::vector<xRow> list;
		std::vector<std::string> machines;
		std::vector<xGenre> genres;
};

// gzip, or plain text as it is; false for a damaged one or one of more than most bytes
bool zxdb_unpack(const std::string& data, std::string* text, size_t most);
std::string zxdb_pack(const std::string& text);	// gzip; empty if it cannot be made
// the first lines of a list, gzip or plain: 4 KB at most, not checked
std::string zxdb_head(const char* data, size_t size);
// the date alone, of a file load() would take; empty if it has none
std::string zxdb_date(const char* data, size_t size);
// what the server says of its newest list: "2026-12-12 <SHA-256 of its text, 64 hex digits>"
bool zxdb_news(const std::string& text, std::string* date, std::string* sha);
// The entry of an image by its bytes: data is library/images.txt.gz (tools/zxdb_images.py
// says its format), sha1 40 hex digits in lower case. 0 for one not there
int zxdb_image(const char* data, size_t size, const std::string& sha1);
// lower case ASCII words, each after a space: "Élite: R-Type's" -> " elite r types"
std::string zxdb_fold(const std::string& text);
// a file of the list as a path under the cache folder, every name one the host takes:
// "pub/sinclair/games/e/Elite.tzx.zip"; empty for one that would lead out of it
std::string zxdb_local(const std::string& path);
// its address on the server, %XX for what a URL cannot have
std::string zxdb_url(const std::string& path);
std::string zxdb_escape(const std::string& text);	// %XX for what a URL cannot have, but "/"
std::string zxdb_page(int id);		// the entry's page
std::string zxdb_map(const std::string& map);	// its page on maps.speccy.cz
