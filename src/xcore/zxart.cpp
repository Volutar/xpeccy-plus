// ZXArt's answers and the list made of them (zxart.h)

#include "zxart.h"

#include <algorithm>
#include <cstdlib>
#include <set>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

#include "download.h"

#define ZXART_HOST	"https://zxart.ee"
#define ZXART_MUSIC	"https://music.zxart.ee"
#define ZXART_ROWS	200000		// programs; the site has 58,800
#define ZXART_GAP	20		// rows a page may lack: the site counts a few programs it does not send
#define ZXART_TEXT	200		// characters of a name
#define ZXART_FILES	100		// of a program
#define ZXART_STORY	600		// characters of a description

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

// "&amp;", "&laquo;", "&#39;", "&#x27;"; what is not known stays
static void art_entities(QString* text) {
	static const struct {const char* name; ushort code;} known[] = {
		{"quot", '"'}, {"apos", '\''}, {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"nbsp", ' '}, {"copy", 0xa9}, {"laquo", 0xab}, {"raquo", 0xbb},
		{"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201c}, {"rdquo", 0x201d}, {"bdquo", 0x201e},
		{"hellip", 0x2026},
	};
	if (!text->contains('&')) return;
	QString res;
	for (int i = 0; i < text->size(); i++) {
		const int end = (text->at(i) == '&') ? (int)text->mid(i, 12).indexOf(';') : -1;
		const QString name = (end > 1) ? text->mid(i + 1, end - 1) : QString();
		uint code = 0;
		if (name.startsWith("#x", Qt::CaseInsensitive)) code = name.mid(2).toUInt(NULL, 16);
		else if (name.startsWith('#')) code = name.mid(1).toUInt();
		else for (const auto& one : known) if (name == one.name) code = one.code;
		if ((code < 32) || (code > 0x10ffff) || ((code >= 0xd800) && (code < 0xe000))) {
			res += text->at(i);
			continue;
		}
		if (code > 0xffff) res += QChar(QChar::highSurrogate(code));
		res += (code > 0xffff) ? QChar(QChar::lowSurrogate(code)) : QChar((ushort)code);
		i += end;
	}
	*text = res;
}

// one line of plain text, cut to a length
static QString art_plain(const QString& text) {
	QString res = text.left(ZXART_TEXT * 4);
	art_entities(&res);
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
	const QJsonValue val = obj.value("year");	// a text in some answers
	const int year = art_num(val.isString() ? QJsonValue(val.toString().toDouble()) : val, 2100);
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
		*err = "ZXArt did not send the list";
		return -1;
	}
	const QJsonArray rows = obj.value("responseData").toObject().value("zxProd").toArray();
	const int lack = std::max(0, std::min(ZXART_PAGE, (int)total - from) - (int)rows.size());
	if ((lack > ZXART_GAP) || (news && (lack > ZXART_LOST) && rows.isEmpty())) {
		*err = "ZXArt sent only a part of the list";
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
	std::string res = "V\t1\t" + date + ((base.empty() || (base == date)) ? "" : "\t" + base) + "\n";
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

// its line comes right after the date's
static size_t art_part(const std::string& text) {
	const size_t end = text.find('\n');
	return ((end != std::string::npos) && !text.compare(end + 1, 2, "Z\t")) ? end + 1 : std::string::npos;
}

bool zxartList::load(const zxdbList& list) {
	*this = zxartList();
	const std::string& all = list.whole();
	if (list.empty()) return false;
	date = zxdb_date(all.data(), all.size());
	if (date.empty()) return false;
	base = zxart_base(list);
	for (int i = 0; i < list.size(); i++) {
		const zxdbEntry& ent = list.at(i);
		progs[ent.id] = {ent.title, ent.publisher, ent.year, ent.genre, ent.votes};
	}
	part = ZXART_WHOLE;
	const size_t pos = art_part(all);
	if (pos != std::string::npos) {
		const char* at = all.c_str() + pos + 2;
		const size_t tab = all.find('\t', pos + 2);
		part = (std::atoi(at) == ZXART_DEMOS) ? ZXART_DEMOS : ZXART_ALL;
		start = (tab == std::string::npos) ? 0 : std::atoi(all.c_str() + tab + 1);
		if ((start < 0) || (start > ZXART_ROWS)) start = 0;
	}
	return true;
}

bool zxart_is_part(const std::string& text) {
	return art_part(text) != std::string::npos;
}

bool zxart_is_part(const zxdbList& list) {
	return zxart_is_part(list.whole());
}

// after the date in its line, if there was news since
std::string zxart_base(const std::string& text) {
	const std::string line = text.substr(0, text.find('\n'));
	return (std::count(line.begin(), line.end(), '\t') == 3) ? line.substr(line.rfind('\t') + 1) : zxdb_date(text.data(), text.size());
}

std::string zxart_base(const zxdbList& list) {
	return zxart_base(list.whole());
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

std::string zxart_details_url(int id) {
	return art_host() + "/prod-details/?id=" + std::to_string(id);
}

std::string zxart_story_url(int id) {
	return art_host() + "/prod-description/?id=" + std::to_string(id);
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
	const bool picture = !path.compare(7, 8, "picture/");
	const size_t from = screen ? 14 : picture ? 15 : 7;
	const size_t end = path.find('/', from);
	if ((end == std::string::npos) || (end == from) || (path.find_first_not_of("0123456789", from) != end)) return std::string();
	if (picture) return art_host() + "/file/id:" + path.substr(from, end - from);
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

// the site knows what is in the archive, and none of it is for us
static bool art_foreign(const QJsonObject& rel, bool (*opens)(const std::string&)) {
	const QJsonArray formats = rel.value("formats").toArray();
	for (const QJsonValue& one : formats)
		if (opens("." + art_text(one.toObject(), "format").toStdString())) return false;
	return !formats.isEmpty();
}

static QString art_reason(const QString& status) {
	if (status == "insales") return "It is on sale and cannot be downloaded";
	if (status.startsWith("forbidden")) return "Its owner does not allow downloads";
	return "The site does not offer it";
}

bool zxart_files(const std::string& json, bool (*opens)(const std::string& name), std::vector<zxdbFile>* files, std::string* err) {
	files->clear();
	QJsonObject obj;
	if (!art_object(json, &obj, err)) return false;
	if (!obj.value("releases").isArray()) {
		*err = "ZXArt did not send the program's files";
		return false;
	}
	static const QStringList pics = {".scr", ".png", ".gif", ".img", ".jpg", ".jpeg"};	// what lib_picture() reads, the best first
	std::vector<zxdbFile> last, denied;
	std::vector<std::vector<zxdbFile>> screens(pics.size());
	std::set<int> seen;
	for (const QJsonValue& one : obj.value("releases").toArray()) {
		const QJsonObject rel = one.toObject();
		const int id = art_num(rel.value("id"), 0x7fffffff);
		if (!id) continue;
		for (const QJsonValue& shot : rel.value("screenshots").toArray()) {
			const int num = art_num(shot.toObject().value("id"), 0x7fffffff);
			const QString name = art_text(shot.toObject(), "fileName").replace('/', '_');
			for (int i = 0; num && (i < pics.size()) && ((int)seen.size() < ZXART_FILES); i++) {
				if (!name.endsWith(pics[i], Qt::CaseInsensitive) || !seen.insert(num).second) continue;
				zxdbFile screen;
				screen.path = "/zxart/screen/" + std::to_string(num) + "/" + name.toStdString();
				screen.screen = true;
				screens[i].push_back(screen);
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
		} else if (!opens(name.toStdString())) {
			file.denied = "Xpeccy+ does not open files of this type";
		}
		file.note = note.join(", ").toStdString();
		(!file.denied.empty() ? denied : art_foreign(rel, opens) ? last : *files).push_back(file);
	}
	files->insert(files->end(), last.begin(), last.end());
	files->insert(files->end(), denied.begin(), denied.end());
	for (const auto& kind : screens) files->insert(files->end(), kind.begin(), kind.end());
	return true;
}

// ------------------------------------------------------------------ what is said of a program

// the text of a page: no tags, an empty line where a block begins or ends
static QString art_unhtml(const QString& from) {
	static const QStringList blocks = {"p", "br", "li", "ul", "ol", "div", "tr", "table", "h1", "h2", "h3", "h4", "h5", "h6"};
	QString res;
	for (int i = 0; i < from.size();) {
		int at = i + 1;
		const bool close = (from.at(i) == '<') && (at < from.size()) && (from.at(at) == '/');
		if (close) at++;
		if ((from.at(i) != '<') || (at >= from.size()) || !(from.at(at).isLetter() || (from.at(at) == '!'))) {
			res += from.at(i++);
			continue;
		}
		int end = (int)from.indexOf('>', at);
		if (end < 0) break;			// cut in the middle of a tag
		QString name;
		while ((at < end) && from.at(at).isLetterOrNumber()) name += from.at(at++).toLower();
		if (blocks.contains(name)) res += "\n\n";
		else if ((name == "td") || (name == "th")) res += ' ';
		else if (!close && ((name == "style") || (name == "script"))) {
			end = (int)from.indexOf("</" + name, end, Qt::CaseInsensitive) - 1;	// what is in them is no text
			if (end < 0) break;
		}
		i = end + 1;
	}
	return res;
}

// paragraphs of plain text, a line each, cut at a word
static std::string art_story(const QString& from, bool html) {
	static const QRegularExpression gap("\\n\\s*\\n");
	QString text = from.left(ZXART_STORY * 200);
	if (html) text = art_unhtml(text);
	art_entities(&text);
	text.remove('\r');
	QStringList res;
	for (const QString& part : text.split(gap)) {
		QString line = part;
		for (QChar& ch : line)
			if (ch.category() == QChar::Other_Control) ch = ' ';
		line = line.simplified();
		if (!line.isEmpty()) res << line;
	}
	text = res.join('\n');
	if (text.size() > ZXART_STORY) {
		text = text.left(qMax(ZXART_STORY / 2, (int)text.lastIndexOf(' ', ZXART_STORY)));
		if (text.at(text.size() - 1).isHighSurrogate()) text.chop(1);
		text += "...";
	}
	return text.toStdString();
}

// the name stands in the text as a word of its own
static bool art_names_it(const QString& text, const QString& name) {
	auto letter = [&text](int at) {return (at >= 0) && (at < text.size()) && text.at(at).isLetterOrNumber();};
	for (int at = (int)text.indexOf(name); at >= 0; at = (int)text.indexOf(name, at + 1))
		if (!letter(at - 1) && !letter(at + (int)name.size())) return true;
	return false;
}

bool zxart_details(const std::string& json, zxartAbout* about, std::string* err) {
	QJsonObject obj;
	*about = zxartAbout();
	if (!art_object(json, &obj, err)) return false;
	if (!obj.value("h1").isString()) {
		*err = "ZXArt did not send the program's description";
		return false;
	}
	const QString head = art_text(obj, "h1");
	QStringList lines, by;
	if (!head.isEmpty()) lines << head;
	for (const QString& name : art_names(obj, {"authors"}).split(", "))
		if (!name.isEmpty() && !art_names_it(head, name)) by << name;
	if (!by.isEmpty()) lines << "By " + by.join(", ");
	const QJsonObject party = obj.value("party").toObject();
	const QString where = art_text(party, "title"), compo = art_text(party, "compoLabel");
	const int place = art_num(party.value("place"), 999);
	if (!where.isEmpty() && (place || !head.contains(where)))
		lines << where + (compo.isEmpty() ? QString() : ", " + compo) + (place ? QString(": place %0").arg(place) : QString());
	about->text = lines.join('\n').toStdString();
	about->story = art_story(obj.value("generatedDescription").toString(), true);
	about->more = obj.value("tabs").toObject().value("hasDescription").toBool();
	return true;
}

bool zxart_story(const std::string& json, std::string* story, std::string* err) {
	QJsonObject obj;
	story->clear();
	if (!art_object(json, &obj, err)) return false;
	*story = art_story(obj.value("description").toString(), obj.value("htmlDescription").toBool());
	return true;
}

// ------------------------------------------------------------------ pictures

bool zxart_unpack(QByteArray* data, QString* err) {
	if (!data->startsWith("\x1f\x8b")) return true;	// the server did not pack it
	std::string text;
	if (!zxdb_unpack(data->toStdString(), &text, ZXART_MAX)) {
		*err = "ZXArt's answer is damaged";
		return false;
	}
	*data = QByteArray::fromStdString(text);
	return true;
}

QString zxart_caption(const std::string& title, const std::string& authors, int year) {
	QString res = QString::fromStdString(title);
	if (!authors.empty()) res += (res.isEmpty() ? "" : " - ") + QString::fromStdString(authors);
	if (year) res += QString(", %0").arg(year);
	return res;
}

// the site's formats we show (zxpic.h), and the extension each is kept with
static const struct {
	const char* type;
	const char* ext;
} art_pics[] = {
	{"standard", ".scr"}, {"ulaplus", ".scr"}, {"monochrome", ".scr"}, {"timex81", ".scr"}, {"attributes", ".atr"},
	{"gigascreen", ".img"}, {"chr$", ".ch$"}, {"mlt", ".mlt"}, {"mc", ".mc"},
};

bool zxartWant::fits(const zxartPic& pic) const {
	return (pic.rating >= rating) && (!from || (pic.year >= from)) && (!to || (pic.year && (pic.year <= to)));
}

std::string zxart_pics_url(const zxartWant& want, int start, int limit) {
	const std::string part = "&start=" + std::to_string(start) + "&limit=" + std::to_string(limit);
	if (want.author)
		return art_host() + "/pictures-data/?action=picturesByElement&elementId=" + std::to_string(want.author) + part + "&sortColumn=votes&sortDir=desc";
	std::string res = art_host() + "/picture-search/?rating=" + QString::number(want.rating).toStdString();
	if (want.from) res += "&startYear=" + std::to_string(want.from);
	if (want.to) res += "&endYear=" + std::to_string(want.to);
	static const char* const orders[ZXPO_COUNT] = {"&sortParameter=votes&sortOrder=rand", "&sortParameter=votes&sortOrder=desc", "&sortParameter=year&sortOrder=asc"};
	return res + orders[want.order] + part;
}

static QStringList art_authors(const QJsonObject& row) {
	QStringList names;
	for (const QJsonValue& one : row.value("authors").toArray()) {
		const QString name = art_text(one.toObject(), "name");
		if (!name.isEmpty() && !names.contains(name) && (names.size() < 8)) names << name;
	}
	return names;
}

int zxart_pics(const std::string& json, std::vector<zxartPic>* pics, int* got, std::string* err) {
	QJsonObject obj;
	*got = 0;
	if (!art_object(json, &obj, err)) return -1;
	// a search's answer, or an author's
	const bool search = obj.contains("totalAmount");
	const QJsonValue count = obj.value(search ? "totalAmount" : "total");
	const QJsonValue list = obj.value(search ? "pictures" : "items");
	if (!count.isDouble() || (count.toDouble() < 0) || (count.toDouble() > ZXART_ROWS) || !list.isArray()) {
		*err = "ZXArt did not send the pictures";
		return -1;
	}
	const QJsonArray rows = list.toArray();
	*got = std::min(ZXART_PICS, (int)rows.size());
	for (int i = 0; i < *got; i++) {
		const QJsonObject row = rows.at(i).toObject();
		const QString type = row.value("type").toString();
		const char* ext = nullptr;
		for (const auto& one : art_pics) if (type == one.type) ext = one.ext;
		zxartPic pic;
		pic.id = art_num(row.value("id"), 0x7fffffff);
		pic.file = art_num(row.value("fileId"), 0x7fffffff);
		if (!ext || !pic.id || !pic.file) continue;
		pic.title = art_text(row, "title").toStdString();
		const QStringList names = art_authors(row);
		pic.authors = names.join(", ").toStdString();
		pic.year = art_year(row);
		pic.rating = row.value("votes").toDouble();
		const QJsonValue border = row.value("pictureBorder");
		pic.border = art_num(border.isString() ? QJsonValue(border.toString().toDouble()) : border, 7);
		// a name of ours: the site's says nothing when the file is the only thing at hand
		// 255 bytes at most on Linux, and a letter may take three
		QString name = QString::fromStdString(pic.title).left(48).trimmed();
		if (!names.isEmpty()) name = names.first().left(24).trimmed() + " - " + name;
		if (pic.year) name += QString(" (%0)").arg(pic.year);
		name.replace('/', '_');
		pic.path = "/zxart/picture/" + std::to_string(pic.file) + "/" + name.toStdString() + ext;
		pics->push_back(pic);
	}
	return (int)count.toDouble();
}

std::string zxart_pic_page(int id) {
	return ZXART_HOST "/picture/" + std::to_string(id);
}

std::string zxart_authors_url(const std::string& name) {
	return art_host() + "/entity-lookup/?types=author,authorAlias&query=" + zxdb_escape(name);
}

bool zxart_authors(const std::string& json, std::vector<zxartAuthor>* list, std::string* err) {
	QJsonObject obj;
	if (!art_object(json, &obj, err)) return false;
	if (!obj.value("items").isArray()) {
		*err = "ZXArt did not send the authors";
		return false;
	}
	for (const QJsonValue& one : obj.value("items").toArray()) {
		zxartAuthor who;
		who.id = art_num(one.toObject().value("id"), 0x7fffffff);
		who.name = art_text(one.toObject(), "title").toStdString();
		if (who.id && !who.name.empty() && (list->size() < 50)) list->push_back(who);
	}
	return true;
}

// ------------------------------------------------------------------ music

std::string zxart_tune_url() {
	return art_host() + "/radio/?action=next-tune";
}

// as the site's own stations ask
std::string zxart_tune_body(int kind) {
	static const char* const more[ZXMUS_COUNT] = {
		"", "",
		",\"prodCategoriesInclude\":[204819]",
		",\"prodCategoriesInclude\":[92177]",
		",\"formatGroupsInclude\":[\"ay\",\"aycovox\",\"aydigitalay\",\"ts\",\"aynext\"]",
		",\"formatGroupsInclude\":[\"beeper\",\"aybeeper\"]",
		",\"formatGroupsInclude\":[\"digitalbeeper\",\"tsfm\",\"fm\",\"digitalay\",\"saa\",\"gs\"]",
	};
	return std::string("{\"criteria\":{\"minRating\":4") + more[kind] + "}}";
}

bool zxart_tune(const std::string& json, zxartTune* tune, std::string* err) {
	QJsonObject obj;
	*tune = zxartTune();
	if (!art_object(json, &obj, err)) return false;
	tune->id = art_num(obj.value("id"), 0x7fffffff);
	tune->title = art_text(obj, "title").toStdString();
	tune->authors = art_authors(obj).join(", ").toStdString();
	tune->year = art_year(obj);
	// only the file's name is taken from the address, "123_Author_Title.ogg"
	const QString name = obj.value("mp3Url").toString().section('/', -1);
	static const QRegularExpression good("^[0-9]+_[A-Za-z0-9_.~%()!',+-]*\\.ogg\\z");
	if (!tune->id || !obj.value("mp3Url").isString()) {
		*err = "ZXArt did not send a tune";
		return false;
	}
	if ((name.size() > 1000) || !good.match(name).hasMatch() || !name.startsWith(QString::number(tune->id) + "_")) return true;
	const bool own = art_host() != ZXART_HOST;
	tune->url = (own ? art_host() : std::string(ZXART_MUSIC)) + "/music/" + name.toStdString();
	return true;
}
