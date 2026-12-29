// ZXArt's answers and the list made of them (zxart.h)

#include "zxart.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <zlib.h>

#include "download.h"

#define ZXART_HOST	"https://zxart.ee"
#define ZXART_ROWS	200000		// programs; the site has 58,800
#define ZXART_GAP	20		// rows a page may lack: the site counts a few programs it does not send
#define ZXART_TEXT	200		// characters of a name
#define ZXART_FILES	100		// of a program

// another copy of the site on this computer, for tests
static const std::string& art_host() {
	static const std::string host = []() {
		const std::string own = qgetenv("XPECCY_ZXART").toStdString();
		return dl_local_http(own) ? own : std::string(ZXART_HOST);
	}();
	return host;
}

// the site's root categories; the group is the G line's (zxdb.h)
static const struct {
	int id;
	char group;
	const char* name;
} art_types[] = {
	{204819, 'd', "Demoscene"},
	{92177, 'g', "Game"},
	{244858, 'm', "Press"},
	{202588, 'c', "Compilation"},
	{551860, 'c', "Series"},
	{92183, 'p', "System software"},
	{244880, 'p', "Application"},
	{92534, 'p', "Educational"},
	{92188, 'p', "Misc"},
};

// ------------------------------------------------------------------ texts

// one line of plain text, cut to a length
static QString art_plain(const QString& text) {
	QString res = text.left(ZXART_TEXT * 4);
	res.replace("&quot;", "\"").replace("&#039;", "'").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
	for (QChar& ch : res)
		if (ch.category() == QChar::Other_Control) ch = ' ';
	res = res.simplified().left(ZXART_TEXT);
	if (!res.isEmpty() && res.at(res.size() - 1).isHighSurrogate()) res.chop(1);
	return res;
}

static QString art_text(const QJsonObject& obj, const char* key) {
	return art_plain(obj.value(QLatin1String(key)).toString());
}

static int art_num(const QJsonValue& val, int most) {
	const double num = val.toDouble();
	return ((num >= 1) && (num <= most)) ? (int)num : 0;
}

static int art_year(const QJsonObject& obj) {
	const int year = art_num(obj.value("year"), 2100);
	return (year < 1970) ? 0 : year;
}

// the titles of a few lists of {id, title}, each once
static QString art_names(const QJsonObject& obj, std::initializer_list<const char*> keys) {
	QStringList res;
	for (const char* key : keys) {
		for (const QJsonValue& one : obj.value(QLatin1String(key)).toArray()) {
			const QString name = art_text(one.toObject(), "title").replace('|', '/');
			if (!name.isEmpty() && !res.contains(name) && (res.size() < 8)) res << name;
		}
	}
	return res.join(", ");
}

static bool art_object(const std::string& json, QJsonObject* obj, std::string* err) {
	const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(json.data(), (int)json.size()));
	*obj = doc.object();
	if (doc.isObject()) return true;
	*err = "ZXArt sent something other than its data";
	return false;
}

// ------------------------------------------------------------------ the list

int zxartList::add(const std::string& json, int from, bool news, std::string* err) {
	QJsonObject obj;
	if (!art_object(json, &obj, err)) return -1;
	const QJsonValue count = obj.value("totalAmount");
	const double total = count.toDouble(-1);
	if ((obj.value("responseStatus").toString() != "success") || !count.isDouble() || (total < 0) || (total > ZXART_ROWS)) {
		*err = "ZXArt did not give the list";
		return -1;
	}
	const QJsonArray rows = obj.value("responseData").toObject().value("zxProd").toArray();
	const int lack = std::max(0, std::min(ZXART_PAGE, (int)total - from) - (int)rows.size());
	if ((lack > ZXART_GAP) || (news && lack && rows.isEmpty())) {
		*err = "ZXArt gave only a part of the list";
		return -1;
	}
	missed += lack;
	int place = from;
	for (const QJsonValue& one : rows) {
		const QJsonObject row = one.toObject();
		const int id = art_num(row.value("id"), 0x7fffffff);
		xProg prog;
		prog.title = art_text(row, "title").toStdString();
		prog.rank = news ? 0 : std::max(1, ZXART_ROWS - place++);
		if (!id || prog.title.empty()) continue;
		if ((progs.size() >= ZXART_ROWS) && !progs.count(id)) break;
		prog.year = art_year(row);
		prog.groups = art_names(row, {"groupsInfo", "publishersInfo"}).toStdString();
		prog.genre = 0;
		for (const QJsonValue& root : row.value("rootCategoriesInfo").toArray()) {
			const int cat = art_num(root.toObject().value("id"), 0x7fffffff);
			for (size_t i = 0; !prog.genre && (i < sizeof(art_types) / sizeof(*art_types)); i++)
				if (art_types[i].id == cat) prog.genre = (int)i + 1;
		}
		if (news) {			// they do not say its place: it keeps the one it has
			const auto was = progs.find(id);
			if (was != progs.end()) prog.rank = was->second.rank;
		}
		progs[id] = std::move(prog);
	}
	return (int)total;
}

std::string zxartList::text() const {
	struct xLine {
		std::string key;
		int id;
		const xProg* prog;
	};
	std::vector<xLine> lines;
	lines.reserve(progs.size());
	for (const auto& one : progs) lines.push_back({zxdb_fold(one.second.title), one.first, &one.second});
	std::sort(lines.begin(), lines.end(), [](const xLine& a, const xLine& b) {
		const int cmp = a.key.compare(b.key);
		return cmp ? (cmp < 0) : (a.id < b.id);
	});
	std::string res = "V\t1\t" + date + "\n";
	if (part != ZXART_WHOLE) res += "Z\t" + std::to_string(part) + "\t" + std::to_string(start) + "\n";
	for (size_t i = 0; i < sizeof(art_types) / sizeof(*art_types); i++)
		res += "G\t" + std::to_string(i + 1) + "\t" + art_types[i].group + "\t" + art_types[i].name + "\n";
	for (const xLine& line : lines) {
		const xProg& prog = *line.prog;
		res += "E\t" + std::to_string(line.id) + "\t" + prog.title + "\t" + (prog.year ? std::to_string(prog.year) : "")
			+ "\t\t" + (prog.genre ? std::to_string(prog.genre) : "") + "\t\t" + prog.groups + "\t\t\t" + std::to_string(prog.rank) + "\n";
	}
	return res;
}

bool zxartList::load(const std::string& data) {
	*this = zxartList();
	zxdbList list;
	std::string err;
	if (!list.load(data.data(), data.size(), &err)) return false;
	date = zxdb_date(data.data(), data.size());
	if (date.empty()) return false;
	for (int i = 0; i < list.size(); i++) {
		const zxdbEntry& ent = list.at(i);
		progs[ent.id] = {ent.title, ent.publisher, ent.year, ent.genre, ent.votes};
	}
	part = ZXART_WHOLE;
	const std::string& all = list.whole();
	const size_t pos = all.find("\nZ\t");
	if (pos != std::string::npos) {
		const char* at = all.c_str() + pos + 3;
		const size_t tab = all.find('\t', pos + 3);
		part = (std::atoi(at) == ZXART_DEMOS) ? ZXART_DEMOS : ZXART_ALL;
		start = (tab == std::string::npos) ? 0 : std::atoi(all.c_str() + tab + 1);
		if ((start < 0) || (start > ZXART_ROWS)) start = 0;
	}
	return true;
}

bool zxart_is_part(const zxdbList& list) {
	return list.whole().find("\nZ\t") != std::string::npos;
}

std::string zxart_pack(const std::string& text) {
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

// ------------------------------------------------------------------ addresses

std::string zxart_page_url(int part, int start, int days) {
	const std::string filter = days ? "zxProdAddedDays=" + std::to_string(days)
		: (part == ZXART_DEMOS) ? "zxProdCategory=" + std::to_string(art_types[0].id) : std::string("zxProdAll=1");
	return art_host() + "/api/preset:offline/language:eng/types:zxProd/export:zxProd/start:" + std::to_string(start)
		+ "/limit:" + std::to_string(ZXART_PAGE) + "/order:votes,desc/filter:" + filter + ";";
}

std::string zxart_releases_url(int id) {
	return art_host() + "/prod-releases/?id=" + std::to_string(id);
}

std::string zxart_page(int id) {
	return ZXART_HOST "/prod/" + std::to_string(id);
}

bool zxart_is_path(const std::string& path) {
	return !path.compare(0, 7, "/zxart/");
}

std::string zxart_url(const std::string& path) {
	if (!zxart_is_path(path)) return std::string();
	const bool screen = !path.compare(7, 7, "screen/");
	const size_t from = screen ? 14 : 7;
	const size_t end = path.find('/', from);
	if ((end == std::string::npos) || (end == from) || (path.find_first_not_of("0123456789", from) != end)) return std::string();
	return art_host() + (screen ? "/screenshot/id:" : "/releasefile/id:") + path.substr(from, end - from) + zxdb_escape(path.substr(end));
}

// ------------------------------------------------------------------ a program's files

// what a release is, in place of the site's own word; the original says nothing
static QString art_kind(const QString& type) {
	static const struct {const char* id; const char* name;} kinds[] = {
		{"original", ""}, {"unknown", ""}, {"rerelease", "Re-release"}, {"demoversion", "Demo version"},
		{"bugfix", "Bug fix"}, {"crack", "Crack"}, {"mod", "Modified"}, {"adaptation", "Adaptation"}, {"localization", "Translation"},
		{"corrupted", "Damaged"}, {"compilation", "Compilation"}, {"incomplete", "Incomplete"}, {"mia", "Lost"},
	};
	for (const auto& kind : kinds)
		if (type == kind.id) return kind.name;
	return type;
}

// what Xpeccy+ opens, archives too; a Hobeta file is .$c, .$b
static bool art_opens(const QString& type) {
	static const QStringList types = {"tap", "tzx", "pzx", "wav", "trd", "scl", "dsk", "udi", "fdi", "td0", "hfe", "ima", "img",
		"szx", "z80", "sna", "nex", "snx", "spg", "rzx", "scr", "rom", "bin", "zip", "gz", "7z"};
	return types.contains(type.toLower()) || ((type.size() == 2) && (type[0] == '$'));
}

// the site knows what is in the archive, and none of it is for us
static bool art_foreign(const QJsonObject& rel) {
	const QJsonArray formats = rel.value("formats").toArray();
	for (const QJsonValue& one : formats)
		if (art_opens(art_text(one.toObject(), "format"))) return false;
	return !formats.isEmpty();
}

static QString art_reason(const QString& status) {
	if (status == "insales") return "On sale: the site does not give it out";
	if (status.startsWith("forbidden")) return "Its owner does not allow downloads";
	return "The site does not give it out";
}

bool zxart_files(const std::string& json, std::vector<zxdbFile>* files, std::string* err) {
	files->clear();
	QJsonObject obj;
	if (!art_object(json, &obj, err)) return false;
	if (!obj.value("releases").isArray()) {
		*err = "ZXArt did not give the program's files";
		return false;
	}
	static const QStringList pics = {".scr", ".png", ".gif", ".img", ".jpg", ".jpeg"};	// what lib_picture() reads
	std::vector<zxdbFile> last, denied;
	zxdbFile screen;
	int best = pics.size();
	for (const QJsonValue& one : obj.value("releases").toArray()) {
		const QJsonObject rel = one.toObject();
		const int id = art_num(rel.value("id"), 0x7fffffff);
		if (!id) continue;
		for (const QJsonValue& shot : rel.value("screenshots").toArray()) {
			const int num = art_num(shot.toObject().value("id"), 0x7fffffff);
			const QString name = art_text(shot.toObject(), "fileName").replace('/', '_');
			for (int i = 0; num && (i < best); i++) {
				if (!name.endsWith(pics[i], Qt::CaseInsensitive)) continue;
				best = i;
				screen.path = "/zxart/screen/" + std::to_string(num) + "/" + name.toStdString();
				screen.screen = true;
			}
		}
		if (files->size() + last.size() + denied.size() >= ZXART_FILES) continue;
		const bool gives = rel.value("isDownloadable").toBool();
		QString name = art_text(rel, "fileName");
		if (name.isEmpty() && gives) continue;		// nothing to download
		if (name.isEmpty()) name = art_text(rel, "title");
		if (name.isEmpty()) continue;
		zxdbFile file;
		file.path = "/zxart/" + std::to_string(id) + "/" + name.replace('/', '_').toStdString();
		QStringList by, note;
		const QString who = art_names(rel, {"releaseBy"});
		const int year = art_year(rel);
		if (!who.isEmpty()) by << who;
		if (year) by << QString::number(year);
		file.release = by.join(", ").toStdString();
		const QString kind = art_kind(art_text(rel, "releaseType")), version = art_text(rel, "version");
		if (!kind.isEmpty()) note << kind;
		if (!version.isEmpty()) note << "version " + version;
		if (!gives) {
			file.denied = art_reason(art_text(rel, "prodLegalStatus")).toStdString();
			note.prepend("Not available");
		} else if (!art_opens(name.section('.', -1))) {
			file.denied = "Xpeccy+ does not open files of this type";
		}
		file.note = note.join(", ").toStdString();
		(!file.denied.empty() ? denied : art_foreign(rel) ? last : *files).push_back(file);
	}
	files->insert(files->end(), last.begin(), last.end());
	files->insert(files->end(), denied.begin(), denied.end());
	if (screen.screen) files->push_back(screen);
	return true;
}
