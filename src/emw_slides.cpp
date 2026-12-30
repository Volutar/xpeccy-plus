#include <QDesktopServices>
#include <QKeyEvent>
#include <QUrl>

#include "emulwin.h"
#include "xcore/npsync.h"
#include "xgui/slidewin.h"

// THE SLIDE SHOW
//
// ZXArt's pictures (xcore/slides.h) one after another in the view a screen file is shown by
// (viewPicture): the machine stands still under it and goes on as the show ends.

#define SLIDE_LOOK	50	// ms between two looks at a request
#define SLIDE_GAP	300	// ms from the end of one to the next
#define SLIDE_SAY	3.0	// s "paused" is shown with no name
#define SLIDE_STAY	1e9	// s, a name: until the next picture
#define SLIDE_WAIT	15	// s for an answer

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
	xSlideShow() : src(library_cache()) {}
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
		s->src.lost = [this](const QString& why) {
			xlog(XLG_NET, XLL_WARN, "slide show: %s", why.toUtf8().constData());
			setMessage(" No answer from ZXArt: showing the pictures downloaded before ", 5.0);
		};
		s->src.end = [this](const QString& why) {
			slidesEnd();
			viewEnd();
			shitHappens(why.toLocal8Bit().constData());
		};
	}
	slides->on = true;
	slides->held = slides->ending = false;
	osdLog.note("Loading the pictures...", OSDT_SLIDE);	// not over the last name of the show before
	setMessage(" Loading the pictures... ", SLIDE_WAIT, OSDT_SLIDE);
	slides->src.start(slides_want());
}

void MainWin::slidesEnd() {
	if (!slidesOn()) return;
	slides->on = false;
	slides->src.stop();
	slides->url.clear();
	slides->tick.stop();
	slides->look.stop();
	if (slides->busy) slides->dl.cancel();
	slides->busy = false;
	osdLog.drop(OSDT_SLIDE);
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
		std::string text;
		bool ok = (st.state == DL_DONE);
		// (sent as it is if the server does not pack)
		if (ok && s->list && data.startsWith("\x1f\x8b")) {
			ok = zxdb_unpack(data.toStdString(), &text, ZXART_MAX);
			data = QByteArray::fromStdString(text);
			if (!ok) err = "ZXArt's answer is damaged";
		}
		s->src.answer(ok, ok ? 200 : st.http, data, err);
	} else if (s->url.isEmpty()) {
		s->look.stop();
	} else if (!s->since.isValid() || (s->since.elapsed() >= SLIDE_GAP)) {
		const QString url = s->url;
		s->url.clear();
		s->busy = true;
		s->dl.header = s->list ? "Accept-Encoding: gzip" : "";
		s->dl.toMemory(url, SLIDE_WAIT, s->list ? ZXART_REL_MAX : SLIDE_FILE_MAX);
	}
}

void MainWin::slidesShow(const zxartPic& about, const xZxPic& pic) {
	if (np_sync_guest()) {		// joined while it was loading
		slidesEnd();
		return;
	}
	slides->now = about;
	// found from the picture under ULA+, where it is a color of the palette, and for 0: the site has
	// it with nearly all pictures, so it is what stands there when nobody has said
	const bool said = about.border && (pic.scr.size() != SCR_ULAPLUS);
	viewPicture(pic, said ? about.border : -1);
	if (!slidesOn()) return;
	osdLog.drop(OSDT_SLIDE);
	osdLog.note(slide_name(about), OSDT_SLIDE);
	slidesSay();
	if (!slides->held) slides->tick.start(conf.slides.secs * 1000);
}

void MainWin::slidesSay() {
	const QString name = slide_name(slides->now);		// the console's line whatever is shown
	const bool held = slides->held;
	if (conf.slides.names) osdLog.add(held ? name + " - paused" : name, SLIDE_STAY, OSDT_SLIDE, name);
	else if (held) osdLog.add("Slide show paused", SLIDE_SAY, OSDT_SLIDE, name);
}

void MainWin::slidesHold(bool hold) {
	slides->held = hold;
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
	bool first = false;
	if (gp->known()) {
		if (type == JOY_CAXIS) by = (num == SDL_CONTROLLER_AXIS_LEFTX) ? state : 0;
		if (type == JOY_CBUTTON) {
			by = (num == SDL_CONTROLLER_BUTTON_DPAD_LEFT) ? -1 : (num == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) ? 1 : 0;
			first = (num == SDL_CONTROLLER_BUTTON_A);
		}
	} else {
		if ((type == JOY_AXIS) && !num) by = state;
		if (type == JOY_HAT) by = (state & SDL_HAT_LEFT) ? -1 : (state & SDL_HAT_RIGHT) ? 1 : 0;
		first = (type == JOY_BUTTON) && (num == 0);
	}
	if (by) slidesGo((by < 0) ? -1 : 1);
	else if (first) slidesHold(!slides->held);
	return true;
}
