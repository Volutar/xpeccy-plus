#include "emulwin.h"
#include "xcore/npsync.h"
#include "xcore/vscalers.h"
#include "xcore/pacing.h"
#include "xcore/bootmenu.h"

#include <QApplication>
#include <QMenu>
#include <QGuiApplication>
#include <QScreen>
#include <QWindow>

#ifdef _WIN32
#include <windows.h>
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#endif

// mouse reports this grab (Windows raw input): by steps, and ones that give where to be
static unsigned rawRel = 0;
static unsigned rawAbs = 0;

// how long after the last read of the mouse a click still takes it
#define MOUSE_READ_NS	1000000000LL

// A hotkey's gesture, not while grabbed (but the middle click, with any modifier: a game's
// Shift held must not keep the mouse) nor in the Debugger; a click's release is not the machine's.
// Over a picture shown only what viewKeeps() lets: a click never ends it
bool MainWin::mouseGesture(int act, Qt::KeyboardModifiers mods, QPoint at) {
	if ((grabMice && (act != XMG_MCLICK)) || conf.zx->flgDBG) return false;
	// a netplay navigator's left button is its pen: a double click is two dots, not fullscreen
	if (((act == XMG_LCLICK) || (act == XMG_DBLCLICK)) && netMayPoint()) return false;
	int id = shortcut_mouse(SCG_MAIN, mouse_gesture(act, grabMice ? Qt::NoModifier : mods));
	if ((id < 0) || (scrView.on && !viewKeeps(id))) return false;
	if ((act != XMG_WHEELUP) && (act != XMG_WHEELDN)) clickResumed = true;
	gestureAt = at;
	gestureClick = true;
	xkey_press(id, true);
	xcut_release(id);
	gestureClick = false;
	dotHeld = (id == XCUT_DOTADDR) && (act == XMG_LCLICK);
	return true;
}

// The dot of the frame seen at a point of the window, a bent screen counted. False off the picture
bool MainWin::dotAt(QPointF w, QPoint* f) {
	const Video* vid = conf.zx->vid;
	const QRect pic = picRect();
	const QRect glass = glassRect(pic);
	if (pic.isEmpty() || glass.isEmpty() || (vid->vsze.x <= 0) || (vid->vsze.y <= 0)) return false;
	const qreal dpr = widgetDpr(this);
	const double px = w.x() * dpr;
	const double py = devSize().height() - w.y() * dpr;		// both rects go up
	// as the shader's warp(): about the glass's middle, the edge's shift kept past the glass
	const double gx = (px - glass.x()) * 2.0 / glass.width() - 1.0;
	const double gy = (py - glass.y()) * 2.0 / glass.height() - 1.0;
	const double cx = qBound(-1.0, gx, 1.0);
	const double cy = qBound(-1.0, gy, 1.0);
	const QPointF bend = glassBend(pic.height());
	const double x = px + cx * cy * cy * bend.x() * glass.width() / 2.0;
	const double y = py + cy * cx * cx * bend.y() * glass.height() / 2.0;
	const double u = (x - pic.x()) / pic.width();
	const double v = 1.0 - (y - pic.y()) / pic.height();
	if ((u < 0.0) || (u >= 1.0) || (v < 0.0) || (v >= 1.0)) return false;
	*f = QPoint(vid->lcut.x + int(u * vid->vsze.x), vid->lcut.y + int(v * vid->vsze.y));
	return true;
}

// The free pointer over the file menu of a TR-DOS disk (xcore/bootmenu.h)
bool MainWin::menuPoint(QPointF w, int act, int steps) {
	QPoint f;
	if (!bootmenu_on() || grabMice || conf.emu.pause || conf.zx->flgDBG || scrView.on || osdLog.isDown()) return false;
	return dotAt(w, &f) && bootmenu_point(conf.zx, f.x(), f.y(), act, steps);
}

void MainWin::mousePressEvent(QMouseEvent *ev){
	Computer* comp = conf.zx;
	const QPoint at(ev->xEventX, ev->xEventY);
	pressTaken = false;
	if (ev->button() == Qt::LeftButton) menuPress = menuClick = false;
	clickResumed = false;		// (a release lost in a switch to fullscreen: not this press's)
	dotHeld = false;
	blDrag = BLD_NONE;
	scrView.click = false;
	// the borderless window's edge: resized from it, the machine never sees the press
	if ((ev->button() == Qt::LeftButton) && blEdgePress(at, QPoint(ev->xGlobalX, ev->xGlobalY))) {
		pressTaken = true;
		clickResumed = true;
		return;
	}
	if (scrView.on && (ev->button() == Qt::LeftButton)) {
		clickResumed = true;		// its release is not the machine's
		if (mouseGesture(XMG_LCLICK, ev->modifiers(), at)) return;
		scrView.click = true;
		blArm(QPoint(ev->xGlobalX, ev->xGlobalY));
		return;
	}
	if (comp->flgDBG) {
		if (ev->button() == Qt::LeftButton) {
			calcCoords(at, ev->modifiers() & Qt::AltModifier);
		}
		ev->ignore();
	} else if (ev->button() == X_MidButton) {
		// none given: the machine's button while grabbed
		if (!mouseGesture(XMG_MCLICK, ev->modifiers(), at) && grabMice) x_mouse_press(comp, XM_MMB, 0);
	} else if (mouseGesture(mouse_button_act(ev->button()), ev->modifiers(), at)) {
		return;
	} else if ((grabMice ? ((ev->button() == Qt::LeftButton) || (ev->button() == Qt::RightButton))
			: (ev->button() == Qt::LeftButton))
			&& inputResume()) {
		clickResumed = true;	// only the resume: no fire, and its release takes no mouse
		pressTaken = true;
		if (!grabMice && !netMayPoint()) watchGrab(at);
	} else {
		switch (ev->button()) {
			case Qt::LeftButton:
				if (grabMice) {
					x_mouse_press(comp, XM_LMB, 0);
				} else if (!netMayPoint() && osdWatch.holds(QPointF(at) * widgetDpr(this))) {
					watchGrab(at);
				} else if (menuPoint(at, BMP_MOVE)) {
					menuPress = menuClick = true;	// started by the release
				} else {
					netPenPress(at);		// netplay: a stroke, if this side may draw
					blArm(QPoint(ev->xGlobalX, ev->xGlobalY));	// a drag from here moves the window
				}
				break;
			case Qt::RightButton:
				if (grabMice) {
					x_mouse_press(comp, XM_RMB, 0);
				} else {
					// opened on the press, so the release of the same button
					// lands in the menu - xRootMenu drops it (see emulwin.cpp)
					popupUserMenu(QPoint(ev->xGlobalX,ev->xGlobalY));
				}
				break;
			default: break;
		}
	}
}

// a double click: a gesture (not after a resume) or the second press
void MainWin::mouseDoubleClickEvent(QMouseEvent* ev) {
	scrView.click = false;
	// the second press on the file menu; if the first click closed the menu, this one does nothing
	if ((ev->button() == Qt::LeftButton) && menuClick) {
		if (bootmenu_on()) mousePressEvent(ev);
		else menuPress = true;		// (nor does its release)
		return;
	}
	if ((ev->button() == Qt::LeftButton) && !pressTaken && mouseGesture(XMG_DBLCLICK, ev->modifiers(), QPoint(ev->xEventX, ev->xEventY))) return;
	QWidget::mouseDoubleClickEvent(ev);
}

void MainWin::mouseReleaseEvent(QMouseEvent *ev) {
	dotHeld = false;
	if (ev->button() == Qt::LeftButton) {
		blDrag = BLD_NONE;
		watchDrop();
		if (scrView.click) {	// not if it becomes a double click
			QTimer::singleShot(QApplication::doubleClickInterval(), this, [this]() {
				if (scrView.click && scrView.on) viewHint();
				scrView.click = false;
			});
		}
	}
	// netplay: a stroke ends; one drawn by a drag takes no mouse
	const bool drew = (ev->button() == Qt::LeftButton) && netPenRelease();
	if (menuPress && (ev->button() == Qt::LeftButton)) {
		menuPress = false;
		menuPoint(QPointF(ev->xEventX, ev->xEventY), BMP_CLICK);
		return;
	}
	if (clickResumed) {
		clickResumed = false;
		return;
	}
	if (conf.emu.pause) return;
	Computer* comp = conf.zx;
	if (comp->flgDBG) {
		ev->ignore();
	} else {
		switch (ev->button()) {
			case Qt::LeftButton:
				if (grabMice) {
					x_mouse_release(comp, XM_LMB);
				} else if (!drew && !(ev->modifiers() & Qt::AltModifier) && mouseWouldGrab()) {
					mouseGrabOn();		// a click takes it only while a program reads it
				}
				break;
			case Qt::RightButton:
				if (grabMice) {
					x_mouse_release(comp, XM_RMB);
				}
				break;
			case X_MidButton:
				if (grabMice) x_mouse_release(comp, XM_MMB);
				break;
			default: break;
		}
	}
}

void MainWin::wheelEvent(QWheelEvent* ev) {
	Computer* comp = conf.zx;
	const int turn = menuWheel + ev->angleDelta().y();
	if (osdLog.isDown()) {
		osdLog.wheel(ev->angleDelta().y());
	} else if (comp->flgDBG) {
		ev->ignore();
	} else if (grabMice) {
		if (comp->mouse->hasWheel)
			x_mouse_press(comp, (ev->yDelta < 0) ? XM_WHEELDN : XM_WHEELUP, 0);
	} else if (!ev->modifiers() && menuPoint(ev->position(), BMP_WHEEL, -turn / 120)) {
		menuWheel = turn % 120;
	} else if (!mouseGesture(mouse_wheel_act(ev->angleDelta()), ev->modifiers(), ev->position().toPoint())) {
		ev->ignore();
	}
}

#define MOUSE_WARP_TTL	8		// readings at the old place that count a recentering undone
#define MOUSE_WARP_GIVEUP 3		// recenterings undone in a row before we stop trying
// A hand cannot do this in one event: a recentering that was not absorbed, a
// window that moved, a screen that changed. Host pixels.
#define MOUSE_JUMP	256
#define MOUSE_LEAD_MS	30.0		// how long the hand is taken to keep its speed, ms

QPoint MainWin::winCenter() {
	return mapToGlobal(rect().center());
}

// on the window's own screen: QCursor::setPos(QPoint) goes by the primary one,
// which is another scale factor when the two differ
void MainWin::winCursorTo(QPoint pos) {
#ifdef WIDGET_SCREEN
	QCursor::setPos(WIDGET_SCREEN, pos);
#else
	QCursor::setPos(pos);
#endif
}

// on X11 a server round trip, at up to the mouse's rate while grabbed
QPoint MainWin::winCursorPos() {
#ifdef WIDGET_SCREEN
	return QCursor::pos(WIDGET_SCREEN);
#else
	return QCursor::pos();
#endif
}

// in and off the edge: a pointer the system clips to the window stops on the
// edge instead of getting out
bool MainWin::winInner(QPoint pos) {
	return rect().adjusted(2, 2, -2, -2).contains(mapFromGlobal(pos));
}

// past the middle third: worth putting back
bool MainWin::winFar(QPoint pos) {
	QPoint cen = winCenter();
	return (qAbs(pos.x() - cen.x()) > width() / 3) || (qAbs(pos.y() - cen.y()) > height() / 3);
}

// grabbed and taking moves: pause() lets the pointer go at once, before its pause lands
bool MainWin::mouseHeld() {
	return grabMice && !conf.emu.pause && !conf.emu.pauseReq;
}

// A new grab starts the reading over. Not from a tool window: no focus out would end it
void MainWin::mouseGrabOn() {
	if (!isActiveWindow()) return;
	if (!np_sync_mouse_mine()) return;		// another player's in a session: this side points
	grabMice = 1;
	netPtrMove(QPointF());		// netplay: the machine has the mouse, the pointer goes out
	mbHintShow(false);
	ptrIdle.stop();
	ptrShow();		// the window's own pointer comes back with a release, so not a blank one
	grabMouse(QCursor(Qt::BlankCursor));
	setMessage(" grab mouse, " XREL_KEYS " lets go ");
	rawMouse(true);
	if (xlog_on(XLG_INPUT, XLL_DEBUG)) {
		QPoint org = mapToGlobal(QPoint(0, 0));
		QPoint cen = winCenter();
		xlog_put(XLG_INPUT, XLL_DEBUG, "mouse: grab on, window %d,%d %dx%d, center %d,%d, dpr %.2f",
			org.x(), org.y(), width(), height(), cen.x(), cen.y(), devicePixelRatioF());
	}
	mouseRecenter(1);
}

void MainWin::mouseGrabOff() {
	grabMice = 0;
	x_mouse_release(conf.zx, XM_MMB);	// (let go by its own button: never to be held after)
	releaseMouse();
	mouseClip(false);
	rawMouse(false);
	xlog(XLG_INPUT, XLL_DEBUG, "mouse: grab off, raw reports %u by step, %u absolute", rawRel, rawAbs);
	setMessage(" release mouse ");
	winCursorTo(winCenter());		// it was hidden: show it somewhere sane
	ptrArm();
}

// Put the pointer back in the middle of the window, so that it has room to
// move before it runs into a screen edge. This is a request, not a fact: a
// pointer that reports an absolute position - a virtual machine, a remote
// desktop, a tablet, some kvm switches - is put back where the device holds
// it, and SetCursorPos still reports success. So the pointer may next be seen
// either here or where it was, and mouseRead keeps both answers open.
// 'fresh' is a new grab, where what an earlier one learned no longer holds.
void MainWin::mouseRecenter(int fresh) {
	if (fresh) {
		warpTtl = 0;
		warpFail = 0;
		mouseVel = QPointF();
		rawRel = 0;
		rawAbs = 0;
	}
	mouseLast = winCursorPos();
	mouseAt = paceClockNs();
	mouseWarp();
}

// A recentering asked again before the last is answered keeps its count of readings
void MainWin::mouseWarp() {
	if (warpFail >= MOUSE_WARP_GIVEUP) return;
	warpAim = warpAt = winCenter();
	if (!warpTtl)
		warpTtl = MOUSE_WARP_TTL;
	winCursorTo(warpAt);
}

#ifdef _WIN32
// Counts WM_INPUT for any window: not handled, DefWindowProc still sees it
class xRawMouse : public QAbstractNativeEventFilter {
	public:
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
		bool nativeEventFilter(const QByteArray&, void* message, qintptr*) override {
#else
		bool nativeEventFilter(const QByteArray&, void* message, long*) override {
#endif
			MSG* m = static_cast<MSG*>(message);
			if (m->message != WM_INPUT) return false;
			RAWINPUT raw;
			UINT size = sizeof(raw);
			if ((GetRawInputData((HRAWINPUT)m->lParam, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1)
					&& (raw.header.dwType == RIM_TYPEMOUSE)) {
				if (raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) {
					rawAbs++;
				} else if (raw.data.mouse.lLastX || raw.data.mouse.lLastY) {
					rawRel++;
				}
			}
			return false;
		}
};
static xRawMouse rawFilter;
static bool rawOn = false;
#endif

// Tells a mouse by steps from a VM, a remote desktop or a tablet (MOUSE_MOVE_ABSOLUTE).
// To the frame: a winId() of this child would make a native window of it
void MainWin::rawMouse(bool on) {
#ifdef _WIN32
	if (on == rawOn) return;
	RAWINPUTDEVICE dev;
	dev.usUsagePage = 1;	// generic desktop
	dev.usUsage = 2;		// mouse
	dev.dwFlags = on ? 0 : RIDEV_REMOVE;
	dev.hwndTarget = on ? (HWND)frame->winId() : NULL;
	if (!RegisterRawInputDevices(&dev, 1, sizeof(dev))) {
		xlog(XLG_INPUT, XLL_WARN, "mouse: raw input %s failed, error %lu", on ? "on" : "off", GetLastError());
		if (on) return;
	}
	rawOn = on;
	QCoreApplication* app = QCoreApplication::instance();
	if (!app) return;
	if (on) {
		app->installNativeEventFilter(&rawFilter);
	} else {
		app->removeNativeEventFilter(&rawFilter);
	}
#else
	(void)on;
#endif
}

// a mouse by steps and nothing absolute this grab: a recentering it shows late is only late
bool MainWin::mouseByStep() {
	return rawRel && !rawAbs;
}

// A mouse by steps is kept in the picture by the system, as games do; never a VM's pointer
void MainWin::mouseClip(bool on) {
#ifdef _WIN32
	if (!on) {
		if (mouseClipped) {
			ClipCursor(NULL);
			mouseClipped = false;
			xlog(XLG_INPUT, XLL_DEBUG, "mouse: clip off");
		}
		return;
	}
	// the picture in the frame's client area, in the frame's own (physical) pixels
	HWND wnd = (HWND)frame->winId();
	double dpr = frame->devicePixelRatioF();
	QPoint org = mapTo(frame, QPoint(0, 0));
	POINT tl = {(LONG)qRound(org.x() * dpr), (LONG)qRound(org.y() * dpr)};
	POINT br = {(LONG)qRound((org.x() + width()) * dpr), (LONG)qRound((org.y() + height()) * dpr)};
	if (!ClientToScreen(wnd, &tl) || !ClientToScreen(wnd, &br)) return;
	RECT want = {tl.x, tl.y, br.x, br.y};
	RECT cur;
	if (mouseClipped && GetClipCursor(&cur) && EqualRect(&cur, &want)) return;
	if (ClipCursor(&want)) {
		if (!mouseClipped)
			xlog(XLG_INPUT, XLL_DEBUG, "mouse: clip on %ld,%ld-%ld,%ld", want.left, want.top, want.right, want.bottom);
		mouseClipped = true;
	}
#else
	(void)on;
#endif
}

void MainWin::mouseMoveEvent(QMouseEvent *ev) {
	netPtrMove(QPointF(ev->xEventX, ev->xEventY));		// netplay: this side's pointer for the others
	if (blDrag && blDragTo(ev)) return;
	if (watchDragTo(ev)) return;
	if (!mouseHeld()) {
		// (a move that moved nothing would take the menu's cursor from the keys)
		if (!ptrStill) menuPoint(QPointF(ev->xEventX, ev->xEventY), BMP_MOVE);
		if (menuPress && ev->buttons()) return;
		if (!ev->buttons()) blHover(QPoint(ev->xEventX, ev->xEventY));
		// a drag: the Debugger follows; Dot Address (in the Debugger: Alt) goes on saying
		if (ev->buttons() & Qt::LeftButton) {
			calcCoords(QPoint(ev->xEventX, ev->xEventY), dotHeld || (conf.zx->flgDBG && (ev->modifiers() & Qt::AltModifier)));
		}
		return;
	}
	mouseRead();
}

// Past a click's shake; a click that would grab the mouse shakes more
bool MainWin::dragFar(QPoint d) {
	return d.manhattanLength() >= QApplication::startDragDistance() * (mouseWouldGrab() ? BL_GRAB_DRAG : 1);
}

// The watches' block: a press on it, a drag past a click's shake, its new place
void MainWin::watchGrab(QPoint at) {
	const QPointF p = QPointF(at) * widgetDpr(this);
	if (!osdWatch.holds(p)) return;
	osdWatch.grab(p);
	watchFrom = at;
}

bool MainWin::watchDragTo(QMouseEvent* ev) {
	if (!osdWatch.grabbed()) return false;
	if (!(ev->buttons() & Qt::LeftButton)) {	// the release went elsewhere
		watchDrop();
		return false;
	}
	const QPoint at(ev->xEventX, ev->xEventY);
	const qreal dpr = widgetDpr(this);
	const bool was = osdWatch.dragged();
	osdWatch.drag(QPointF(at) * dpr, dragFar(at - watchFrom));
	if (osdWatch.dragged() && !was) {
		clickResumed = true;		// a drag, not a click: its release takes no mouse
		ptrShow();
		setCursor(Qt::SizeAllCursor);
	}
	return true;
}

void MainWin::watchDrop() {
	if (osdWatch.dragged()) unsetCursor();
	osdWatch.drop();
}

// The window by the mouse when it is not the machine's: moved by a drag on the picture, the
// borderless one resized from its edges too - by the system where Qt 5.15 can, else here
bool MainWin::blMovable() {
#if QT_VERSION < QT_VERSION_CHECK(5,15,0)
	if (QGuiApplication::platformName().startsWith("wayland")) return false;	// no system move, and no move by hand
#endif
	return !conf.vid.fullScreen && !frame->isMaximized() && !grabMice && !conf.zx->flgDBG;
}

// The borderless window's edges under the pointer, in a band along them; a corner takes both.
// The top edge between its corners is the bars' (fsReveal).
Qt::Edges MainWin::blEdgesAt(QPoint at) {
	Qt::Edges e;
	if (!conf.win.borderless || !blMovable()) return e;
	const int x = at.x();
	const int y = at.y();
	const bool across = (y < BL_EDGE) || (y >= height() - BL_EDGE);		// on the top or bottom band
	const bool along = (x < BL_EDGE) || (x >= width() - BL_EDGE);		// on the left or right band
	if ((x < BL_EDGE) || (across && (x < BL_CORNER))) e |= Qt::LeftEdge;
	if ((x >= width() - BL_EDGE) || (across && (x >= width() - BL_CORNER))) e |= Qt::RightEdge;
	if (((y < BL_EDGE) && e) || ((y < BL_CORNER) && along)) e |= Qt::TopEdge;
	if ((y >= height() - BL_EDGE) || ((y >= height() - BL_CORNER) && along)) e |= Qt::BottomEdge;
	return e;
}

void MainWin::blCursorOff() {
	if (!blCur) return;
	blCur = false;
	if (!ptrHidden) unsetCursor();
}

// the pointer over an edge says it resizes
void MainWin::blHover(QPoint at) {
	const Qt::Edges e = blEdgesAt(at);
	if (!e) {
		blCursorOff();
		return;
	}
	Qt::CursorShape shape = Qt::SizeVerCursor;
	if ((e == (Qt::LeftEdge | Qt::TopEdge)) || (e == (Qt::RightEdge | Qt::BottomEdge))) {
		shape = Qt::SizeFDiagCursor;
	} else if ((e == (Qt::RightEdge | Qt::TopEdge)) || (e == (Qt::LeftEdge | Qt::BottomEdge))) {
		shape = Qt::SizeBDiagCursor;
	} else if (e & (Qt::LeftEdge | Qt::RightEdge)) {
		shape = Qt::SizeHorCursor;
	}
	if (blCur && (cursor().shape() == shape)) return;
	blCur = true;
	setCursor(shape);
}

// a press on an edge: the resize starts at once
bool MainWin::blEdgePress(QPoint at, QPoint gpos) {
	const Qt::Edges e = blEdgesAt(at);
	if (!e) return false;
#if QT_VERSION >= QT_VERSION_CHECK(5,15,0)
	if (frame->windowHandle() && frame->windowHandle()->startSystemResize(e)) return true;
#endif
	blDrag = BLD_SIZE;
	blEdges = e;
	blFrom = gpos;
	blGeo = frame->geometry();
	return true;
}

// a press on the picture with the mouse free and no pen in it: a drag from it moves the window
void MainWin::blArm(QPoint gpos) {
	if (!blMovable() || netMayPoint()) return;
	blDrag = BLD_ARMED;
	blFrom = gpos;
	blFramePos = frame->pos();
}

// Past the drag distance the window follows the pointer; true if the move was the drag's.
// Moved by its frame's place: a client rect set anew may come back a pixel off at 125-175 %.
bool MainWin::blDragTo(QMouseEvent* ev) {
	if (!(ev->buttons() & Qt::LeftButton) || !blMovable() || ((blDrag == BLD_SIZE) && !conf.win.borderless)) {
		blDrag = BLD_NONE;
		return false;
	}
	const QPoint gpos(ev->xGlobalX, ev->xGlobalY);
	const QPoint d = gpos - blFrom;
	if (blDrag == BLD_ARMED) {
		if (!dragFar(d)) return true;
		blDrag = BLD_MOVE;
		scrView.click = false;
		clickResumed = true;		// a drag, not a click: its release takes no mouse
		ptrShow();
		frame->move(blFramePos + d);
#if QT_VERSION >= QT_VERSION_CHECK(5,15,0)
		if (frame->windowHandle() && frame->windowHandle()->startSystemMove()) {	// it goes on from where the pointer is
			blDrag = BLD_NONE;
			return true;
		}
#endif
		return true;
	}
	if (blDrag == BLD_MOVE) {
		frame->move(blFramePos + d);
		return true;
	}
	QRect r = blGeo;
	const QSize least = minimumSize();
	if (blEdges & Qt::LeftEdge) r.setLeft(std::min(r.left() + d.x(), r.right() + 1 - least.width()));
	if (blEdges & Qt::RightEdge) r.setRight(std::max(r.right() + d.x(), r.left() - 1 + least.width()));
	if (blEdges & Qt::TopEdge) r.setTop(std::min(r.top() + d.y(), r.bottom() + 1 - least.height()));
	if (blEdges & Qt::BottomEdge) r.setBottom(std::max(r.bottom() + d.y(), r.top() - 1 + least.height()));
	frame->setGeometry(r);
	return true;
}

// a click's release takes the mouse: while a program reads it
bool MainWin::mouseWouldGrab() {
	Computer* comp = conf.zx;
	return comp->mouse->enable && (comp->mouse->used || (paceClockNs() - mouseReadAt < MOUSE_READ_NS));
}

// Qt sends no moves over another program's window: one that got out is caught
// here, and one held on the clip's edge, which sends no moves either
void MainWin::mouseWatch() {
	bool held = mouseHeld() && isActiveWindow();
	mouseClip(held && mouseByStep());
	if (!held) return;
	QPoint pos = winCursorPos();
	if (winInner(pos)) return;
	if (warpFail < MOUSE_WARP_GIVEUP)	// given up: it rests out there, a line a tick
		xlog(XLG_INPUT, XLL_DEBUG, "mouse: watch caught it on the edge or out at %d,%d, pending %d, fails %d",
			pos.x(), pos.y(), warpTtl, warpFail);
	mouseRead();
}

void MainWin::mouseRead() {
	Computer* comp = conf.zx;
	// not the event's position: one queued before a recentering reads as undoing it
	QPoint gpos = winCursorPos();
	qint64 now = paceClockNs();
	double ms = (now - mouseAt) / 1e6;
	if (ms > MOUSE_LEAD_MS) {		// the hand has stopped since
		mouseVel = QPointF();
		ms = MOUSE_LEAD_MS;
	}
	// a pending recentering: here or at the old place - the nearer, with the hand's way added
	QPoint was = mouseLast;
	bool hand = true;	// the reading is the hand's, not the recentering's
	if (warpTtl) {
		QPoint off = gpos - warpAt;
		QPoint aim = gpos - warpAim;
		QPoint lead = (mouseVel * ms).toPoint();
		if ((qAbs(aim.x()) <= 1) && (qAbs(aim.y()) <= 1)) {
			// on the target: no answer, an undoing host reads it back too
			was = warpAt;
			warpAt = gpos;
			hand = false;
		} else if (gpos == mouseLast) {
			// nothing moved since the last reading: no answer either
		} else if ((off - lead).manhattanLength() <= (gpos - mouseLast - lead).manhattanLength()) {
			was = warpAt;			// it landed: this is the pointer now
			mouseLast = gpos;
			warpTtl = 0;
			warpFail = 0;
		} else {
			// the old place: the device holds it, or the system has not applied it yet
			mouseLast = gpos;
			if (!winFar(gpos)) {
				warpTtl = 0;		// in the middle either way: nothing left to judge
			} else if (!--warpTtl && !mouseByStep() && (++warpFail >= MOUSE_WARP_GIVEUP)) {
				// not a mouse by steps: moves in flight undo some, giving up pins it on the clip's edge
				xlog(XLG_INPUT, XLL_INFO, "mouse: this host puts the pointer straight back, recentering dropped (raw %u/%u)",
					rawRel, rawAbs);
			}
		}
	} else {
		mouseLast = gpos;
	}
	// readings in one go carry no speed, and one step of a fast mouse is noisy: averaged
	if (hand && (ms >= 0.5))
		mouseVel = (mouseVel + QPointF(gpos - was) / ms) / 2;
	mouseAt = now;
	int dx = toLimits(gpos.x() - was.x(), -MOUSE_JUMP, MOUSE_JUMP);
	int dy = toLimits(gpos.y() - was.y(), -MOUSE_JUMP, MOUSE_JUMP);
	// The counter is in emulated pixels, the reading is in host ones: divide by
	// the zoom, so the same move of the hand takes the emulated pointer the
	// same way across the monitor whatever size the picture is drawn at. The
	// division leaves a remainder, which the next reading takes.
	double kx = 1.0;
	double ky = 1.0;
	if ((drawW > 0) && (drawH > 0)) {
		kx = comp->vid->vsze.x / (double)drawW;
		ky = comp->vid->vsze.y / (double)drawH;
	}
	double fx = dx * kx + mouseRemX;
	double fy = dy * ky + mouseRemY;
	int ix = (int)fx;
	int iy = (int)fy;
	mouseRemX = fx - ix;
	mouseRemY = fy - iy;
	x_mouse_move(comp, ix, -iy);	// axis is reverted
	// while one is pending, again only once on the edge or out: the moves in flight
	// can put the pointer back over a recentering, a mouse by steps too
	if (winFar(gpos) && (!warpTtl || !winInner(gpos)))
		mouseWarp();
}

// THE POINTER HIDING ITSELF

#define PTR_IDLE_MS	2000	// still this long over the picture: the pointer goes

// Every move over the window, whatever widget of it is under the pointer, and the
// menus and dialogs of the program coming and going
class xPtrFilter : public QObject {
	public:
		xPtrFilter(MainWin* m) : QObject(m), mw(m) {}
	protected:
		bool eventFilter(QObject* obj, QEvent* ev) override {
			switch (ev->type()) {
				case QEvent::MouseMove: {
					QWidget* w = qobject_cast<QWidget*>(obj);
					if (w && (w->window() == mw->frame)) {
						QMouseEvent* mev = static_cast<QMouseEvent*>(ev);
						mw->ptrMoved(QPoint(int(mev->xGlobalX), int(mev->xGlobalY)));
					}
					break;
				}
				case QEvent::Show:
				case QEvent::Hide: {
					QWidget* w = qobject_cast<QWidget*>(obj);
					if (!w || !w->isWindow() || (w == mw->frame)) break;
					Qt::WindowType t = w->windowType();
					if ((t != Qt::Popup) && (t != Qt::Dialog)) break;	// a tip changes nothing
					if (ev->type() == QEvent::Show) {
						mw->ptrIdle.stop();
						mw->ptrShow();
					} else {
						mw->ptrArm();		// gone: the pointer may be still over the picture
					}
					break;
				}
				default: break;
			}
			return false;
		}
	private:
		MainWin* mw;
};

void MainWin::ptrInit() {
	ptrIdle.setSingleShot(true);
	ptrIdle.setInterval(PTR_IDLE_MS);
	connect(&ptrIdle, &QTimer::timeout, this, &MainWin::ptrIdleOut);
	qApp->installEventFilter(new xPtrFilter(this));
	ptrLast = winCursorPos();	// where it rests before any move, as well as it is known

}

// Only a move that moved it: Windows sends moves with none when a window is shown,
// activated or its cursor changes - the hiding itself would bring it back.
// The event's position: on Wayland QCursor::pos() is not kept.
void MainWin::ptrMoved(QPoint gpos) {
	ptrStill = (gpos == ptrLast);
	if (ptrStill) return;
	ptrLast = gpos;
	ptrShow();
	ptrArm();
}

// The grab has a blank pointer of its own as long as it holds
void MainWin::ptrArm() {
	if (conf.win.ptrHide && !grabMice) {
		ptrIdle.start();
	} else {
		ptrIdle.stop();
	}
}

void MainWin::ptrShow() {
	if (!ptrHidden) return;
	ptrHidden = false;
	unsetCursor();
}

// fullscreen in or out, or the option changed: shown, and counting again
void MainWin::ptrSync() {
	int mode = (conf.win.ptrHide ? 1 : 0) | (conf.vid.fullScreen ? 2 : 0);
	if (mode == ptrMode) return;
	ptrMode = mode;
	ptrShow();
	ptrArm();
}

// Not over a bar, nor while a menu or a dialog is up; not with a button down,
// a drag going on; not for a window in the background
void MainWin::ptrIdleOut() {
	if (ptrHidden || !conf.win.ptrHide || grabMice || blCur) return;	// on an edge: about to resize it
	if (!frame->isActiveWindow() || QApplication::activePopupWidget()
			|| QApplication::activeModalWidget())
		return;
	if (QApplication::mouseButtons()) {		// a release brings no move: counted again
		ptrIdle.start();
		return;
	}
	// the widget under it, the bars over the picture counted; the view is never found.
	// Where the last move left it: a window that moved under a still pointer is mapped
	// anew, and one gone elsewhere since shows a pointer of its own there anyway
	QWidget* under = frame->childAt(frame->mapFromGlobal(ptrLast));
	if (under != this) return;
	ptrHidden = true;
	setCursor(Qt::BlankCursor);
}
