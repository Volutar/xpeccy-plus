#pragma once

// The slide show's pictures: which one is next, asked for from ZXArt (zxart.h) one request at a
// time and kept on the disk. No window, no timer and no network here: the owner makes the
// requests and says when the next picture is due (emw_slides.cpp).

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "zxart.h"
#include "zxpic.h"

#define SLIDE_FILE_MAX	0x10000		// a picture's bytes, more than any has

class xSlides {
	public:
		explicit xSlides(const QString& cache) : folder(cache) {}	// library_cache()
		void start(const zxartWant& want);	// its first picture is asked for at once
		void stop();
		void go(int by);			// 1 or -1; the picture comes by show()
		void stay();				// the one shown stays: none is due
		bool running() const {return on;}
		bool waits() const {return on && waiting;}	// a picture is due and not here yet
		// the owner's. ask: this address, and answer() with what came; none before that
		std::function<void(const std::string& url, bool list)> ask;
		std::function<void(const zxartPic& about, const xZxPic& pic)> show;
		std::function<void(const QString& why)> lost;	// the site is out of reach: on with the pictures kept
		std::function<void(const QString& why)> end;	// nothing to show: it has stopped
		// http: the server's code, 0 when there was no answer; list as in ask(), unpacked
		void answer(bool ok, int http, const QByteArray& data, const QString& err);
	private:
		QString folder;
		zxartWant want;
		bool on = false;
		bool waiting = false;
		bool asking = false;
		int asked = 0;			// the picture on its way by its id, 0: a list
		bool more = false;		// the site may have others
		bool offline = false;
		int next = 0;			// of the next page
		int dry = 0;			// random pages with nothing new, in a row
		int bad = 0;			// files that were no picture, in a row
		bool failed = false;		// the last picture did not come
		QString gone;			// why the site is not asked
		int at = 0;			// the one shown, or due
		int shown = 0;			// by its id, 0: none yet
		std::vector<zxartPic> pics;
		std::vector<zxartPic> pool;	// an author's, till they are all here
		std::set<int> seen;
		std::map<int, QByteArray> bytes;	// by id: a few of the last
		std::deque<int> order;		// ...the oldest first
		void work();
		void page(const QByteArray& data);
		void file(const QByteArray& data);
		void drop(int idx);
		void leave(const QString& why);
		void keep(int id, const QByteArray& data);
		QString place(const zxartPic& pic) const;
		QByteArray have(const zxartPic& pic);
};

// "Don't Pass - Gas13, 2000"
QString slide_name(const zxartPic& pic);
