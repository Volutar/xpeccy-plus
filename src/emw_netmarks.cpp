// Netplay's pointers and marks, drawn by the window over the picture, never in the machine.
// A participant's lines fade together once it stops drawing: strokes of one word stay whole.

#include <atomic>

#include "emulwin.h"
#include "xcore/netplay.h"
#include "xcore/npsync.h"
#include "xcore/npwire.h"
#include "xcore/vscalers.h"
#include "xcore/vidrec.h"

#include <QPainter>
#include <QDateTime>
#include <QMutex>

#define MARK_HOLD_MS	2500	// a participant's marks stay this long after its last stroke...
#define MARK_FADE_MS	700	// ...then fade out together
#define PTR_SEND_MS	33	// this side's pointer goes this often at most
#define MARK_TICK_MS	33
#define RING_DOTS	12	// a click's ripple spreads to this radius (dots of the picture)...
#define RING_MS		450	// ...in this long...
#define RING_HOLD	0.33	// ...fading from this share of it on
#define CLICK_DOTS	2	// a stroke no longer than this (dots) is a click: a ring
#define MARK_STEP	4	// a stroke's points this far apart at least (quarter dots: a dot)
#define MARK_POINTS	4000	// a participant's lines keep this many points at most: the oldest go
#define PTR_IDLE_MS	3000	// a pointer at rest this long...
#define PTR_FADE_MS	500	// ...fades out

static qint64 mark_now() {
	return QDateTime::currentMSecsSinceEpoch();
}

static bool stroke_click(const QVector<QPoint>& s) {
	if (s.isEmpty()) return true;
	if (s.size() > 100) return false;		// a click's points fit a few dots: not so many
	const QRect span = QPolygon(s).boundingRect();
	return qMax(span.width(), span.height()) <= CLICK_DOTS * 4;
}

static quint64 inkGen = 0;		// for netMarks::gen

// the oldest lines go past MARK_POINTS, whatever a side sends
template <class M> static void mark_trim(M& m) {
	int n = 0;
	for (const QVector<QPoint>& s : m.strokes) n += s.size();
	bool cut = false;
	while ((n > MARK_POINTS) && (m.strokes.size() > 1)) {
		n -= m.strokes.first().size();
		m.strokes.removeFirst();
		cut = true;
	}
	if (n > MARK_POINTS) {		// one line alone: its start goes
		m.strokes.first().remove(0, n - MARK_POINTS);
		cut = true;
	}
	if (cut) m.gen = ++inkGen;
}

// the pen came up: a click's stroke becomes a ring
void MainWin::netStrokeEnd(netMarks& m) {
	if (m.strokes.isEmpty() || !stroke_click(m.strokes.last())) return;
	const QVector<QPoint> s = m.strokes.takeLast();
	m.rings.push_back({s.isEmpty() ? m.at : s.first(), mark_now()});
}

// a navigator, or a player drawing for a while, in a session: a player's mouse and hands are
// the game's, an observer only watches
bool MainWin::netMayPoint() {
	if (!np_sync_on()) return false;
	if (!np_sync_guest()) return netHostRole == NPRO_NAV;
	const netPlayer* me = net_me(netRoster);
	return me && (me->role == NPRO_NAV) && ((me->slot < 0) || netDrawingNow());
}

// this side's marks' owner: the host 0, a guest as the host's list says (-1 not yet)
int MainWin::netOwnId() {
	if (np_status().role == NP_ROLE_HOST) return NP_HOST_ID;
	const netPlayer* me = net_me(netRoster);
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
	if (!netMarkTimer.isActive()) netMarkTimer.start(MARK_TICK_MS);
}

// the pointer moved over the window; off the picture, or the machine holding the mouse, it is off
void MainWin::netPtrMove(QPointF w) {
	if (!netMayPoint()) return;
	QPoint f;
	const bool on = !grabMice && netFrameAt(w, &f);
	if (!on && !netPtrOn && !netPenDown) return;
	if (on && netPenDown) {
		netMarks& m = netMarkOf[netOwnId()];
		// a dot on from the stroke's last point: a finer line costs every side's paint
		const QPoint last = (!m.strokes.isEmpty() && !m.strokes.last().isEmpty()) ? m.strokes.last().last() : f;
		if (!m.strokes.isEmpty() && (qMax(qAbs(f.x() - last.x()), qAbs(f.y() - last.y())) >= MARK_STEP)) {
			netPtrOut.push_back(f);
			m.strokes.last().push_back(f);
			mark_trim(m);
			m.drawnAt = mark_now();
			const QPoint d = f - netPenStart;
			if (qMax(qAbs(d.x()), qAbs(d.y())) > CLICK_DOTS * 4) netPenMoved = true;
		}
	}
	if (on) {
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
	// the stroke ends where the pen came up, short of a step as it may be
	if (!m.strokes.isEmpty() && !m.strokes.last().isEmpty() && (m.strokes.last().last() != netPtrAt)) {
		m.strokes.last().push_back(netPtrAt);
		netPtrOut.push_back(netPtrAt);
	}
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
		o.u16(pts[i].x());
		o.u16(pts[i].y());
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

// host: a participant points no more (it plays or observes now): its pointer and marks go
// here at once, as at every guest when the roster says so; the pointer's end goes first, so
// no guest keeps a stroke in hand
void MainWin::netPtrGone(int owner) {
	npwPut o;
	point_body(o, owner, 0, QVector<QPoint>(), 0, 0);
	for (int peer : netSyncGuests.keys())
		if (peer != owner) np_send(peer, NPW_CHAN, o.b.data(), o.b.size(), true);
	if (owner == NP_HOST_ID) {
		netPenDown = false;
		netPtrOn = false;
		netPtrDirty = false;
		netPtrOut.clear();
	}
	netMarkOf.remove(owner);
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
	// in the whole frame (quarter dots): a point past it would size the layers the marks
	// are drawn on (shots, video) by it
	const Video* vid = conf.zx->vid;
	QVector<QPoint> pts;
	for (int i = 0; i < n; i++) {
		const int x = g.u16();
		const int y = g.u16();
		pts.push_back(QPoint(qMin(x, 4 * vid->full.x), qMin(y, 4 * vid->full.y)));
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
		mark_trim(m);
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
		if (!m.strokes.isEmpty() && !m.pen && (now - m.drawnAt > MARK_HOLD_MS + MARK_FADE_MS)) {
			m.strokes.clear();
			m.gen = ++inkGen;
		}
		while (!m.rings.isEmpty() && (now - m.rings.first().t > RING_MS)) m.rings.removeFirst();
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
	int id = -1;
	quint64 gen = 0;
	QColor col;
	QString name;
	bool ptr = false;		// its pointer shown
	QPoint at;
	qreal ptrAlpha = 1.0;		// its fade, at rest
	QList<QVector<QPoint>> strokes;	// the lines done...
	QVector<QPoint> cur;		// ...and the one being drawn
	qreal alpha = 1.0;		// the lines' fade
	struct ring {QPoint at; qreal r; qreal a;};	// r in dots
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
		v.id = it.key();
		v.gen = m.gen;
		v.col = net_color(0);
		for (const netPlayer& p : who) {
			if (p.id != it.key()) continue;
			v.col = net_color(p.color);
			v.name = p.name;
		}
		// the strokes: whole while drawing and a while after, then fading together
		if (!m.pen && (now - m.drawnAt > MARK_HOLD_MS))
			v.alpha = qMax(0.0, 1.0 - (now - m.drawnAt - MARK_HOLD_MS) / (double)MARK_FADE_MS);
		if ((v.alpha > 0.0) && !m.strokes.isEmpty()) {
			v.strokes = m.strokes;		// shared, not copied
			if (m.pen) {
				v.strokes.removeLast();
				if (!stroke_click(m.strokes.last())) v.cur = m.strokes.last();	// a click is a ring once it ends
			}
		}
		// a click's ripple: out fast, slowing, as a ring on water; it fades from a third on
		for (const MainWin::netRing& r : m.rings) {
			const double x = qBound(0.0, (now - r.t) / (double)RING_MS, 1.0);
			if (x >= 1.0) continue;
			const double rad = RING_DOTS * (1.0 - (1.0 - x) * (1.0 - x) * (1.0 - x));
			const double a = (x < RING_HOLD) ? 1.0 : 1.0 - (x - RING_HOLD) / (1.0 - RING_HOLD);
			v.rings.push_back({r.at, rad, a});
		}
		const qint64 rest = now - m.movedAt;
		if (!m.pen && (rest > PTR_IDLE_MS)) v.ptrAlpha = qMax(0.0, 1.0 - (rest - PTR_IDLE_MS) / (double)PTR_FADE_MS);
		v.ptr = m.on && (v.ptrAlpha > 0.0) && (own || (it.key() != me));
		v.at = m.at;
		if (v.ptr || !v.strokes.isEmpty() || !v.cur.isEmpty() || !v.rings.isEmpty()) out.push_back(v);
	}
	return out;
}

typedef std::function<QPointF(QPoint)> markMap;

static qreal mark_width(double dot) {
	return qMax(2.0, dot * 1.2);
}

#define SHADE_ALPHA	(140 / 255.0)	// the lines' shade, to their colour

// a line's segments, one by one: one path of thousands of points costs the stroker far more
static void segs_paint(QPainter& p, const QVector<QPoint>& s, const markMap& map) {
	if (s.isEmpty()) return;
	if (s.size() == 1) {
		p.drawPoint(map(s.first()));
		return;
	}
	QVector<QLineF> segs;
	segs.reserve(s.size() - 1);
	QPointF a = map(s.first());
	for (int i = 1; i < s.size(); i++) {
		const QPointF b = map(s[i]);
		segs.push_back(QLineF(a, b));
		a = b;
	}
	p.drawLines(segs);
}

// lines onto two layers, both opaque: their shade, and their colour over it. The shade
// layer goes down at SHADE_ALPHA and the colour on it, so every line's shade is under
// every line, and a crossing or a joint is no darker than the rest
static void layers_add(QImage& shade, QImage& ink, const QPoint& origin, const QList<QVector<QPoint>>& lines, int from,
		const QVector<QPoint>& cur, const QColor& col, const markMap& map, double dot) {
	const qreal width = mark_width(dot);
	for (int pass = 0; pass < 2; pass++) {
		QPainter p(pass ? &ink : &shade);
		p.setRenderHint(QPainter::Antialiasing, true);
		p.translate(-origin);
		p.setPen(QPen(pass ? col : QColor(Qt::black), pass ? width : width + 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		for (int k = from; k < lines.size(); k++) segs_paint(p, lines[k], map);
		segs_paint(p, cur, map);
	}
}

static QImage layer(const QSize& size, qreal dpr) {
	QImage img((QSizeF(size) * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
	img.setDevicePixelRatio(dpr);
	img.fill(Qt::transparent);
	return img;
}

static void layers_draw(QPainter& pnt, const QPoint& at, const QImage& shade, const QImage& ink, qreal alpha) {
	const qreal was = pnt.opacity();
	pnt.setOpacity(was * alpha * SHADE_ALPHA);
	pnt.drawImage(at, shade);
	pnt.setOpacity(was * alpha);
	pnt.drawImage(at, ink);
	pnt.setOpacity(was);
}

static QRect lines_box(const QList<QVector<QPoint>>& lines, int from, const QVector<QPoint>& cur, const markMap& map, double dot) {
	qreal x0 = 0, y0 = 0, x1 = -1, y1 = -1;
	auto add = [&](const QVector<QPoint>& s) {
		for (const QPoint& p : s) {
			const QPointF w = map(p);
			if (x1 < x0) {
				x0 = x1 = w.x();
				y0 = y1 = w.y();
			}
			x0 = qMin(x0, w.x());
			x1 = qMax(x1, w.x());
			y0 = qMin(y0, w.y());
			y1 = qMax(y1, w.y());
		}
	};
	for (int k = from; k < lines.size(); k++) add(lines[k]);
	add(cur);
	if (x1 < x0) return QRect();
	const qreal m = mark_width(dot) / 2 + 3;
	return QRectF(QPointF(x0 - m, y0 - m), QPointF(x1 + m, y1 + m)).toAlignedRect();
}

// lines at once, through layers of their own: onto a picture made once (a shot, a video's
// frame), or the window's line being drawn (clip: the picture's place)
static void lines_paint(QPainter& pnt, const QList<QVector<QPoint>>& lines, const QVector<QPoint>& cur, const QColor& col,
		qreal alpha, const markMap& map, double dot, qreal dpr = 1.0, const QRect& clip = QRect()) {
	QRect box = lines_box(lines, 0, cur, map, dot);
	if (!clip.isNull()) box &= clip;
	if (box.isEmpty()) return;
	QImage shade = layer(box.size(), dpr);
	QImage ink = layer(box.size(), dpr);
	layers_add(shade, ink, box.topLeft(), lines, 0, cur, col, map, dot);
	layers_draw(pnt, box.topLeft(), shade, ink, alpha);
}

// the window's: its dots as tall as wide
static QRectF ring_box(const netMarkView::ring& g, const markMap& map, double dot) {
	const qreal r = g.r * dot + mark_width(dot) / 2 + 3;
	const QPointF at = map(g.at);
	return QRectF(at.x() - r, at.y() - r, 2 * r, 2 * r);
}

static void ring_paint(QPainter& pnt, const netMarkView::ring& g, QColor col, const markMap& map, double dot, double ax) {
	col.setAlphaF(g.a);
	const QPointF at = map(g.at);
	const qreal r = g.r * dot;
	// a ripple: all but clear inside, thicker towards the edge, a line in the colour round
	// it with a dark shade under, seen on a light picture and a dark one alike
	if (r <= 0) return;
	QRadialGradient fill(QPointF(0, 0), r);
	QColor c0 = col, c1 = col, c2 = col;
	c0.setAlphaF(0.10 * g.a);
	c1.setAlphaF(0.25 * g.a);
	c2.setAlphaF(0.55 * g.a);
	fill.setColorAt(0.0, c0);
	fill.setColorAt(0.6, c1);
	fill.setColorAt(1.0, c2);
	const qreal w = mark_width(dot);
	pnt.save();
	pnt.translate(at);
	pnt.scale(ax, 1.0);
	pnt.setPen(Qt::NoPen);
	pnt.setBrush(fill);
	pnt.drawEllipse(QPointF(0, 0), r, r);
	pnt.setBrush(Qt::NoBrush);
	pnt.setPen(QPen(QColor(0, 0, 0, int(140 * g.a)), w + 2));
	pnt.drawEllipse(QPointF(0, 0), r, r);
	pnt.setPen(QPen(col, w));
	pnt.drawEllipse(QPointF(0, 0), r, r);
	pnt.restore();
}

// the pointer: an arrow and the name beside it, from its tip; its box from there
static QRectF pointer_paint(QPainter* pnt, const netMarkView& v, double dot, double ax) {
	const qreal k = qBound(1.0, dot / 2.0, 2.0);
	QFont fnt = pnt ? pnt->font() : QFont();
	fnt.setPixelSize(qRound(11 * k));
	const QFontMetrics fm(fnt);
	const QRectF tag(QPointF(12 * k, 12 * k), QSizeF(fm.horizontalAdvance(v.name) + 8, fm.height() + 2));
	if (pnt) {
		pnt->save();
		pnt->setOpacity(pnt->opacity() * v.ptrAlpha);
		pnt->scale(ax, 1.0);
		QPolygonF arrow;
		arrow << QPointF(0, 0) << QPointF(0, 15) << QPointF(4, 11) << QPointF(7, 17) << QPointF(9, 16)
			<< QPointF(6, 10) << QPointF(11, 10);
		for (QPointF& p : arrow) p *= k;
		pnt->setPen(QPen(QColor(0, 0, 0, 200), 1.2));
		pnt->setBrush(v.col);
		pnt->drawPolygon(arrow);
		if (!v.name.isEmpty()) {
			pnt->setFont(fnt);
			pnt->setPen(Qt::NoPen);
			pnt->setBrush(QColor(0, 0, 0, 160));
			pnt->drawRoundedRect(tag, 3, 3);
			pnt->setPen(v.col);
			pnt->drawText(tag, Qt::AlignCenter, v.name);
		}
		pnt->restore();
	}
	const QRectF box = QRectF(-2, -2, 13 * k + 2, 19 * k + 2) | (v.name.isEmpty() ? QRectF() : tag.adjusted(-1, -1, 1, 1));
	return QRectF(box.x() * ax, box.y(), box.width() * ax, box.height());
}

// everything at once, onto a picture made once (a screenshot, a video's frame): map takes a
// frame point (quarter dots) to the target's; dot: the target's pixels a dot, down; ax: across
// to down (2 for the recorder's picture, its dots two pixels wide)
static void marks_paint(QPainter& pnt, const std::vector<netMarkView>& views, const markMap& map, double dot, double ax) {
	pnt.save();
	pnt.setRenderHint(QPainter::Antialiasing, true);
	for (const netMarkView& v : views) {
		for (const netMarkView::ring& g : v.rings) ring_paint(pnt, g, v.col, map, dot, ax);
		lines_paint(pnt, v.strokes, v.cur, v.col, v.alpha, map, dot);
		if (!v.ptr) continue;
		pnt.save();
		pnt.translate(map(v.at));
		pointer_paint(&pnt, v, dot, ax);
		pnt.restore();
	}
	pnt.restore();
}

// the window's: each part drawn smooth into images of its own size (a GL painter without
// multisampling leaves lines unsmoothed), then onto the picture. The lines done are kept: a
// line done is drawn onto them once, and they fade as a whole; only the line being drawn is
// drawn again at every paint
struct netInk {
	QImage shade, ink;
	QRect box;
	quint64 gen = 0;
	int lines = 0;
	QColor col;
	QRect pic;			// the picture's place and the frame's part in it, when drawn
	QRect cut;
	qreal dpr = 0;
};
static QHash<int, netInk> inkOf;

static QImage smooth(const QRect& box, qreal dpr, const std::function<void(QPainter&)>& draw) {
	QImage img = layer(box.size(), dpr);
	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.translate(-box.topLeft());
	draw(p);
	return img;
}

// over the picture: each one's lines, rings and pointer, in its colour; this side's own
// pointer is the system's
void MainWin::drawNetMarks(QPainter& pnt) {
	Video* vid = conf.zx->vid;
	if (netMarkOf.isEmpty() || (drawW <= 0) || (drawH <= 0) || (vid->vsze.y <= 0)) {
		inkOf.clear();
		return;
	}
	const std::vector<netMarkView> views = netMarksView(false);
	const double dot = drawH / (double)vid->vsze.y;
	const qreal dpr = widgetDpr(this);
	const QRect pic(drawX, drawY, drawW, drawH);
	const QRect cut(vid->lcut.x, vid->lcut.y, vid->vsze.x, vid->vsze.y);
	const markMap map = win_at;
	QSet<int> inked;
	pnt.save();
	pnt.setClipRect(pic);
	for (const netMarkView& v : views) {
		if (!v.strokes.isEmpty()) {
			inked.insert(v.id);
			netInk& k = inkOf[v.id];
			const bool same = (k.gen == v.gen) && (k.col == v.col) && (k.pic == pic) && (k.cut == cut) && (k.dpr == dpr);
			if (!same || (k.lines > v.strokes.size())) {
				// lines gone, or the picture changed: all of them again
				k = netInk();
				k.gen = v.gen;
				k.col = v.col;
				k.pic = pic;
				k.cut = cut;
				k.dpr = dpr;
			}
			if (k.lines < v.strokes.size()) {
				const QRect add = lines_box(v.strokes, k.lines, QVector<QPoint>(), map, dot) & pic;
				if (!add.isEmpty() && !k.box.contains(add)) {
					// room for them: the layers so far moved into bigger ones
					const QRect box = k.box.isEmpty() ? add : (k.box | add);
					QImage shade = layer(box.size(), dpr);
					QImage ink = layer(box.size(), dpr);
					if (!k.box.isEmpty()) {
						QPainter(&shade).drawImage(k.box.topLeft() - box.topLeft(), k.shade);
						QPainter(&ink).drawImage(k.box.topLeft() - box.topLeft(), k.ink);
					}
					k.shade = shade;
					k.ink = ink;
					k.box = box;
				}
				if (!k.box.isEmpty())
					layers_add(k.shade, k.ink, k.box.topLeft(), v.strokes, k.lines, QVector<QPoint>(), v.col, map, dot);
				k.lines = v.strokes.size();
			}
			if (!k.box.isEmpty()) layers_draw(pnt, k.box.topLeft(), k.shade, k.ink, v.alpha);
		}
		if (!v.cur.isEmpty()) lines_paint(pnt, QList<QVector<QPoint>>(), v.cur, v.col, v.alpha, map, dot, dpr, pic);
		for (const netMarkView::ring& g : v.rings) {
			const QRect box = ring_box(g, map, dot).toAlignedRect() & pic;
			if (!box.isEmpty())
				pnt.drawImage(box.topLeft(), smooth(box, dpr, [&](QPainter& p) {ring_paint(p, g, v.col, map, dot, 1.0);}));
		}
		if (v.ptr) {
			const QPointF at = map(v.at);
			const QRect box = pointer_paint(nullptr, v, dot, 1.0).translated(at).toAlignedRect() & pic;
			if (!box.isEmpty())
				pnt.drawImage(box.topLeft(), smooth(box, dpr, [&](QPainter& p) {
					p.translate(at);
					pointer_paint(&p, v, dot, 1.0);
				}));
		}
	}
	pnt.restore();
	for (auto it = inkOf.begin(); it != inkOf.end();) {
		if (inked.contains(it.key())) ++it;
		else it = inkOf.erase(it);
	}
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
static std::atomic<bool> markRecAny(false);	// markRec has some: no lock taken a frame without

static void marks_rec(QImage& img, double x0, double y0, double kx, double ky) {
	if (!markRecAny.load(std::memory_order_relaxed)) return;
	std::vector<netMarkView> views;
	{
		QMutexLocker lock(&markRecLock);
		views = markRec;		// their lines shared, not copied
	}
	if (views.empty()) return;
	QPainter pnt(&img);
	marks_paint(pnt, views, [x0, y0, kx, ky](QPoint f) {return QPointF((f.x() / 4.0 - x0) * kx, (f.y() / 4.0 - y0) * ky);}, ky, kx / ky);
}

void MainWin::netMarksPublish() {
	std::vector<netMarkView> views;
	if (conf.netplay.marksShot && vrec_wants_frames()) views = netMarksView(true);
	QMutexLocker lock(&markRecLock);
	if (views.empty() && markRec.empty()) return;
	markRec.swap(views);
	markRecAny.store(!markRec.empty());
}

// the recorder's hook: set at the start, before its thread, and never again
[[maybe_unused]] static const bool markRecHooked = (vrec_overlay = marks_rec, true);
