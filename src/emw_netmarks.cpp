// Netplay's pointers and marks: each navigator shows its pointer over the others' pictures in its colour, with its name, until it rests a
// while; a click sends out a ring, a held button draws a line. They are drawn by the window
// over the picture, never in the machine. A participant's lines stay while it draws and a
// while after, then fade together: a word written in several strokes stays whole until the
// hand is done.

#include "emulwin.h"
#include "xcore/netplay.h"
#include "xcore/npsync.h"
#include "xcore/npwire.h"
#include "xcore/vscalers.h"
#include "xcore/vidrec.h"

#include <QPainter>
#include <QPainterPath>
#include <QPicture>
#include <QDateTime>
#include <QMutex>

#define MARK_HOLD_MS	2500	// a participant's marks stay this long after its last stroke...
#define MARK_FADE_MS	700	// ...then fade out together
#define PTR_SEND_MS	33	// this side's pointer goes this often at most
#define MARK_TICK_MS	33
#define RING_DOTS	8	// a click's ring grows to this radius (dots of the picture)...
#define RING_GROW_MS	500
#define RING_FADE_MS	500	// ...then on by half as much again, fading out and thickening
#define RING_THICK	2.5	// its line at the end, to the pen's
#define CLICK_DOTS	2	// a stroke no longer than this (dots) is a click: a ring
#define PTR_IDLE_MS	3000	// a pointer at rest this long...
#define PTR_FADE_MS	500	// ...fades out

static qint64 mark_now() {
	return QDateTime::currentMSecsSinceEpoch();
}

static bool stroke_click(const QVector<QPoint>& s) {
	if (s.isEmpty()) return true;
	const QRect span = QPolygon(s).boundingRect();
	return qMax(span.width(), span.height()) <= CLICK_DOTS * 4;
}

// the pen came up: a click's stroke becomes a ring
void MainWin::netStrokeEnd(netMarks& m) {
	if (m.strokes.isEmpty() || !stroke_click(m.strokes.last())) return;
	const QVector<QPoint> s = m.strokes.takeLast();
	m.rings.push_back({s.isEmpty() ? m.at : s.first(), mark_now()});
}

// guest: its own row of the host's list
static const netPlayer* own_row(const std::vector<netPlayer>& list) {
	for (const netPlayer& p : list)
		if (p.me) return &p;
	return nullptr;
}

// a navigator, in a session: a player's mouse and hands are the game's, an observer only
// watches
bool MainWin::netMayPoint() {
	if (np_sync_status().state == NPS_OFF) return false;
	const std::vector<netPlayer> list = (np_status().role == NP_ROLE_HOST) ? netPlayers() : netRoster;
	const netPlayer* me = own_row(list);
	return me && (me->role == NPRO_NAV);
}

// this side's marks' owner: the host 0, a guest as the host's list says (-1 not yet)
int MainWin::netOwnId() {
	if (np_status().role == NP_ROLE_HOST) return NP_HOST_ID;
	const netPlayer* me = own_row(netRoster);
	return me ? me->id : -1;
}

// a point of the window in quarter dots of the whole frame: every side's border agrees.
// False off the picture.
bool MainWin::netFrameAt(QPointF w, QPoint* f) {
	Video* vid = conf.zx->vid;
	if ((drawW <= 0) || (drawH <= 0) || (vid->vsze.x <= 0) || (vid->vsze.y <= 0)) return false;
	if (!QRectF(drawX, drawY, drawW, drawH).contains(w)) return false;
	const double fx = vid->lcut.x + (w.x() - drawX) * vid->vsze.x / (double)drawW;
	const double fy = vid->lcut.y + (w.y() - drawY) * vid->vsze.y / (double)drawH;
	*f = QPoint(qBound(0, int(fx * 4 + 0.5), 0xffff), qBound(0, int(fy * 4 + 0.5), 0xffff));
	return true;
}

// and back: where a frame point is in the window
static QPointF win_at(QPoint f) {
	Video* vid = conf.zx->vid;
	if ((vid->vsze.x <= 0) || (vid->vsze.y <= 0)) return QPointF();
	return QPointF(drawX + (f.x() / 4.0 - vid->lcut.x) * drawW / vid->vsze.x,
		drawY + (f.y() / 4.0 - vid->lcut.y) * drawH / vid->vsze.y);
}

// the fading and sending go on while there is something to show or send
void MainWin::netMarkWake() {
	if (netMarkTimer.isActive()) return;
	if (!netMarkTimerSet) {
		netMarkTimerSet = true;
		connect(&netMarkTimer, &QTimer::timeout, this, &MainWin::netMarksTick);
	}
	netMarkTimer.start(MARK_TICK_MS);
}

// the pointer moved over the window; off the picture, or the machine holding the mouse, it is off
void MainWin::netPtrMove(QPointF w) {
	if (!netMayPoint()) return;
	QPoint f;
	const bool on = !grabMice && netFrameAt(w, &f);
	if (!on && !netPtrOn && !netPenDown) return;
	if (on) {
		if (netPenDown && (f != netPtrAt)) {
			netPtrOut.push_back(f);
			netMarks& m = netMarkOf[netOwnId()];
			if (!m.strokes.isEmpty()) m.strokes.last().push_back(f);
			m.drawnAt = mark_now();
			const QPoint d = f - netPenStart;
			if (qMax(qAbs(d.x()), qAbs(d.y())) > CLICK_DOTS * 4) netPenMoved = true;
		}
		if (!netPtrOn || (f != netPtrAt)) netPtrMovedAt = mark_now();
		netPtrAt = f;
	}
	netPtrOn = on;
	netPtrDirty = true;
	netMarkWake();
}

// the left button down over the picture: a stroke begins. True: it is the pen's
bool MainWin::netPenPress(QPointF w) {
	QPoint f;
	if (!netMayPoint() || grabMice || conf.zx->flgDBG || !netFrameAt(w, &f)) return false;
	netPenDown = true;
	netPenFresh = true;
	netPenMoved = false;
	netPenStart = f;
	netPtrAt = f;
	netPtrOn = true;
	netPtrOut.clear();
	netPtrOut.push_back(f);
	netMarks& m = netMarkOf[netOwnId()];
	m.strokes.push_back(QVector<QPoint>() << f);
	m.drawnAt = mark_now();
	m.pen = true;
	netPtrDirty = true;
	netMarkWake();
	netPtrSend();		// the stroke starts at once
	return true;
}

// the button up: the stroke ends. True: it was a drag, not a click
bool MainWin::netPenRelease() {
	if (!netPenDown) return false;
	netPenDown = false;
	netMarks& m = netMarkOf[netOwnId()];
	m.pen = false;
	netStrokeEnd(m);
	m.drawnAt = mark_now();
	netPtrDirty = true;
	netPtrSend();
	return netPenMoved;
}

static void point_body(npwPut& o, int owner, int flags, const QVector<QPoint>& pts, int from, int n) {
	o.u8(NPW_POINT);
	o.u8(owner);
	o.u8(flags);
	o.u8(n);
	for (int i = from; i < from + n; i++) {
		o.u8(pts[i].x() & 0xff);
		o.u8(pts[i].x() >> 8);
		o.u8(pts[i].y() & 0xff);
		o.u8(pts[i].y() >> 8);
	}
}

// to the others: a guest to the host, the host to every guest
static void point_send(const QMap<int, int>& guests, const npwPut& o) {
	if (np_status().role == NP_ROLE_HOST) {
		for (int peer : guests.keys())
			np_send(peer, NPW_CHAN, o.b.data(), o.b.size(), true);
	} else {
		np_send(NP_HOST_ID, NPW_CHAN, o.b.data(), o.b.size(), true);
	}
}

// this side's pointer and pen, at most every PTR_SEND_MS; a stroke's start and end at once
void MainWin::netPtrSend() {
	if (!netPtrDirty || !netMayPoint()) return;
	const qint64 now = mark_now();
	const bool urgent = netPenFresh || (!netPenDown && netPtrSentPen);
	if (!urgent && (now - netPtrSentAt < PTR_SEND_MS)) return;
	const int owner = (np_status().role == NP_ROLE_HOST) ? NP_HOST_ID : 255;
	const int on = netPtrOn ? NPP_ON : 0;
	bool sent = false;
	// the stroke's points, in pieces: the receiver's pointer follows them
	for (int at = 0; at < netPtrOut.size(); at += NPP_MAX) {
		const int n = qMin(NPP_MAX, (int)netPtrOut.size() - at);
		npwPut o;
		point_body(o, owner, on | NPP_PEN | (netPenFresh ? NPP_STROKE : 0), netPtrOut, at, n);
		netPenFresh = false;
		point_send(netSyncGuests, o);
		sent = true;
	}
	netPtrOut.clear();
	// the pointer alone, or the pen come up
	if (!sent || !netPenDown) {
		npwPut o;
		const QVector<QPoint> at(1, netPtrAt);
		point_body(o, owner, on | (netPenDown ? NPP_PEN : 0), at, 0, netPtrOn ? 1 : 0);
		point_send(netSyncGuests, o);
	}
	netPtrSentPen = netPenDown;
	netPtrSentAt = now;
	netPtrDirty = false;
}

// another's pointer: a guest's at the host, which passes it on with its id; the host's or a
// guest's (by way of the host) at a guest
void MainWin::netMarksIn(int peer, const uint8_t* data, size_t size) {
	npwGet g(data, size);
	int owner = g.u8();
	const int flags = g.u8();
	const int n = g.u8();
	QVector<QPoint> pts;
	for (int i = 0; i < n; i++) {
		const int x = g.u8() | (g.u8() << 8);
		const int y = g.u8() | (g.u8() << 8);
		pts.push_back(QPoint(x, y));
	}
	if (g.bad) return;
	const npStatus st = np_status();
	if (st.role == NP_ROLE_HOST) {
		// a navigator in the game; anyone else's go nowhere
		if (!netSyncGuests.contains(peer) || !netNavigators.contains(peer)) return;
		owner = peer;
		npwPut o;
		point_body(o, owner, flags, pts, 0, pts.size());
		for (int to : netSyncGuests.keys())
			if (to != peer) np_send(to, NPW_CHAN, o.b.data(), o.b.size(), true);
	} else if ((peer != NP_HOST_ID) || (owner == 255) || (owner == netOwnId())) {
		return;
	}
	netMarks& m = netMarkOf[owner];
	const bool on = flags & NPP_ON;
	if ((on && !m.on) || (!pts.isEmpty() && (pts.last() != m.at)) || (flags & NPP_PEN)) m.movedAt = mark_now();
	m.on = on;
	if (!pts.isEmpty()) m.at = pts.last();
	if (flags & NPP_PEN) {
		if ((flags & NPP_STROKE) || m.strokes.isEmpty() || !m.pen) m.strokes.push_back(QVector<QPoint>());
		if (!pts.isEmpty()) m.strokes.last() += pts;
		m.pen = true;
		m.drawnAt = mark_now();
	} else if (m.pen) {
		m.pen = false;
		netStrokeEnd(m);
		m.drawnAt = mark_now();
	}
	netMarkWake();
}

// the marks fade, the pointer goes out; a picture that stands still is drawn again for them
void MainWin::netMarksTick() {
	netPtrSend();
	const qint64 now = mark_now();
	bool live = netPtrDirty || netPenDown;
	for (auto it = netMarkOf.begin(); it != netMarkOf.end();) {
		netMarks& m = it.value();
		if (!m.strokes.isEmpty() && !m.pen && (now - m.drawnAt > MARK_HOLD_MS + MARK_FADE_MS)) m.strokes.clear();
		while (!m.rings.isEmpty() && (now - m.rings.first().t > RING_GROW_MS + RING_FADE_MS)) m.rings.removeFirst();
		if (m.on && !m.pen && (now - m.movedAt > PTR_IDLE_MS + PTR_FADE_MS)) m.on = false;	// gone to rest
		if (m.strokes.isEmpty() && m.rings.isEmpty() && !m.on && !m.pen) {
			it = netMarkOf.erase(it);
			continue;
		}
		live = true;
		++it;
	}
	netMarksPublish();
	// a running machine draws them with its frames: only a still one is drawn again for them
	if (conf.emu.pause || conf.zx->flgDBG) presentFrame();
	if (!live) netMarkTimer.stop();
}

void MainWin::netMarksClear() {
	netMarkOf.clear();
	netPtrOut.clear();
	netPenDown = false;
	netPtrOn = false;
	netPtrDirty = false;
	netPtrSentAt = 0;
	netPtrSentPen = false;
	netMarkTimer.stop();
	netMarksPublish();
}

// a participant's marks as drawn: the window's paint, a shot and the recorder draw from these
struct netMarkView {
	QColor col;
	QString name;
	bool ptr = false;		// its pointer shown
	QPoint at;
	qreal ptrAlpha = 1.0;		// its fade, at rest
	QList<QVector<QPoint>> strokes;
	qreal alpha = 1.0;		// the strokes' fade
	struct ring {QPoint at; qreal r; qreal a; qreal w;};	// r in dots; w the line to the pen's
	QList<ring> rings;
};

// own: this side's pointer too (a shot or a video has no system pointer in it)
std::vector<netMarkView> MainWin::netMarksView(bool own) {
	std::vector<netMarkView> out;
	if (netMarkOf.isEmpty() && !(own && netPtrOn)) return out;
	const std::vector<netPlayer> who = netPlayers();
	const int me = netOwnId();
	const qint64 now = mark_now();
	QMap<int, netMarks> all = netMarkOf;
	if (own && netPtrOn && (me >= 0) && netMayPoint()) {
		all[me].on = true;
		all[me].at = netPtrAt;
		all[me].movedAt = netPtrMovedAt;
	}
	for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
		const netMarks& m = it.value();
		netMarkView v;
		v.col = net_color(0);
		for (const netPlayer& p : who) {
			if (p.id != it.key()) continue;
			v.col = net_color(p.color);
			v.name = p.name;
		}
		// the strokes: whole while drawing and a while after, then fading together
		if (!m.pen && (now - m.drawnAt > MARK_HOLD_MS))
			v.alpha = qMax(0.0, 1.0 - (now - m.drawnAt - MARK_HOLD_MS) / (double)MARK_FADE_MS);
		if (v.alpha > 0.0)
			for (const QVector<QPoint>& s : m.strokes)
				if (!stroke_click(s)) v.strokes.push_back(s);		// a click is a ring once it ends
		// a click's ring: out to its size at once, then on a little as it fades
		for (const MainWin::netRing& r : m.rings) {
			const double p = now - r.t;
			if (p < RING_GROW_MS) {
				const double x = qMax(0.0, p / RING_GROW_MS);
				v.rings.push_back({r.at, RING_DOTS * (1.0 - (1.0 - x) * (1.0 - x)), 1.0, 1.0});
			} else if (p < RING_GROW_MS + RING_FADE_MS) {
				const double q = (p - RING_GROW_MS) / RING_FADE_MS;
				v.rings.push_back({r.at, RING_DOTS * (1.0 + 0.5 * q), 1.0 - q, 1.0 + (RING_THICK - 1.0) * q});
			}
		}
		const qint64 rest = now - m.movedAt;
		if (!m.pen && (rest > PTR_IDLE_MS)) v.ptrAlpha = qMax(0.0, 1.0 - (rest - PTR_IDLE_MS) / (double)PTR_FADE_MS);
		v.ptr = m.on && (v.ptrAlpha > 0.0) && (own || (it.key() != me));
		v.at = m.at;
		if (v.ptr || !v.strokes.isEmpty() || !v.rings.isEmpty()) out.push_back(v);
	}
	return out;
}

// map: a frame point (quarter dots) to the target's; dot: the target's pixels a dot, down;
// ax: across to down (2 for the recorder's picture, its dots two pixels wide)
static void marks_paint(QPainter& pnt, const std::vector<netMarkView>& views, std::function<QPointF(QPoint)> map,
		double dot, double ax) {
	pnt.save();
	pnt.setRenderHint(QPainter::Antialiasing, true);
	const qreal width = qMax(2.0, dot * 1.2);
	for (const netMarkView& v : views) {
		QColor c = v.col;
		c.setAlphaF(v.alpha);
		const QColor shade(0, 0, 0, int(140 * v.alpha));
		pnt.setBrush(Qt::NoBrush);
		for (const netMarkView::ring& g : v.rings) {
			QColor rc = v.col;
			rc.setAlphaF(g.a);
			const QPointF at = map(g.at);
			const qreal r = g.r * dot;
			const qreal w = width * g.w;
			pnt.setPen(QPen(QColor(0, 0, 0, int(140 * g.a)), w + 2));
			pnt.drawEllipse(at, r * ax, r);
			pnt.setPen(QPen(rc, w));
			pnt.drawEllipse(at, r * ax, r);
		}
		// one path: the shade under every line, and a crossing faded no darker than the rest
		QPainterPath path;
		for (const QVector<QPoint>& s : v.strokes) {
			if (s.isEmpty()) continue;
			path.moveTo(map(s.first()));
			for (int i = 1; i < s.size(); i++) path.lineTo(map(s[i]));
		}
		if (!path.isEmpty()) {
			pnt.setPen(QPen(shade, width + 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			pnt.drawPath(path);
			pnt.setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			pnt.drawPath(path);
		}
		if (!v.ptr) continue;
		// the pointer: an arrow and the name beside it
		pnt.save();
		pnt.setOpacity(v.ptrAlpha);
		pnt.translate(map(v.at));
		pnt.scale(ax, 1.0);
		const qreal k = qBound(1.0, dot / 2.0, 2.0);
		QPolygonF arrow;
		arrow << QPointF(0, 0) << QPointF(0, 15) << QPointF(4, 11) << QPointF(7, 17) << QPointF(9, 16)
			<< QPointF(6, 10) << QPointF(11, 10);
		for (QPointF& p : arrow) p *= k;
		pnt.setPen(QPen(QColor(0, 0, 0, 200), 1.2));
		pnt.setBrush(v.col);
		pnt.drawPolygon(arrow);
		if (!v.name.isEmpty()) {
			QFont fnt = pnt.font();
			fnt.setPixelSize(qRound(11 * k));
			pnt.setFont(fnt);
			const QFontMetrics fm(fnt);
			const QRectF tag(QPointF(12 * k, 12 * k), QSizeF(fm.horizontalAdvance(v.name) + 8, fm.height() + 2));
			pnt.setPen(Qt::NoPen);
			pnt.setBrush(QColor(0, 0, 0, 160));
			pnt.drawRoundedRect(tag, 3, 3);
			pnt.setPen(v.col);
			pnt.drawText(tag, Qt::AlignCenter, v.name);
		}
		pnt.restore();
	}
	pnt.restore();
}

// over the picture: each one's strokes, rings and pointer, in its colour; this side's own
// pointer is the system's
void MainWin::drawNetMarks(QPainter& pnt) {
	if (netMarkOf.isEmpty()) return;
	Video* vid = conf.zx->vid;
	if ((drawW <= 0) || (drawH <= 0) || (vid->vsze.y <= 0)) return;
	const std::vector<netMarkView> views = netMarksView(false);
	if (views.empty()) return;
	const double dot = drawH / (double)vid->vsze.y;
	// drawn into an image as big as the marks first: a GL painter without multisampling
	// leaves the lines unsmoothed
	QPicture rec;
	{
		QPainter p(&rec);
		marks_paint(p, views, win_at, dot, 1.0);
	}
	const QRect box = rec.boundingRect().adjusted(-4, -4, 4, 4) & QRect(drawX, drawY, drawW, drawH);
	if (box.isEmpty()) return;
	const qreal r = widgetDpr(this);
	QImage img((QSizeF(box.size()) * r).toSize(), QImage::Format_ARGB32_Premultiplied);
	img.setDevicePixelRatio(r);
	img.fill(Qt::transparent);
	{
		QPainter p(&img);
		p.translate(-box.topLeft());
		marks_paint(p, views, win_at, dot, 1.0);
	}
	pnt.drawImage(box.topLeft(), img);
}

// a screenshot, with the setting on: map takes a frame point to the shot's
void MainWin::netMarksOnto(QImage& img, std::function<QPointF(QPoint)> map, double dot, double ax) {
	if (!conf.netplay.marksShot || img.isNull()) return;
	const std::vector<netMarkView> views = netMarksView(true);
	if (views.empty()) return;
	QPainter pnt(&img);
	marks_paint(pnt, views, map, dot, ax);
}

// the video of the machine's picture: the marks as the window last drew them, handed to the
// emulation thread, which draws them on each picture it records
static QMutex markRecLock;
static std::vector<netMarkView> markRec;

static void marks_rec(QImage& img, double x0, double y0, double kx, double ky) {
	QMutexLocker lock(&markRecLock);
	if (markRec.empty()) return;
	QPainter pnt(&img);
	marks_paint(pnt, markRec, [x0, y0, kx, ky](QPoint f) {return QPointF((f.x() / 4.0 - x0) * kx, (f.y() / 4.0 - y0) * ky);}, ky, kx / ky);
}

void MainWin::netMarksPublish() {
	std::vector<netMarkView> views;
	if (conf.netplay.marksShot && vrec_wants_frames()) views = netMarksView(true);
	QMutexLocker lock(&markRecLock);
	if (views.empty() && markRec.empty()) return;
	markRec.swap(views);
	vrec_overlay = marks_rec;
}
