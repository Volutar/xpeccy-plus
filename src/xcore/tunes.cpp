// The slide show's music (tunes.h)

#include "tunes.h"

#include <algorithm>

#define TUNE_AHEAD	(512 << 10)	// bytes left as the next one is asked for: some 20 s
#define TUNE_FAILS	3		// in a row, then no music
#define TUNE_PLAYED	30		// not to come again so soon
#define TUNE_TWICE	3		// ...unless there seem to be no others
#define TUNE_NO_USE	10		// answers in a row with one we cannot play

QString tune_name(const zxartTune& tune) {
	QString res = QString::fromStdString(tune.title);
	if (!tune.authors.empty()) res += (res.isEmpty() ? "" : " - ") + QString::fromStdString(tune.authors);
	if (tune.year) res += QString(", %0").arg(tune.year);
	return res;
}

void xTunes::start(int what) {
	stop();
	kind = what;
	on = (kind > ZXMUS_OFF) && (kind < ZXMUS_COUNT);
}

void xTunes::stop() {
	on = asking = file = ready = hurt = false;
	left = true;
	fails = twice = broken = 0;
	data.clear();
	played.clear();
}

void xTunes::beat(bool plays, size_t rest) {
	if (!on) return;
	if (ready && (!plays || !left)) {
		ready = false;
		left = true;
		if (!hurt) broken = 0;
		hurt = false;
		QByteArray ogg;
		ogg.swap(data);
		play(now, ogg);
	} else if (!ready && !asking && (!plays || !left || (rest < TUNE_AHEAD))) {
		asking = true;
		file = false;
		ask(zxart_tune_url(), zxart_tune_body(kind));
	}
}

void xTunes::fail(const QString& why, bool last) {
	if (!last && (++fails < TUNE_FAILS)) return;	// asked for again at the next beat
	stop();
	lost(why);
}

void xTunes::damaged() {
	hurt = true;
	if (on && (++broken >= TUNE_FAILS)) fail("ZXArt's tunes cannot be played", true);
}

void xTunes::answer(bool ok, int http, const QByteArray& got, const QString& err) {
	if (!on || !asking) return;
	asking = false;
	if (!ok) {
		fail(err, (http == 429) || (http == 503));
	} else if (!file) {
		std::string why;
		if (!zxart_tune(got.toStdString(), &now, &why)) {
			fail(QString::fromStdString(why), false);
			return;
		}
		if (now.url.empty()) {
			if (++twice >= TUNE_NO_USE) fail("ZXArt has none that can be played", true);
			return;
		}
		if ((std::find(played.begin(), played.end(), now.id) != played.end()) && (++twice < TUNE_TWICE)) return;
		twice = 0;
		asking = file = true;
		ask(now.url, std::string());
	} else if (!got.startsWith("OggS")) {
		fail("ZXArt sent no tune", false);
	} else {
		fails = 0;
		ready = true;
		data = got;
		played.push_back(now.id);
		if (played.size() > TUNE_PLAYED) played.pop_front();
	}
}
