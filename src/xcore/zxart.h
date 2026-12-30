#pragma once

// ZXArt's programs for the online library. The list comes with the program (library/README.md
// says how it is made), in the form of ZXDB's: zxdbList reads and searches it. What was added
// since is asked for from zxart.ee by its API and kept, with the list, in the settings folder.
// The whole list can be downloaded anew. A program's releases are asked for as it is picked.

#include <QByteArray>
#include <QString>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "xthread.h"
#include "zxdb.h"

#define ZXART_PAGE	1000		// programs in an answer
#define ZXART_MAX	(8u << 20)	// an answer unpacked; one is 270 KB
#define ZXART_LOST	3		// news the site may count and never send
#define ZXART_REL_MAX	(1 << 20)	// any other answer: releases (most under 10 KB), pictures, authors, a tune
#define ZXART_PICS	100		// pictures in an answer, the site's most; 100 KB

enum {ZXART_DEMOS = 0, ZXART_ALL, ZXART_WHOLE};	// the parts of the download; the last: it is done

// The list as it is made: answers go in, zxdbList's text comes out
class zxartList {
	public:
		bool load(const zxdbList& list);	// a list read already; false and empty for one with no programs or no day
		// Takes in one page of programs. from is how many come before it, in the site's order by
		// rating. news: a page of what was added; a new program goes last, a known one keeps its
		// place. Returns how many the site has in all pages, or -1 with err set
		int add(const std::string& json, int from, bool news, std::string* err);
		std::string text() const;
		int size() const {return (int)progs.size();}
		std::string date;	// the day up to which it has the news
		std::string base;	// the day its download began; may be empty if it is the same
		int part = ZXART_DEMOS;	// where the download goes on
		int start = 0;
		int missed = 0;		// programs the answers counted and did not have
	private:
		struct xProg {
			std::string title, groups;
			int year, genre;
			int rank;	// higher is better; written as the votes, which zxdbList sorts by
		};
		std::unordered_map<int, xProg> progs;
};

// a list kept before its download was through; text: its first lines are enough
bool zxart_is_part(const std::string& text);
bool zxart_is_part(const zxdbList& list);
// zxartList::base, or the date if it is the same; empty for a text with neither
std::string zxart_base(const std::string& text);
std::string zxart_base(const zxdbList& list);
// a page of the list; days: only what was added in so many, 0 for all
std::string zxart_page_url(int part, int start, int days);
std::string zxart_releases_url(int id);
std::string zxart_page(int id);				// the program's page, for the browser

// A program's files out of the site's answer, what can be opened first, then its screens.
// Their paths are ours, "/zxart/514822/name.zip" and "/zxart/screen/550408/name.scr": no
// address in an answer is ever used. opens: whether we open a file of this name. false with
// err set
bool zxart_files(const std::string& json, bool (*opens)(const std::string& name), std::vector<zxdbFile>* files, std::string* err);
bool zxart_is_path(const std::string& path);
std::string zxart_url(const std::string& path);		// such a path on the site, empty for a bad one

// What the site says of a program: its page's heading, who made it, the place at a party, and
// a description, plain text all. The site answers in Russian without the header
#define ZXART_ENGLISH	"X-Language: eng"
struct zxartAbout {
	std::string text;
	std::string story;	// the description
	bool more = false;	// there is one by the authors, to be asked for: in place of the site's
	std::string whole() const {return text + ((text.empty() || story.empty()) ? "" : "\n") + story;}
};
std::string zxart_details_url(int id);
std::string zxart_story_url(int id);
bool zxart_details(const std::string& json, zxartAbout* about, std::string* err);
bool zxart_story(const std::string& json, std::string* story, std::string* err);

// A header to send, and the answer that may come packed by it: unpacked here. false with err set
#define ZXART_PACKED	"Accept-Encoding: gzip"
bool zxart_unpack(QByteArray* data, QString* err);
// "Don't Pass - Gas13, 2000": a picture's or a tune's; year 0 for none
QString zxart_caption(const std::string& title, const std::string& authors, int year);

// Pictures, for the slide show. The site is asked for some of them at a time
struct zxartPic {
	int id;			// negative: one kept on the disk, its page is not known
	int file;		// its number on the site, mostly the same
	std::string title;
	std::string authors;
	int year;		// 0: not known
	double rating;
	int border;		// 0..7, -1: not known
	std::string path;	// ours: "/zxart/picture/2574/title.img", by its format
};
enum {ZXPO_RANDOM = 0, ZXPO_BEST, ZXPO_YEAR, ZXPO_COUNT};	// conf.slides.order
struct zxartWant {
	double rating = 4;	// 1..5, no less than it
	int from = 0, to = 0;	// years, 0 for any
	int order = ZXPO_RANDOM;
	int author = 0;		// 0: anyone
	bool fits(const zxartPic& pic) const;
};
// an author's are asked for without the rating and the years, best first: fits() sifts them
std::string zxart_pics_url(const zxartWant& want, int start, int limit = ZXART_PICS);
// Those of an answer that can be shown, in its order. Returns how many the site has in all,
// or -1 with err set; got: how many the answer had, for the next start
int zxart_pics(const std::string& json, std::vector<zxartPic>* pics, int* got, std::string* err);
std::string zxart_pic_page(int id);			// for the browser
struct zxartAuthor {
	int id;
	std::string name;	// a real one and a country may come after it, in brackets
};
std::string zxart_authors_url(const std::string& name);		// by a part of it
bool zxart_authors(const std::string& json, std::vector<zxartAuthor>* list, std::string* err);

// A random tune of the site's radio, rated 4 and more
enum {ZXMUS_OFF = 0, ZXMUS_BEST, ZXMUS_SCENE, ZXMUS_GAMES, ZXMUS_AY, ZXMUS_BEEPER, ZXMUS_EXOTIC, ZXMUS_COUNT};	// conf.slides.music
struct zxartTune {
	int id = 0;
	std::string title;
	std::string authors;
	int year = 0;		// 0: not known
	std::string url;	// its sound, Ogg Vorbis; empty: one we cannot play, as a recording of its author's
};
std::string zxart_tune_url();			// by a POST of the body
std::string zxart_tune_body(int kind);
bool zxart_tune(const std::string& json, zxartTune* tune, std::string* err);

// The list's download, on a thread of its own: a page at a time, with a pause between two
class zxartFeed {
	public:
		enum {
			MORE = 0,	// on from where it stopped; NEWS if nothing is left
			NEWS,		// what was added since, to a whole list only
			AGAIN,		// all of it anew; the old list stays until the new one is whole
		};
		struct xState {
			bool on = false;
			bool news = false;	// only what was added
			bool demos = false;	// they come first, and again among all
			int done = 0;
			int total = 0;		// 0: not known yet
			bool stopped = false;	// it ended by stop()
			std::string error;	// of the last one, for the user; empty if it ended well
		};
		// where the user's own list is, and the one that came with the program; UTF-8
		zxartFeed(const std::string& own, const std::string& came) : file(own), first(came) {}
		~zxartFeed();			// stopped, and waited for: a second at most
		// The user's own list, or the one that came if it was made later or the user's is a part,
		// damaged or cannot be read: true if there was a file of the user's and it was passed over
		// for the one that came. Empty for neither; err: the user's own is there and cannot be read
		bool read(zxdbList* list, std::string* err) const;
		void start(int what);
		void stop();
		xState state() const;
		std::unique_ptr<zxdbList> take();	// a newer list to show, null for none
		int pause = 1000;	// ms between two pages
		int wait = 5000;	// ...before one that failed is asked for again
	private:
		const std::string file, first;
		mutable std::mutex lock;
		xStdThread worker;
		std::atomic<bool> halt{false};
		size_t bytes = 0;	// came over the network
		xState st;
		std::unique_ptr<zxdbList> fresh;
		void run(int what);
		bool nap(int ms);
		std::string pages(zxartList* list, int what);
		bool publish(const zxartList& list, std::string* err);
};
