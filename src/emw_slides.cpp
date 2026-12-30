#include <QDesktopServices>
#include <QKeyEvent>
#include <QUrl>

#include "emulwin.h"
#include "xcore/npsync.h"
#include "xcore/sound.h"
#include "xcore/tune.h"
#include "xcore/tunes.h"
#include "xgui/slidewin.h"

// THE SLIDE SHOW
//
// ZXArt's pictures (xcore/slides.h) one after another in the view a screen file is shown by
// (viewPicture): the machine stands still under it and goes on as the show ends.

#define SLIDE_LOOK	50	// ms between two looks at a request
#define SLIDE_GAP	300	// ms from the end of one to the next
#define SLIDE_SAY	3.0	// s "paused" is shown with no name
#define SLIDE_WAIT	15	// s for an answer
#define SLIDE_BEAT	100	// ms between two looks at the music
#define SLIDE_TUNE	8.0	// s a tune's name is shown

struct xSlideShow {
	xSlides src;
	xDownload dl;
	QString url;			// to be asked for, empty for none
	bool list = false;		// ...a list, not a picture
	bool busy = false;		// it is on its way
	QElapsedTimer since;		// the last one ended
	QTimer look;
	QTimer tick;			// the next picture is due
	bool on = false;
	bool held = false;
	bool ending = false;		// the pad's button that ends it is down
	zxartPic now;
	// the music: its own requests, but the site gets one at a time of the two
	xTune tune;
	int tuneRate = 0;		// the output's it was started at
	xTunes tunes;
	xDownload tuneDl;
	QString tuneUrl;		// to be asked for, empty for none
	bool tuneAsk = false;		// ...which tune, not the tune itself
	bool tuneBusy = false;
	QTimer beat;
	xSlideShow() : src(library_cache()) {}
	// zxart.ee gets one request at a time, with a pause after each
	bool siteFree() const {
		return (dl.status().state != DL_RUN) && !(tuneAsk && (tuneDl.status().state == DL_RUN))
			&& (!since.isValid() || (since.elapsed() >= SLIDE_GAP));
	}
};

void MainWin::slideWinShow() {
	if (np_sync_refuse()) return;
	if (!slideWin) {
		slideWin = new xSlideWin(this);
		addSatellite(slideWin);
		slideWin->start = [this]() {slidesStart();};
	}
	slideWin->showWindow();
}

bool MainWin::slidesOn() const {
	return slides && slides->on;
}

void MainWin::slidesStart() {
	if (np_sync_refuse()) return;
	if (conf.zx->flgDBG) {
		setMessage(" Close the Debugger to see the pictures ");
		return;
	}
	viewEnd();
	if (!slides) {
		slides = std::make_shared<xSlideShow>();
		xSlideShow* s = slides.get();
		s->tick.setSingleShot(true);
		s->look.setInterval(SLIDE_LOOK);
		connect(&s->look, &QTimer::timeout, this, &MainWin::slidesLook);
		connect(&s->tick, &QTimer::timeout, this, [s]() {
			if (!s->src.waits()) s->src.go(1);
		});
		s->src.ask = [s](const std::string& url, bool list) {
			s->url = QString::fromStdString(url);
			s->list = list;
			s->look.start();
		};
		s->src.show = [this](const zxartPic& about, const xZxPic& pic) {slidesShow(about, pic);};
		s->src.lost = [this, s](const QString& why) {
			xlog(XLG_NET, XLL_WARN, "slide show: %s", why.toUtf8().constData());
			setMessage(" ZXArt does not answer. The show goes on with the pictures you have. ", 5.0);
			s->tunes.stop();		// nor is it asked for tunes; the one here plays on
			s->tuneUrl.clear();
		};
		s->src.end = [this](const QString& why) {
			slidesEnd();
			viewEnd();
			shitHappens(why.toLocal8Bit().constData());
		};
		s->beat.setInterval(SLIDE_BEAT);
		connect(&s->beat, &QTimer::timeout, this, &MainWin::slidesTune);
		s->tunes.ask = [s](const std::string& url, const std::string& body) {
			s->tuneUrl = QString::fromStdString(url);
			s->tuneAsk = !body.empty();
			s->tuneDl.post = body;
			s->tuneDl.header = body.empty() ? "" : "Content-Type: application/json";
		};
		s->tunes.play = [this, s](const zxartTune& about, const QByteArray& ogg) {
			snd_wake_output();
			s->tuneRate = conf.snd.rate;
			s->tune.play(ogg.toStdString(), s->tuneRate);
			const QString name = "Music: " + zxart_caption(about.title, about.authors, about.year);
			osdLog.note(name);
			if (conf.slides.names) osdLog.show(name, SLIDE_TUNE, OSDT_TUNE);
		};
		s->tunes.lost = [this](const QString& why) {setMessage(" No more music: " + why + " ", 5.0);};
	}
	slides->on = true;
	slides->held = slides->ending = false;
	setMessage(" Loading the pictures... ", SLIDE_WAIT, OSDT_SLIDE);
	slides->src.start(slides_want());
	if (slidesOn() && conf.slides.music && conf.snd.enabled && sndPlaybackActive()) {
		slides->tunes.start(conf.slides.music);
		slides->beat.start();
	}
}

void MainWin::slidesEnd() {
	if (!slidesOn()) return;
	slides->on = false;
	slides->src.stop();
	slides->url.clear();
	slides->tick.stop();
	slides->look.stop();
	if (slides->busy || slides->tuneBusy) slides->since.start();
	if (slides->busy) slides->dl.cancel();
	slides->busy = false;
	slides->beat.stop();
	slides->tunes.stop();
	slides->tune.stop();
	slides->tuneUrl.clear();
	if (slides->tuneBusy) slides->tuneDl.cancel();
	slides->tuneBusy = false;
	osdLog.drop(OSDT_SLIDE);
	osdLog.drop(OSDT_TUNE);
}

void MainWin::slidesTune() {
	xSlideShow* s = slides.get();
	if (s->tune.plays()) {
		snd_wake_output();		// other sound settings leave it waiting for the machine
		if (s->tuneRate != conf.snd.rate) s->tunes.skip();
		if (!conf.snd.enabled) {
			s->tunes.stop();
			s->tune.stop();
			s->tuneUrl.clear();
		}
	}
	const dlStatus st = s->tuneDl.status();
	if (st.state == DL_RUN) return;
	if (s->tuneBusy) {
		s->tuneBusy = false;
		if (s->tuneAsk) s->since.start();
		s->tunes.answer(st.state == DL_DONE, st.http, s->tuneDl.take(), st.error);
	} else if (!s->tuneUrl.isEmpty()) {
		if (s->tuneAsk && !s->siteFree()) return;
		s->tuneBusy = true;
		s->tuneDl.toMemory(s->tuneUrl, s->tuneAsk ? SLIDE_WAIT : 0, s->tuneAsk ? ZXART_REL_MAX : TUNE_FILE_MAX);
		s->tuneUrl.clear();
	} else if (s->tune.failed()) {
		s->tune.stop();
		s->tunes.damaged();
	} else if (scrView.on) {		// not over the running machine, before the first picture
		s->tunes.beat(s->tune.plays(), s->tune.rest());
	}
}

void MainWin::slidesLook() {
	xSlideShow* s = slides.get();
	const dlStatus st = s->dl.status();
	if (st.state == DL_RUN) return;		// one canceled with the show before too
	if (s->busy) {
		s->busy = false;
		s->since.start();
		QString err = st.error;
		QByteArray data = s->dl.take();
		bool ok = (st.state == DL_DONE);
		if (ok && s->list) ok = zxart_unpack(&data, &err);
		s->src.answer(ok, ok ? 200 : st.http, data, err);
	} else if (s->url.isEmpty()) {
		s->look.stop();
	} else if (s->siteFree()) {
		const QString url = s->url;
		s->url.clear();
		s->busy = true;
		s->dl.header = s->list ? ZXART_PACKED : "";
		s->dl.toMemory(url, SLIDE_WAIT, s->list ? ZXART_REL_MAX : SLIDE_FILE_MAX);
	}
}

void MainWin::slidesShow(const zxartPic& about, const xZxPic& pic) {
	if (np_sync_guest()) {		// joined while it was loading
		slidesEnd();
		return;
	}
	if (conf.zx->flgDBG) {		// a breakpoint, while it was loading
		slidesEnd();
		setMessage(" Close the Debugger to see the pictures ");
		return;
	}
	slides->now = about;
	// found from the picture under ULA+, where it is a color of the palette, and for 0: the site has
	// it with nearly all pictures, so it is what stands there when nobody has said
	const bool said = about.border && (pic.scr.size() != SCR_ULAPLUS);
	viewPicture(pic, said ? about.border : -1);
	if (!slidesOn()) return;
	osdLog.drop(OSDT_SLIDE);
	osdLog.note(zxart_caption(about.title, about.authors, about.year));		// the console's line, whatever is shown
	slidesSay();
	if (!slides->held) slides->tick.start(conf.slides.secs * 1000);
}

void MainWin::slidesSay() {
	const zxartPic& pic = slides->now;
	if (conf.slides.names) osdLog.show(zxart_caption(pic.title, pic.authors, pic.year) + (slides->held ? " - paused" : ""), OSD_STAY, OSDT_SLIDE);
	else if (slides->held) osdLog.show("Slide show paused", SLIDE_SAY, OSDT_SLIDE);
}

bool MainWin::slidesHeld() const {
	return slidesOn() && scrView.on && slides->held;
}

void MainWin::slidesHold(bool hold) {
	slides->held = hold;
	syncActions();
	if (hold) {
		slides->tick.stop();
		slides->src.stay();
		slidesSay();
	} else {
		osdLog.drop(OSDT_SLIDE);
		slidesSay();
		if (!slides->src.waits()) slides->tick.start(conf.slides.secs * 1000);
	}
}

void MainWin::slidesGo(int by) {
	slides->tick.stop();		// it starts as the picture comes
	slides->src.go(by);
	if (slidesOn() && !slides->src.waits() && !slides->tick.isActive() && !slides->held)
		slides->tick.start(conf.slides.secs * 1000);	// nowhere to go back
}

// true: it was the show's
bool MainWin::slidesKey(QKeyEvent* ev) {
	if (!slidesOn() || !scrView.on || (ev->modifiers() & ~Qt::KeypadModifier)) return false;
	switch (ev->key()) {
		case Qt::Key_Left: slidesGo(-1); return true;
		case Qt::Key_Right: slidesGo(1); return true;
		case Qt::Key_Down:
			if (!slides->tunes.running()) return slides->tune.plays();	// the last one
			slides->tunes.skip();
			return true;
		case Qt::Key_Space: slidesHold(!slides->held); return true;
		case Qt::Key_Return:
		case Qt::Key_Enter:
			if (slides->now.id <= 0) return true;	// one of the disk's
			slidesHold(true);	// still there as the user comes back
			QDesktopServices::openUrl(QUrl(QString::fromStdString(zxart_pic_page(slides->now.id))));
			return true;
	}
	return false;
}

// A pad's press, by SDL's layout if it knows the pad: that one is sent both ways
bool MainWin::slidesPad(xGamepad* gp, int type, int num, int state) {
	if (!slidesOn() || !scrView.on || !padLive()) return false;
	const bool ends = (gp->known() ? JOY_CBUTTON : JOY_BUTTON) == type && num == (gp->known() ? int(SDL_CONTROLLER_BUTTON_B) : 1);
	if (ends) {			// as it goes up: held, it would be pressed in the game that goes on
		if (!state && slides->ending) {	// once its other number has gone up too
			QTimer::singleShot(0, this, [this]() {if (slidesOn()) viewClose();});
		}
		slides->ending = state;
		return true;
	}
	if (!state) return true;
	int by = 0;
	bool first = false, down = false;
	if (gp->known()) {
		if (type == JOY_CAXIS) by = (num == SDL_CONTROLLER_AXIS_LEFTX) ? state : 0;
		if (type == JOY_CAXIS) down = (num == SDL_CONTROLLER_AXIS_LEFTY) && (state > 0);
		if (type == JOY_CBUTTON) {
			down = (num == SDL_CONTROLLER_BUTTON_DPAD_DOWN);
			by = (num == SDL_CONTROLLER_BUTTON_DPAD_LEFT) ? -1 : (num == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) ? 1 : 0;
			first = (num == SDL_CONTROLLER_BUTTON_A);
		}
	} else {
		if ((type == JOY_AXIS) && !num) by = state;
		if (type == JOY_AXIS) down = (num == 1) && (state > 0);
		if (type == JOY_HAT) down = state & SDL_HAT_DOWN;
		if (type == JOY_HAT) by = (state & SDL_HAT_LEFT) ? -1 : (state & SDL_HAT_RIGHT) ? 1 : 0;
		first = (type == JOY_BUTTON) && (num == 0);
	}
	if (by) slidesGo((by < 0) ? -1 : 1);
	else if (first) slidesHold(!slides->held);
	else if (down) slides->tunes.skip();
	return true;
}
