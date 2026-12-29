// The online library's list and its search (zxdb.h)

#include "zxdb.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <zlib.h>

#define ZXDB_FORMAT	1
#define ZXDB_MAX	(64u << 20)	// unpacked; the list is 6 MB
#define ZXDB_ROWS	200000		// entries; the list has 26,500
#define ZXDB_HOST	"https://spectrumcomputing.co.uk"

// ------------------------------------------------------------------ text

// U+00C0..U+017F without their marks; '?' for one that is no letter
static const char zx_latin[] =
	"aaaaaaaceeeeiiiidnooooo?ouuuuytsaaaaaaaceeeeiiiidnooooo?ouuuuyty"
	"aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll"
	"lllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";

// the next character of UTF-8 text; a broken one is taken a byte at a time
static unsigned zx_next(const std::string& txt, size_t* pos) {
	const unsigned char ch = (unsigned char)txt[(*pos)++];
	int more = (ch >= 0xf0) ? 3 : (ch >= 0xe0) ? 2 : (ch >= 0xc0) ? 1 : 0;
	if (!more) return ch;
	unsigned code = ch & (0x3f >> more);
	for (size_t i = *pos; more; more--, i++) {
		if ((i >= txt.size()) || (((unsigned char)txt[i] & 0xc0) != 0x80)) return ch;
		code = (code << 6) | ((unsigned char)txt[i] & 0x3f);
		if (more == 1) *pos = i + 1;
	}
	return code;
}

std::string zxdb_fold(const std::string& text) {
	std::string res;
	bool word = false;
	for (size_t pos = 0; pos < text.size();) {
		const size_t from = pos;
		unsigned ch = zx_next(text, &pos);
		// "Rock'n'Roll" is found as it is typed, with them or without
		if ((ch == '\'') || (ch == '`') || (ch == 0x2019)) continue;
		if ((ch >= 'A') && (ch <= 'Z')) ch += 32;
		else if ((ch >= 0xc0) && (ch < 0x180)) ch = (unsigned char)zx_latin[ch - 0xc0];
		else if ((ch >= 0x410) && (ch < 0x430)) ch += 32;	// Cyrillic, small
		const bool ascii = ((ch >= 'a') && (ch <= 'z')) || ((ch >= '0') && (ch <= '9'));
		if (!ascii && (ch < 0x180)) {
			word = false;
			continue;
		}
		if (!word) res += ' ';
		word = true;
		if (ascii) {
			res += (char)ch;
		} else if ((ch >= 0x430) && (ch < 0x450)) {
			res += (char)(0xc0 | (ch >> 6));
			res += (char)(0x80 | (ch & 0x3f));
		} else {
			res.append(text, from, pos - from);
		}
	}
	return res;
}

static std::string zx_squeeze(const std::string& fold) {
	std::string res(fold);
	res.erase(std::remove(res.begin(), res.end(), ' '), res.end());
	return res;
}

// a line's fields, from its first tab on; what is past the last of num is not kept
static std::vector<std::string> zx_fields(const std::string& text, size_t from, size_t to, size_t num) {
	std::vector<std::string> res;
	while ((from < to) && (res.size() < num)) {
		const char* tab = (const char*)std::memchr(text.data() + from, '\t', to - from);
		const size_t end = tab ? size_t(tab - text.data()) : to;
		res.emplace_back(text, from, end - from);
		if (!tab) break;
		from = end + 1;
	}
	res.resize(num);
	return res;
}

static std::string zx_commas(const std::string& bars) {
	std::string res;
	for (char ch : bars) {
		if (ch == '|') res += ", ";
		else res += ch;
	}
	return res;
}

// ------------------------------------------------------------------ the file

static bool zx_unpack(const char* data, size_t size, std::string* out, size_t most = ZXDB_MAX) {
	z_stream zs;
	std::memset(&zs, 0, sizeof(zs));
	if (inflateInit2(&zs, 15 + 16) != Z_OK) return false;	// gzip
	zs.next_in = (Bytef*)const_cast<char*>(data);
	zs.avail_in = (uInt)size;
	std::vector<char> buf(std::min(most, (size_t)1 << 18));
	int res = Z_OK;
	while ((res == Z_OK) && (out->size() < most)) {
		zs.next_out = (Bytef*)buf.data();
		zs.avail_out = (uInt)buf.size();
		res = inflate(&zs, Z_NO_FLUSH);
		out->append(buf.data(), buf.size() - zs.avail_out);
	}
	inflateEnd(&zs);
	return res == Z_STREAM_END;
}

static bool zx_packed(const char* data, size_t size) {
	return (size > 2) && ((unsigned char)data[0] == 0x1f) && ((unsigned char)data[1] == 0x8b);
}

bool zxdb_unpack(const std::string& data, std::string* text, size_t most) {
	text->clear();
	if (zx_packed(data.data(), data.size())) return zx_unpack(data.data(), data.size(), text, most);
	if (data.size() > most) return false;
	*text = data;
	return true;
}

std::string zxdb_pack(const std::string& text) {
	z_stream zs;
	std::memset(&zs, 0, sizeof(zs));
	if (deflateInit2(&zs, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) return std::string();
	std::string res(deflateBound(&zs, (uLong)text.size()) + 32, 0);
	zs.next_in = (Bytef*)const_cast<char*>(text.data());
	zs.avail_in = (uInt)text.size();
	zs.next_out = (Bytef*)&res[0];
	zs.avail_out = (uInt)res.size();
	const int end = deflate(&zs, Z_FINISH);
	res.resize(res.size() - zs.avail_out);
	deflateEnd(&zs);
	return (end == Z_STREAM_END) ? res : std::string();
}

static bool zx_is_date(const std::string& text) {
	if (text.size() != 10) return false;
	for (int i = 0; i < 10; i++) {
		if (((i == 4) || (i == 7)) ? (text[i] != '-') : ((text[i] < '0') || (text[i] > '9'))) return false;
	}
	return true;
}

std::string zxdb_head(const char* data, size_t size) {
	std::string head;
	if (zx_packed(data, size)) zx_unpack(data, size, &head, 4096);
	else if (size) head.assign(data, std::min(size, (size_t)4096));
	return head;
}

std::string zxdb_date(const char* data, size_t size) {
	const std::string head = zxdb_head(data, size);
	const size_t pos = (head.compare(0, 2, "V\t") == 0) ? 0 : head.find("\nV\t");
	if (pos == std::string::npos) return std::string();
	const size_t date = head.find('\t', pos + 3);
	const std::string res = (date == std::string::npos) ? std::string() : head.substr(date + 1, 10);
	return zx_is_date(res) ? res : std::string();
}

bool zxdb_news(const std::string& text, std::string* date, std::string* sha) {
	const std::string line = text.substr(0, text.find_first_of("\r\n"));
	if ((line.size() != 75) || (line[10] != ' ') || !zx_is_date(line.substr(0, 10))) return false;
	if (line.find_first_not_of("0123456789abcdef", 11) != std::string::npos) return false;
	*date = line.substr(0, 10);
	*sha = line.substr(11);
	return true;
}

int zxdb_image(const char* data, size_t size, const std::string& sha1) {
	std::string text;
	if ((sha1.size() != 40) || !zx_unpack(data, size, &text) || (text.find("\nV\t1\n") == std::string::npos)) return 0;
	const size_t pos = text.find(" " + sha1.substr(0, 12));
	return (pos == std::string::npos) ? 0 : std::atoi(text.c_str() + text.rfind('\n', pos) + 1);
}

bool zxdbList::load(const char* data, size_t size, std::string* err) {
	text.clear();
	made.clear();
	list.clear();
	machines.clear();
	genres.clear();
	if (zx_packed(data, size)) {
		if (!zx_unpack(data, size, &text)) {
			text.clear();
			*err = "The file is damaged";
			return false;
		}
	} else {
		text.assign(data, std::min(size, (size_t)ZXDB_MAX));
	}
	int format = 0;
	for (size_t pos = 0; pos < text.size();) {
		size_t end = text.find('\n', pos);
		if (end == std::string::npos) end = text.size();
		const char kind = ((end > pos + 1) && (text[pos + 1] == '\t')) ? text[pos] : 0;
		if ((kind == 'F') || (kind == 'S') || (kind == 'W') || (kind == 'P')) {
			if (!list.empty()) list.back().end = end;
		} else if (kind) {
			std::vector<std::string> fld = zx_fields(text, pos + 2, end, 10);
			const int id = std::atoi(fld[0].c_str());
			if (kind == 'V') {
				format = id;
				made = fld[1];
			} else if ((kind == 'M') && (id > 0) && (id < 1000)) {
				if ((size_t)id >= machines.size()) machines.resize(id + 1);
				machines[id] = fld[1];
			} else if ((kind == 'G') && (id > 0) && (id < 1000)) {
				if ((size_t)id >= genres.size()) genres.resize(id + 1);
				genres[id].group = fld[1].empty() ? 0 : fld[1][0];
				genres[id].name = fld[2];
			} else if ((kind == 'E') && (id > 0) && (list.size() < ZXDB_ROWS)) {
				xRow row;
				row.entry.id = id;
				row.entry.title = fld[1];
				row.entry.year = std::atoi(fld[2].c_str());
				row.entry.machine = std::atoi(fld[3].c_str());
				row.entry.genre = std::atoi(fld[4].c_str());
				row.entry.authors = zx_commas(fld[5]);
				row.entry.publisher = zx_commas(fld[6]);
				row.entry.aliases = fld[7];
				row.entry.score = std::atoi(fld[8].c_str());
				row.entry.votes = std::atoi(fld[9].c_str());
				row.title = zxdb_fold(fld[1]);
				for (size_t at = 0; at < fld[7].size();) {
					size_t bar = fld[7].find('|', at);
					if (bar == std::string::npos) bar = fld[7].size();
					row.names += zxdb_fold(fld[7].substr(at, bar - at)) + "|";
					at = bar + 1;
				}
				row.people = zxdb_fold(row.entry.authors + ", " + row.entry.publisher);
				row.files = std::min(end + 1, text.size());
				row.end = row.files;
				list.push_back(std::move(row));
			}
		}
		pos = end + 1;
	}
	if ((format == ZXDB_FORMAT) && !list.empty()) return true;
	*err = (format > ZXDB_FORMAT) ? "This list needs a newer Xpeccy+" : "The file is not a list of the library";
	list.clear();
	return false;
}

std::vector<zxdbFile> zxdbList::files(int idx) const {
	std::vector<zxdbFile> res;
	for (size_t pos = list[idx].files; pos < list[idx].end;) {
		size_t end = text.find('\n', pos);
		if (end == std::string::npos) end = text.size();
		if ((text[pos] == 'F') || (text[pos] == 'S')) {
			std::vector<std::string> fld = zx_fields(text, pos + 2, end, 4);
			zxdbFile file;
			file.path = fld[0];
			file.size = std::atol(fld[1].c_str());
			file.release = fld[2];
			file.note = fld[3];
			file.screen = (text[pos] == 'S');
			res.push_back(file);
		}
		pos = end + 1;
	}
	return res;
}

std::string zxdbList::line(int idx, char kind) const {
	for (size_t pos = list[idx].files; pos < list[idx].end;) {
		size_t end = text.find('\n', pos);
		if (end == std::string::npos) end = text.size();
		if ((text[pos] == kind) && (end > pos + 2)) return text.substr(pos + 2, end - pos - 2);
		pos = end + 1;
	}
	return std::string();
}

std::string zxdbList::map(int idx) const {
	return line(idx, 'W');
}

std::string zxdbList::poke(int idx) const {
	const std::string res = line(idx, 'P');
	return res.substr(0, res.find('\t'));
}

int zxdbList::entry(int id) const {
	for (size_t i = 0; i < list.size(); i++)
		if (list[i].entry.id == id) return (int)i;
	return -1;
}

int zxdbList::holder(const std::string& path) const {
	const std::string want = "\nF\t" + path;
	for (size_t pos = text.find(want); pos != std::string::npos; pos = text.find(want, pos + 1)) {
		const size_t end = pos + want.size();
		if ((end < text.size()) && (text[end] != '\t') && (text[end] != '\n')) continue;
		// the last entry whose files start at this line or before it
		auto after = std::upper_bound(list.begin(), list.end(), pos + 1, [](size_t at, const xRow& row) {return at < row.files;});
		if ((after != list.begin()) && (pos + 1 < (after - 1)->end)) return int(after - list.begin()) - 1;
	}
	return -1;
}

std::string zxdbList::machineName(int id) const {
	return ((id > 0) && ((size_t)id < machines.size())) ? machines[id] : std::string();
}

std::string zxdbList::genreName(int id) const {
	return ((id > 0) && ((size_t)id < genres.size())) ? genres[id].name : std::string();
}

// ------------------------------------------------------------------ the search

// ZXDB's machinetypes; one that runs on two kinds is in both
static bool zx_machine_fits(int id, int want) {
	switch (want) {
		case ZXM_48: return (id >= 1) && (id <= 4);
		case ZXM_128: return (id == 4) || (id == 5) || ((id >= 7) && (id <= 10));
		case ZXM_PENTAGON: return (id == 14) || (id == 15) || (id == 31);	// Scorpion and ATM too
		case ZXM_EVO: return id == 25;
		case ZXM_NEXT: return id == 27;
		case ZXM_TIMEX: return (id >= 11) && (id <= 13);
		default: return true;
	}
}

// How well a title takes the words, the least the best: 0 it is them, 1 it starts with
// them, 2 a word of it starts with each, 3 each is somewhere in it, 4 not all are there
static int zx_title_fit(const std::string& title, const std::string& fold, const std::string& squeezed, const std::vector<std::string>& words) {
	if (title == fold) return 0;
	if (!title.compare(0, fold.size(), fold)) return 1;
	int res = 2;
	for (const std::string& word : words) {
		if (title.find(word) != std::string::npos) continue;	// with its space: a word's start
		if ((word.size() > 3) && (title.find(word.c_str() + 1) != std::string::npos)) res = 3;
		else {res = 4; break;}
	}
	if (res < 3) return res;
	// "rtype" for "R-Type", "head over heels" for "HeadOverHeels"
	if (squeezed.size() > 2) {
		const std::string own = zx_squeeze(title);
		if (own == squeezed) return 0;
		if (!own.compare(0, squeezed.size(), squeezed)) return 1;
	}
	return res;
}

std::vector<int> zxdbList::find(const zxdbQuery& query) const {
	const std::string fold = zxdb_fold(query.text);
	const std::string squeezed = zx_squeeze(fold);
	std::vector<std::string> words;
	for (size_t pos = 0; pos < fold.size();) {
		size_t end = fold.find(' ', pos + 1);
		if (end == std::string::npos) end = fold.size();
		words.push_back(fold.substr(pos, end - pos));
		pos = end;
	}
	std::vector<int> res;
	std::vector<unsigned char> fit(list.size());
	// only punctuation typed: nothing has it
	if (words.empty() && (query.text.find_first_not_of(' ') != std::string::npos)) return res;
	for (size_t i = 0; i < list.size(); i++) {
		const xRow& row = list[i];
		if (!zx_machine_fits(row.entry.machine, query.machine)) continue;
		if (query.group) {
			const size_t genre = (size_t)row.entry.genre;
			if ((genre >= genres.size()) || (genres[genre].group != query.group)) continue;
		}
		int best = 0;
		if (!words.empty()) {
			best = zx_title_fit(row.title, fold, squeezed, words);
			for (size_t at = 0; (best > 0) && (at < row.names.size());) {
				const size_t bar = row.names.find('|', at);
				best = std::min(best, zx_title_fit(row.names.substr(at, bar - at), fold, squeezed, words));
				at = bar + 1;
			}
			// the rest of the words: people and the year
			if (best == 4) {
				bool all = true;
				for (const std::string& word : words) {
					const bool year = row.entry.year && (std::to_string(row.entry.year) == word.c_str() + 1);
					if (year || (row.title.find(word) != std::string::npos) || (row.names.find(word) != std::string::npos)
						|| (row.people.find(word) != std::string::npos)) continue;
					all = false;
					break;
				}
				if (!all) continue;
			}
		}
		fit[i] = (unsigned char)best;
		res.push_back((int)i);
	}
	// the list is by title already
	std::stable_sort(res.begin(), res.end(), [&](int a, int b) {
		if (fit[a] != fit[b]) return fit[a] < fit[b];
		return list[a].entry.votes > list[b].entry.votes;
	});
	return res;
}

// ------------------------------------------------------------------ the files

std::string zxdb_local(const std::string& path) {
	std::string res;
	for (size_t pos = 0; pos < path.size();) {
		size_t end = path.find('/', pos);
		if (end == std::string::npos) end = path.size();
		std::string name = path.substr(pos, end - pos);
		pos = end + 1;
		if (name.empty()) continue;
		if ((name == ".") || (name == "..")) return std::string();
		for (char& ch : name)
			if (((unsigned char)ch < 32) || std::strchr("<>:\"\\|?*", ch)) ch = '_';
		// Windows drops a dot or a space at the end, and AUX.zip is a port there
		if ((name.back() == '.') || (name.back() == ' ')) name.back() = '_';
		std::string stem = name.substr(0, name.find('.'));
		while (!stem.empty() && (stem.back() == ' ')) stem.pop_back();
		stem.erase(0, stem.find_first_not_of(' '));
		for (char& ch : stem)
			if ((ch >= 'a') && (ch <= 'z')) ch -= 32;
		static const char* ports[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$", "CLOCK$"};
		bool port = false;
		if (!stem.compare(0, 3, "COM") || !stem.compare(0, 3, "LPT")) {
			const std::string num = stem.substr(3);		// a superscript one too
			port = ((num.size() == 1) && (num[0] >= '0') && (num[0] <= '9')) || (num == "\xc2\xb9") || (num == "\xc2\xb2") || (num == "\xc2\xb3");
		}
		for (const char* one : ports) port |= (stem == one);
		if (port) name = "_" + name;
		if (!res.empty()) res += '/';
		res += name;
	}
	return res;
}

std::string zxdb_escape(const std::string& txt) {
	std::string res;
	for (char ch : txt) {
		const bool plain = ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z')) || ((ch >= '0') && (ch <= '9'))
			|| (ch && std::strchr("/-_.~", ch));
		if (plain) {
			res += ch;
		} else {
			char hex[4];
			std::snprintf(hex, sizeof(hex), "%%%02X", (unsigned char)ch);
			res += hex;
		}
	}
	return res;
}

std::string zxdb_url(const std::string& path) {
	return ZXDB_HOST + zxdb_escape(path);
}

std::string zxdb_page(int id) {
	return ZXDB_HOST "/entry/" + std::to_string(id);
}

std::string zxdb_map(const std::string& map) {
	return "https://maps.speccy.cz/map.php?id=" + zxdb_escape(map);
}
