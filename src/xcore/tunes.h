#pragma once

// The slide show's music: a random tune of ZXArt's radio after another. As xSlides (slides.h): the
// owner makes the requests and plays what comes.

#include <QByteArray>
#include <QString>
#include <deque>
#include <functional>

#include "zxart.h"

#define TUNE_FILE_MAX	(48 << 20)	// bytes; 5 MB is 3 minutes

class xTunes {
	public:
		void start(int kind);		// ZXMUS_*
		void stop();
		void skip() {left = false;}	// another one, now
		// now and then: is the last one given still played, and how much of it is not decoded yet
		void beat(bool plays, size_t rest);
		bool running() const {return on;}
		// the owner's. ask: this address, by a POST of body if there is one; then answer()
		std::function<void(const std::string& url, const std::string& body)> ask;
		std::function<void(const zxartTune& about, const QByteArray& ogg)> play;
		std::function<void(const QString& why)> lost;	// no more of them
		void answer(bool ok, int http, const QByteArray& data, const QString& err);
		void damaged();			// the one given cannot be played
	private:
		int kind = 0;
		bool on = false;
		bool asking = false;
		bool file = false;		// ...for the tune itself
		bool ready = false;		// the next one is here
		bool left = true;		// the one that plays may play to its end
		int fails = 0;			// in a row
		int broken = 0;			// tunes in a row that could not be played
		bool hurt = false;		// ...the last one given
		int twice = 0;			// answers in a row with a tune not wanted: played already, or no use
		zxartTune now;
		QByteArray data;
		std::deque<int> played;
		void fail(const QString& why, bool last);
};

// "Cosmic Police! - riskej, 2008"
QString tune_name(const zxartTune& tune);
