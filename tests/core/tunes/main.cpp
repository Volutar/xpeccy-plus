// The slide show's music: ZXArt's answers and which tune is next (src/xcore/tunes.cpp), then a tune
// played over a held level by a callback of the test's own (src/xcore/tune.cpp), damaged ones too.
#include <QByteArray>
#include <QFile>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <thread>
#include <vector>

#include <ogg/ogg.h>

#include "../../../src/xcore/download.h"
#include "../../../src/xcore/tunes.h"
#include "../../../src/xcore/tune.h"

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

bool dl_local_http(const std::string&) {return false;}		// zxart.cpp's: the site itself

static QByteArray tune(int id, const char* file = nullptr) {
	const std::string num = std::to_string(id);
	return QByteArray::fromStdString("{\"id\":" + num + ",\"title\":\"Tune &amp; " + num + "\",\"authors\":[{\"name\":\"A\"},{\"name\":\"B\"}],\"year\":\"2008\",\"mp3Url\":\""
		+ (file ? std::string(file) : "https://music.zxart.ee/music/" + num + "_A_Tune_.ogg") + "\"}");
}

static void answers() {
	zxartTune got;
	std::string err;
	check("a tune's answer", zxart_tune(tune(417023).toStdString(), &got, &err) && (got.id == 417023) && (got.year == 2008)
		&& (got.url == "https://music.zxart.ee/music/417023_A_Tune_.ogg") && (zxart_caption(got.title, got.authors, got.year) == "Tune & 417023 - A, B, 2008"));
	check("...from another address: only the file's name is taken", zxart_tune(tune(5, "http://evil.example/x/5_t.ogg").toStdString(), &got, &err)
		&& (got.url == "https://music.zxart.ee/music/5_t.ogg"));
	check("...one we cannot play", zxart_tune(tune(5, "https://zxart.ee/file/id:5_audio/filename:a.mp3").toStdString(), &got, &err) && (got.id == 5) && got.url.empty());
	bool none = true;
	for (const char* file : {"", "5_t.mp3", "6_t.ogg", "5_t.ogg?x=1", "5_..\\\\t.ogg", "5_t.ogg/", "5_a b.ogg", "5_t.ogg\\n"})
		none = none && (!zxart_tune(tune(5, file).toStdString(), &got, &err) || got.url.empty());
	for (const char* bad : {"", "[]", "{}", "<html>", "{\"id\":\"5\",\"mp3Url\":\"5_t.ogg\"}", "{\"id\":5,\"mp3Url\":7}", "null"})
		none = none && !zxart_tune(bad, &got, &err);
	check("...of nonsense", none);
	bool json = true;
	for (int i = ZXMUS_BEST; i < ZXMUS_COUNT; i++) json = json && (zxart_tune_body(i).find("{\"criteria\":{\"minRating\":4") == 0) && (zxart_tune_body(i).substr(zxart_tune_body(i).size() - 2) == "}}");
	check("the requests", json && (zxart_tune_url() == "https://zxart.ee/radio/?action=next-tune"));
}

struct Radio {
	xTunes src;
	std::string url;
	bool post = false;
	std::vector<int> played;
	int lost = 0;
	Radio() {
		src.ask = [this](const std::string& to, const std::string& body) {
			if (!url.empty()) check("one request at a time", false);
			url = to;
			post = !body.empty();
		};
		src.play = [this](const zxartTune& about, const QByteArray&) {played.push_back(about.id);};
		src.lost = [this](const QString&) {lost++;};
		src.start(ZXMUS_BEST);
	}
	void give(const QByteArray& data) {
		url.clear();
		src.answer(true, 200, data, QString());
	}
	void fail(int http) {
		url.clear();
		src.answer(false, http, QByteArray(), "no");
	}
	void bring(int id) {			// both answers
		give(tune(id));
		give("OggS");
	}
};

static void order() {
	const size_t much = 5 << 20, few = 100 << 10;
	Radio r;
	r.src.beat(false, 0);
	check("which tune, by a POST", r.post && !r.url.empty());
	r.give(tune(1));
	check("...then the tune", !r.post && (r.url == "https://music.zxart.ee/music/1_A_Tune_.ogg"));
	r.give("OggS");
	r.src.beat(false, 0);
	check("...and it is played", r.played == std::vector<int>({1}));
	r.src.beat(true, much);
	check("nothing is asked for while much is left", r.url.empty());
	r.src.beat(true, few);
	r.bring(2);
	r.src.beat(true, few);
	check("the next one is here before the end, and waits", r.url.empty() && (r.played.size() == 1));
	r.src.beat(false, 0);
	check("...till the end", r.played.size() == 2);
	r.src.skip();
	r.src.beat(true, much);
	check("another one is wanted: asked for at once", !r.url.empty());
	r.bring(3);
	r.src.beat(true, much);
	check("...and does not wait for the end", r.played.size() == 3);
	r.src.beat(true, much);
	check("...once", r.url.empty());
	r.src.beat(true, few);
	r.give(tune(2));
	check("one played already is not downloaded", r.url.empty());
	r.src.beat(true, few);
	r.give(tune(2));
	r.src.beat(true, few);
	r.give(tune(2));
	check("...unless the site has no other", !r.url.empty() && !r.post);
	r.fail(404);
	r.src.beat(true, few);
	r.fail(0);
	r.src.beat(true, few);
	r.give("<html>");
	check("three failures in a row: no more music", (r.lost == 1) && !r.src.running());
	r.src.beat(false, 0);
	check("...and no requests", r.url.empty());
	Radio rec;
	for (int i = 0; i < 9; i++) {
		rec.src.beat(false, 0);
		rec.give(tune(5, "https://zxart.ee/file/id:5_audio/filename:a.mp3"));
	}
	check("tunes we cannot play are passed by", rec.src.running() && !rec.lost && rec.url.empty());
	rec.src.beat(false, 0);
	rec.give(tune(5, ""));
	check("...but not for ever", rec.lost == 1);
	Radio bad;
	int files = 0;
	for (int i = 1; (i < 20) && bad.src.running(); i++) {
		bad.src.beat(false, 0);
		bad.bring(i);
		bad.src.beat(false, 0);
		files++;
		if (i != 2) bad.src.damaged();
	}
	check("damaged ones: three in a row end the music, a good one between counts them anew", (files == 5) && (bad.lost == 1));
	Radio busy;
	busy.src.beat(false, 0);
	busy.fail(503);
	check("a busy site is not asked again", (busy.lost == 1) && !busy.src.running());
	Radio end;
	end.src.beat(false, 0);
	end.src.stop();
	end.give(tune(1));
	end.src.beat(false, 0);
	check("stopped: an answer changes nothing", end.url.empty() && end.played.empty() && !end.lost);
}

#define RATE	48000
#define BLOCK	240
#define LEVEL	9000

static int level = 0;			// the machine's, held

static std::string file(const char* name) {
	QFile f(QString(TUNE_FILES "/") + name);
	return f.open(QFile::ReadOnly) ? f.readAll().toStdString() : std::string();
}

// what is heard till the tune's end and a while after, at most secs; ten times faster than time goes
static std::vector<short> hear(xTune& tune, double secs, double stopAt = 1e9, int rate = RATE) {
	std::vector<short> res;
	short buf[BLOCK * 2];
	int after = RATE / 2;
	while ((after > 0) && (res.size() < secs * RATE)) {
		for (short& one : buf) one = short(level);
		tune_mix(buf, BLOCK, rate, 100);
		for (int i = 0; i < BLOCK; i++) res.push_back(buf[i * 2]);
		if (res.size() > stopAt * RATE) tune.stop();
		if (!tune.plays()) after -= BLOCK;
		if (!(res.size() % (BLOCK * 32))) std::this_thread::sleep_for(std::chrono::milliseconds(16));
	}
	return res;
}

// the tune's own part: where it is loud around zero
static void look(const std::vector<short>& in, double* secs, double* freq, int* peak) {
	size_t from = 0, to = 0;
	int ups = 0;
	*peak = 0;
	for (size_t i = 1; i < in.size(); i++) {
		if ((in[i - 1] < 0) && (in[i] >= 0)) {
			if (!from) from = i;
			else ups++;
			to = i;
		}
		*peak = std::max(*peak, std::abs((int)in[i]));
	}
	*secs = double(to - from) / RATE;
	*freq = *secs ? ups / *secs : 0;
}

// all but the sine of 1 kHz in a second from the middle, in dB under it
static double dirt(const std::vector<short>& in, int rate) {
	const double w = 2 * 3.14159265358979323846 * 1000 / rate;
	const size_t from = rate / 2;
	double s = 0, c = 0, all = 0;
	for (int i = 0; i < rate; i++) {
		s += in[from + i] * std::sin(w * i);
		c += in[from + i] * std::cos(w * i);
		all += double(in[from + i]) * in[from + i];
	}
	const double sine = (s * s + c * c) * 2 / rate;
	return 10 * std::log10((all - sine) / sine + 1e-12);
}

// the pages' checksums as they should be, else the damage is thrown out with the page
static void sums(std::string* ogg) {
	unsigned char* at = (unsigned char*)&(*ogg)[0];
	for (size_t pos = ogg->find("OggS"); (pos != std::string::npos) && (pos + 27 <= ogg->size()); pos = ogg->find("OggS", pos + 4)) {
		const size_t head = 27 + at[pos + 26];
		size_t body = 0;
		if (pos + head > ogg->size()) return;
		for (size_t i = 27; i < head; i++) body += at[pos + i];
		if (pos + head + body > ogg->size()) return;
		ogg_page page = {at + pos, (long)head, at + pos + head, (long)body};
		ogg_page_checksum_set(&page);
	}
}

static void plays() {
	xTune t;
	double secs, freq;
	int peak;
	level = LEVEL;
	std::vector<short> got = hear(t, 0.1);
	check("no tune: the machine's sound as it was", std::count(got.begin(), got.end(), LEVEL) == (long)got.size());
	level = 0;
	t.play(file("sine44.ogg"), RATE);
	got = hear(t, 20);
	look(got, &secs, &freq, &peak);
	std::printf("44100 stereo: %.3f s of %.2f Hz, peak %d\n", secs, freq, peak);
	t.play(file("sine44.ogg"), 44100);
	const double own = dirt(hear(t, 20, 1e9, 44100), 44100), other = dirt(got, RATE);
	std::printf("all but the sine: %.1f dB at the tune's rate, %.1f dB at another\n", own, other);
	check("...as clean as at its own rate", (own < -45) && (other < own + 1));
	check("a tune at another rate: its length and pitch", (secs > 1.95) && (secs < 2.05) && (std::fabs(freq - 1000) < 0.1) && !t.failed());
	t.play(file("mono22.ogg"), RATE);
	look(hear(t, 20), &secs, &freq, &peak);
	std::printf("22050 mono: %.2f s of %.1f Hz\n", secs, freq);
	check("...mono", (secs > 0.95) && (secs < 1.05) && (std::fabs(freq - 1000) < 2));
	t.play(file("sine44.ogg") + file("mono22.ogg"), RATE);
	look(hear(t, 20), &secs, &freq, &peak);
	check("two in one file", (secs > 2.9) && (secs < 3.05) && (std::fabs(freq - 1000) < 4));
	level = LEVEL;
	t.play(file("sine44.ogg"), RATE);
	got = hear(t, 20, 1);
	look(got, &secs, &freq, &peak);
	int jump = 0;
	for (size_t i = 1; i < got.size(); i++) jump = std::max(jump, std::abs(got[i] - got[i - 1]));
	std::printf("stopped: %.2f s, the largest step %d\n", secs, jump);
	check("stopped: it fades with no click, the machine's level is back", (secs < 1.4) && (jump < 700) && (got.back() == LEVEL));
	t.play(file("sine44.ogg"), RATE);
	hear(t, 0.5);
	t.play(file("mono22.ogg"), RATE);
	hear(t, 20);
	check("one in place of another", !t.failed());
	t.play("OggS and no more", RATE);
	hear(t, 5);
	check("no tune at all", t.failed() && !t.plays());
	t.play(std::string(), RATE);
	hear(t, 5);
	check("...an empty one", t.failed());
	t.stop();
	check("...which is forgotten", !t.failed());
	t.play(file("odd.ogg"), RATE);
	hear(t, 5);
	const bool odd = t.failed();
	t.play(file("odd.ogg"), 95999);
	hear(t, 5);
	check("...one of 95999 Hz: its table would be too large", odd && !t.failed());
	t.play(file("values.ogg"), RATE);
	hear(t, 5);
	check("...one with codebooks of eight million values", t.failed());
	t.play(file("book.ogg"), RATE);
	hear(t, 5);
	check("...one with a codebook of a million entries", t.failed());
	std::string many;				// begins of streams with no end: the library reads on
	for (int i = 0; i < 150000; i++) {
		unsigned char h[27] = {'O', 'g', 'g', 'S', 0, 2};
		std::copy((char*)&i, (char*)&i + 4, h + 14);
		ogg_page page = {h, 27, h, 0};
		ogg_page_checksum_set(&page);
		many.append((char*)h, 27);
	}
	t.play(std::move(many), RATE);
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	const auto was = std::chrono::steady_clock::now();
	t.stop();
	check("stopped at once while a file is still looked through", std::chrono::steady_clock::now() - was < std::chrono::milliseconds(500));
	int over = 0;
	std::mt19937 gen(5);
	const std::string good = file("sine44.ogg");
	for (int i = 0; i < 30; i++) {
		std::string bad = good;
		for (int n = 1 + int(gen() % 40); n > 0; n--) bad[gen() % ((i & 1) ? bad.size() : 4000)] = char(gen());
		if (!(i % 3)) bad.resize(gen() % bad.size());
		sums(&bad);
		t.play(std::move(bad), RATE);
		hear(t, 5);
		if (!t.plays() || t.failed()) over++;
	}
	check("thirty damaged ones, their sums put right: each comes to an end", over == 30);
	t.play(file("sine44.ogg"), RATE);		// nobody plays the output: it ends with the object
}

int main() {
	answers();
	order();
	plays();
	std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
