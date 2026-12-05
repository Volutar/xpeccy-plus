#include "bezelskin.h"
#include "displaylook.h"

#include "xcore/xcore.h"
#include "xcore/vscalers.h"
#include "xapp.h"

#include <QDir>
#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLinearGradient>
#include <QPainter>
#include <QPalette>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QRadialGradient>
#include <QRegularExpression>
#include <QTransform>

#include <algorithm>
#include <cmath>

namespace {

// the kind of file a skin is: res/bezels in the build, bezels/ in the configuration
#define	BEZEL_KIND	"bezels"

// the config's file wins over the built-in one of the same name
QByteArray skinText(const QString& name) {
	QFile file(xres_path(BEZEL_KIND, name + ".json"));
	if (file.open(QIODevice::ReadOnly)) return file.readAll();
	return QByteArray();
}

// the place in the list of the built-in skin of that name; none of that name: after them
double builtinOrder(const QString& name) {
	QFile file(xres_root(BEZEL_KIND) + "/" + name + ".json");
	if (!file.open(QIODevice::ReadOnly)) return 1000;
	const QJsonValue v = QJsonDocument::fromJson(file.readAll()).object().value(QLatin1String("order"));
	return v.isDouble() ? v.toDouble() : 1000;
}

// "#rrggbb", or two of them in an array: the second is where the first runs to
void colors(const QJsonValue& v, QColor* a, QColor* b) {
	if (v.isArray()) {
		const QJsonArray arr = v.toArray();
		if (arr.size() > 0) *a = QColor(arr[0].toString());
		if (arr.size() > 1) *b = QColor(arr[1].toString());
	} else if (v.isString()) {
		*a = QColor(v.toString());
		*b = QColor();
	}
}

// the bold sans the keyboards' skins are lettered in (res/vkbd), by its family's name
QString faceFont() {
	static QString family;
	static bool tried = false;
	if (!tried) {
		tried = true;
		const int id = QFontDatabase::addApplicationFont(":/res/vkbd/keys-font.ttf");
		const QStringList fams = QFontDatabase::applicationFontFamilies(id);
		if (!fams.isEmpty()) family = fams.first();
	}
	return family;
}

// (a file is anyone's: its numbers are held to what can be drawn)
double held(double val, double lo, double hi) {
	return std::max(lo, std::min(val, hi));
}

double num(const QJsonObject& o, const char* key, double def) {
	const QJsonValue v = o.value(QLatin1String(key));
	return v.isDouble() ? v.toDouble() : def;
}

} // anonymous namespace

// the window's color in the style that is on; before the first style is applied, the palette's
static QColor themeColor() {
	const QColor color = xapp_window_color();
	return color.isValid() ? color : QApplication::palette().color(QPalette::Window);
}

QColor xBezelSkin::face1() const {
	return faceTheme ? themeColor() : faceColor;
}

QColor xBezelSkin::face2() const {
	return faceTheme ? themeColor().darker(112) : faceColor2;
}

// (the slope lies in the face's shadow: its plastic a good deal darker)
QColor xBezelSkin::slope() const {
	return slopeTheme ? themeColor().darker(200) : slopeColor;
}

bool xBezelSkin::load(const QString& nam, QString* err) {
	*this = xBezelSkin();
	name = nam;
	title = nam;
	const QByteArray text = skinText(nam);
	if (text.isEmpty()) {
		if (err) *err = QString("no bezel skin '%1'").arg(nam);
		return false;
	}
	QJsonParseError perr;
	const QJsonDocument doc = QJsonDocument::fromJson(text, &perr);
	if (!doc.isObject()) {
		if (err) *err = QString("bezel skin '%1': %2").arg(nam, perr.errorString());
		return false;
	}
	const QJsonObject o = doc.object();
	title = o.value("title").toString(nam);
	// (a file of the config's that says none, standing in for a built-in one, keeps that one's)
	order = num(o, "order", builtinOrder(nam));
	const QJsonObject sl = o.value("slope").toObject();
	QColor none;
	colors(sl.value("color"), &slopeColor, &none);
	slopeTheme = (sl.value("color").toString() == "theme");
	shadeTop = num(sl, "top", shadeTop);
	shadeSide = num(sl, "side", shadeSide);
	shadeBottom = num(sl, "bottom", shadeBottom);
	const QJsonArray sw = sl.value("widths").toArray();
	if (sw.size() == 4) {
		for (int i = 0; i < 4; i++) slopeK[i] = held(sw[i].toDouble(1), 0.5, 4);
	}
	const QJsonObject fc = o.value("face").toObject();
	// (the four of them at most as much as the picture again each way)
	faceLeft = held(num(fc, "left", faceLeft), 0, 50);
	faceRight = held(num(fc, "right", faceRight), 0, 50);
	faceTop = held(num(fc, "top", faceTop), 0, 50);
	faceBottom = held(num(fc, "bottom", faceBottom), 0, 50);
	shadow = held(num(fc, "shadow", shadow), 0, 30);
	colors(fc.value("color"), &faceColor, &faceColor2);
	faceTheme = (fc.value("color").toString() == "theme");
	bevel = held(num(fc, "bevel", bevel), 0, 5);
	edge = held(num(fc, "edge", edge), 0, 5);
	foot = held(num(fc, "foot", foot), 0, 50);
	grain = held(num(fc, "grain", grain), 0, 1);
	grainSize = held(num(fc, "grainSize", grainSize), 0.01, 2);
	sheen = held(num(fc, "sheen", sheen), 0, 1);
	const QJsonObject in = fc.value("insert").toObject();
	// one width all round, or four: left, right, top, bottom
	const QJsonArray iw = in.value("width").toArray();
	if (iw.size() == 4) {
		for (int i = 0; i < 4; i++) insertW[i] = held(iw[i].toDouble(), 0, 20);
		insertWidth = std::max(std::max(insertW[0], insertW[1]), std::max(insertW[2], insertW[3]));
	} else {
		insertWidth = held(num(in, "width", insertWidth), 0, 20);
		for (int i = 0; i < 4; i++) insertW[i] = insertWidth;
	}
	insertRadius = in.value("radius").isDouble() ? held(in.value("radius").toDouble(), 0, 50) : -1;
	insertGap = held(num(in, "gap", insertGap), 0, 5);
	colors(in.value("color"), &insertColor, &insertColor2);
	if (!insertColor.isValid()) insertWidth = 0;
	// what suits it: the sliders in units (hundredths of the picture's height), Reflection in %
	const QJsonObject st = o.value("settings").toObject();
	auto tenths = [&st](const char* key, int hi) {
		const QJsonValue v = st.value(QLatin1String(key));
		return v.isDouble() ? int(std::lround(held(v.toDouble(), 0, hi / 10.0) * 10)) : -1;
	};
	suits.depth = tenths("depth", BEZEL_DEPTH_MAX);
	if (suits.depth >= 0) suits.depth = std::max(suits.depth, BEZEL_DEPTH_MIN);
	suits.ring = tenths("ring", BEZEL_RING_MAX);
	suits.glass = tenths("glass", BEZEL_CORNER_MAX);
	suits.slope = tenths("slope", BEZEL_CORNER_MAX);
	suits.corner = tenths("corner", BEZEL_CORNER_MAX);
	suits.reflect = st.value("reflect").isDouble() ? int(std::lround(held(st.value("reflect").toDouble(), 0, 100))) : -1;
	suits.look = o.value("look").toString();
	const QJsonArray arr = o.value("shapes").toArray();
	for (const QJsonValue& v : arr) {
		const QJsonObject so = v.toObject();
		xBezelShape s;
		const QString type = so.value("type").toString();
		s.kind = (type == "ellipse") ? xBezelShape::Ellipse : (type == "poly") ? xBezelShape::Poly
			: (type == "text") ? xBezelShape::Text : (type == "grille") ? xBezelShape::Grille
			: (type == "holes") ? xBezelShape::Holes : (type == "path") ? xBezelShape::Path
			: (type == "image") ? xBezelShape::Image : xBezelShape::Rect;
		s.pitch = held(num(so, "pitch", s.pitch), 0.1, 100);
		s.bar = held(num(so, "bar", s.bar), 0.02, 100);
		const QString from = so.value("from").toString();
		s.from = (from == "top-right") ? xBezelShape::TopRight : (from == "bottom-left") ? xBezelShape::BottomLeft
			: (from == "bottom-right") ? xBezelShape::BottomRight : (from == "top") ? xBezelShape::Top
			: (from == "bottom") ? xBezelShape::Bottom : xBezelShape::TopLeft;
		s.serif = (so.value("font").toString() == "serif");
		s.stroke = held(num(so, "stroke", 0), 0, 20);
		s.across = so.value("across").toBool();
		s.glow = held(num(so, "glow", 0), 0, 50);
		// (a row of a hundred is a grille's work)
		const QJsonArray rep = so.value("repeat").toArray();
		if (rep.size() == 3) {
			s.count = std::max(1, std::min(rep[0].toInt(1), 100));
			s.dx = held(rep[1].toDouble(), -400, 400);
			s.dy = held(rep[2].toDouble(), -400, 400);
		}
		const QJsonArray ins = so.value("inset").toArray();
		const bool spans = (s.kind == xBezelShape::Rect) || (s.kind == xBezelShape::Ellipse) || (s.kind == xBezelShape::Grille)
			|| (s.kind == xBezelShape::Holes);
		if (spans && (ins.size() == 2)) {
			s.span = true;
			s.insetL = held(ins[0].toDouble(), 0, 400);
			s.insetR = held(ins[1].toDouble(), 0, 400);
		}
		s.d = so.value("d").toString();
		const QJsonArray vb = so.value("view").toArray();
		if (vb.size() == 4) s.view = QRectF(vb[0].toDouble(), vb[1].toDouble(), vb[2].toDouble(), vb[3].toDouble());
		s.file = so.value("file").toString();
		// (a cabinet is a few picture heights at the most: nothing on it is further or bigger)
		s.x = held(num(so, "x", 0), -400, 400);
		s.y = held(num(so, "y", 0), -400, 400);
		s.w = s.span ? 1.0 : held(num(so, "w", 0), 0, 400);		// (a span's width is the cabinet's)
		s.h = held(num(so, "h", 0), 0, 400);
		s.radius = held(num(so, "radius", 0), 0, 100);
		s.slant = num(so, "slant", 0);
		s.wide = held(num(so, "wide", 1), 0.3, 3);
		s.spacing = num(so, "spacing", 0);
		s.relief = num(so, "relief", 0);
		s.text = so.value("text").toString();
		const QJsonArray pts = so.value("points").toArray();
		for (const QJsonValue& pv : pts) {
			const QJsonArray pt = pv.toArray();
			if (pt.size() == 2) s.points.append(QPointF(pt[0].toDouble(), pt[1].toDouble()));
		}
		colors(so.value("color"), &s.color, &s.color2);
		if (!s.color.isValid() && (s.kind != xBezelShape::Image)) continue;
		if (s.kind == xBezelShape::Poly) {
			if (s.points.size() < 3) continue;
		} else if (s.kind == xBezelShape::Text) {
			if (s.text.isEmpty() || (s.h <= 0)) continue;
		} else if (s.kind == xBezelShape::Path) {
			if (s.d.isEmpty() || (s.view.isValid() && ((s.w <= 0) || (s.h <= 0)))) continue;
		} else if ((s.w <= 0) || (s.h <= 0)) {
			continue;
		}
		// (a file of the config's folder, by its name only)
		if ((s.kind == xBezelShape::Image) && (s.file.isEmpty() || s.file.contains('/') || s.file.contains('\\'))) continue;
		shapes.append(s);
	}
	return true;
}

xBezelGeom bezel_geom(const xBezelSkin& skin, const QRect& pic, double unit, double glassRad, int ring, int depth, int glassCorner, int slopeCorner) {
	xBezelGeom g;
	const double u = unit;
	// (a rim that is asked for is a pixel at the least: a line of shadow at any scale)
	g.ring = (ring > 0) ? std::max(ring / 10.0 * u, 1.0) : 0.0;
	// Depth is the narrowest side's width; the others are wider by what the skin says
	const double* k = skin.slopeK;
	const double kmin = std::min(std::min(k[0], k[1]), std::min(k[2], k[3]));
	g.slope = std::max(depth / 10.0 * u * kmin, 2.0);
	for (int i = 0; i < 4; i++) g.extra[i] = depth / 10.0 * u * (k[i] - kmin);
	// (the rim's width out from the glass's corners, so the rim is even round them)
	g.openRad = std::max(glassRad, glassCorner / 10.0 * u) + g.ring;
	const double in = g.ring + g.slope;
	// At Glass corners' value the slope's outer corner is concentric with the glass as drawn;
	// below it goes to square at 0 (over one step at least, so a square glass makes no jump)
	const double s = slopeCorner / 10.0 * u;
	const double at = std::max(glassCorner / 10.0 * u, 0.2 * u);
	const double with = g.openRad + g.slope;
	const double rad = (s < at) ? with * s / at : with + s - at;
	g.slopeRad = std::min(rad, 0.5 * std::min(pic.width(), pic.height()) + in);
	// rows from the bottom: the face's bottom part lies under the picture
	const double* e = g.extra;
	g.outer = QRectF(pic.x() - in - e[0] - skin.faceLeft * u, pic.y() - in - e[3] - skin.faceBottom * u,
		pic.width() + 2 * in + e[0] + e[1] + (skin.faceLeft + skin.faceRight) * u,
		pic.height() + 2 * in + e[2] + e[3] + (skin.faceTop + skin.faceBottom) * u);
	g.outerRad = 0;		// the user's: conf.vid.bezelCorner, set by who draws
	g.shadow = std::max(skin.shadow * u, 1.0);
	g.edge = (skin.edge > 0) ? std::max(skin.edge * u, 1.0) : 0.0;
	return g;
}

namespace {

// the serif a maker's name may be lettered in (res/bezels, cut down from Liberation Serif Bold)
QString serifFont() {
	static QString family;
	static bool tried = false;
	if (!tried) {
		tried = true;
		const int id = QFontDatabase::addApplicationFont(":/res/bezels/serif-font.ttf");
		const QStringList fams = QFontDatabase::applicationFontFamilies(id);
		if (!fams.isEmpty()) family = fams.first();
	}
	return family;
}

const double kPi = 3.14159265358979323846;

// An arc of SVG's - from a point to a point on an ellipse of radii rx, ry turned by phi
// degrees, the large or the small way round, sweep: the way angles grow - as curves
void svgArc(QPainterPath& path, const QPointF& from, double rx, double ry, double phi, bool large, bool sweep, const QPointF& to) {
	rx = std::fabs(rx);
	ry = std::fabs(ry);
	if ((rx < 1e-9) || (ry < 1e-9) || (from == to)) {
		path.lineTo(to);
		return;
	}
	const double a = phi * kPi / 180.0;
	const double c = std::cos(a);
	const double s = std::sin(a);
	const double hx = (from.x() - to.x()) / 2;
	const double hy = (from.y() - to.y()) / 2;
	const double x1 = c * hx + s * hy;
	const double y1 = -s * hx + c * hy;
	// radii too small for the two points: grown till they reach
	const double lam = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry);
	if (lam > 1) {
		rx *= std::sqrt(lam);
		ry *= std::sqrt(lam);
	}
	const double num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
	const double den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
	const double k = std::sqrt(std::max(0.0, num / std::max(den, 1e-12))) * ((large == sweep) ? -1.0 : 1.0);
	const double cx1 = k * rx * y1 / ry;
	const double cy1 = -k * ry * x1 / rx;
	const double cx = c * cx1 - s * cy1 + (from.x() + to.x()) / 2;
	const double cy = s * cx1 + c * cy1 + (from.y() + to.y()) / 2;
	auto angle = [](double ux, double uy, double vx, double vy) {
		return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
	};
	const double t0 = angle(1, 0, (x1 - cx1) / rx, (y1 - cy1) / ry);
	double dt = angle((x1 - cx1) / rx, (y1 - cy1) / ry, (-x1 - cx1) / rx, (-y1 - cy1) / ry);
	if (!sweep && (dt > 0)) dt -= 2 * kPi;
	if (sweep && (dt < 0)) dt += 2 * kPi;
	// at most a quarter a curve
	const int n = std::max(1, int(std::ceil(std::fabs(dt) / (kPi / 2) - 1e-9)));
	const double step = dt / n;
	const double t = 4.0 / 3.0 * std::tan(step / 4);
	auto at = [&](double th) {
		return QPointF(cx + rx * std::cos(th) * c - ry * std::sin(th) * s, cy + rx * std::cos(th) * s + ry * std::sin(th) * c);
	};
	auto tangent = [&](double th) {
		return QPointF(-rx * std::sin(th) * c - ry * std::cos(th) * s, -rx * std::sin(th) * s + ry * std::cos(th) * c);
	};
	double th = t0;
	for (int i = 0; i < n; i++) {
		const double nx = th + step;
		const QPointF end = (i == n - 1) ? to : at(nx);
		path.cubicTo(at(th) + t * tangent(th), end - t * tangent(nx), end);
		th = nx;
	}
}

// SVG path data (M L H V C S Q T A Z; capitals absolute, small letters relative) as a path:
// what a skin's "path" shape is drawn from. A part that does not read ends it there
QPainterPath svgPath(const QString& d) {
	static const QRegularExpression number(QStringLiteral(R"(\G[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?)"));
	static const QString letters = QStringLiteral("MmLlHhVvCcSsQqTtAaZz");
	QStringList cmds;
	QVector<double> nums;
	QVector<int> at;		// where each command's numbers start
	int arg = 0;			// the number's place among its command's
	for (int i = 0; i < d.size();) {
		const QChar ch = d[i];
		if (ch.isSpace() || (ch == ',')) {
			i++;
		} else if (letters.contains(ch)) {
			cmds << QString(ch);
			at << nums.size();
			arg = 0;
			i++;
		} else if (cmds.isEmpty()) {
			break;
		} else if ((cmds.last()[0].toLower() == 'a') && ((arg % 7 == 3) || (arg % 7 == 4)) && ((ch == '0') || (ch == '1'))) {
			// an arc's two flags are a figure each, at times written together ("a5 5 0 015 5")
			nums << ((ch == '1') ? 1.0 : 0.0);
			arg++;
			i++;
		} else {
			const QRegularExpressionMatch m = number.match(d, i);
			if (!m.hasMatch()) break;
			nums << m.captured(0).toDouble();
			arg++;
			i += m.capturedLength(0);
		}
	}
	at << nums.size();
	QPainterPath path;
	QPointF cur, start, ctrl;
	QChar last;
	for (int ci = 0; ci < cmds.size(); ci++) {
		const QChar cmd = cmds[ci][0];
		const bool rel = cmd.isLower();
		const QChar up = cmd.toUpper();
		int i = at[ci];
		const int end = at[ci + 1];
		if (up == 'Z') {
			path.closeSubpath();
			cur = start;
			last = up;
			continue;
		}
		const int need = (up == 'H' || up == 'V') ? 1 : (up == 'C') ? 6 : (up == 'S' || up == 'Q') ? 4 : (up == 'A') ? 7 : 2;
		bool first = true;
		while (end - i >= need) {
			const QPointF base = rel ? cur : QPointF(0, 0);
			auto pt = [&](int n) { return base + QPointF(nums[i + n], nums[i + n + 1]); };
			QChar kind = up;
			if ((up == 'M') && !first) kind = 'L';	// more pairs after a move: lines
			if (kind == 'M') {
				cur = pt(0);
				start = cur;
				path.moveTo(cur);
			} else if (kind == 'L') {
				cur = pt(0);
				path.lineTo(cur);
			} else if (kind == 'H') {
				cur.setX((rel ? cur.x() : 0) + nums[i]);
				path.lineTo(cur);
			} else if (kind == 'V') {
				cur.setY((rel ? cur.y() : 0) + nums[i]);
				path.lineTo(cur);
			} else if (kind == 'C') {
				ctrl = pt(2);
				const QPointF e = pt(4);
				path.cubicTo(pt(0), ctrl, e);
				cur = e;
			} else if (kind == 'S') {
				const QPointF c1 = (last == 'C' || last == 'S') ? 2 * cur - ctrl : cur;
				ctrl = pt(0);
				const QPointF e = pt(2);
				path.cubicTo(c1, ctrl, e);
				cur = e;
			} else if (kind == 'Q') {
				ctrl = pt(0);
				const QPointF e = pt(2);
				path.quadTo(ctrl, e);
				cur = e;
			} else if (kind == 'T') {
				ctrl = (last == 'Q' || last == 'T') ? 2 * cur - ctrl : cur;
				const QPointF e = pt(0);
				path.quadTo(ctrl, e);
				cur = e;
			} else if (kind == 'A') {
				const QPointF e = base + QPointF(nums[i + 5], nums[i + 6]);
				svgArc(path, cur, nums[i], nums[i + 1], nums[i + 2], nums[i + 3] != 0, nums[i + 4] != 0, e);
				cur = e;
			}
			last = kind;
			i += need;
			first = false;
		}
		if (end > i) break;		// numbers left over that make no whole step
	}
	return path;
}

// specks of light and shade, the same every time: what the plastic's grain is laid from
const QImage& grainTile() {
	static QImage tile;
	if (tile.isNull()) {
		tile = QImage(256, 256, QImage::Format_ARGB32_Premultiplied);
		quint32 seed = 0x2545F491u;
		for (int y = 0; y < tile.height(); y++) {
			QRgb* row = reinterpret_cast<QRgb*>(tile.scanLine(y));
			for (int x = 0; x < tile.width(); x++) {
				seed ^= seed << 13;
				seed ^= seed >> 17;
				seed ^= seed << 5;
				const int v = int(seed % 511) - 255;		// -255 .. 255: dark .. light
				const int a = std::abs(v);
				const int c = (v > 0) ? a : 0;			// premultiplied white, or black
				row[x] = qRgba(c, c, c, a);
			}
		}
	}
	return tile;
}

} // anonymous namespace

QImage bezel_face(const xBezelSkin& skin, const xBezelGeom& geom, double unit, const QSize& view, bool dark) {
	QImage img(view, QImage::Format_RGBA8888_Premultiplied);
	img.fill(Qt::transparent);
	const double u = unit;
	// QPainter's rows go down
	const QRectF outer(geom.outer.x(), view.height() - geom.outer.y() - geom.outer.height(),
		geom.outer.width(), geom.outer.height());
	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setPen(Qt::NoPen);
	auto brushOf = [](const QColor& a, const QColor& b, const QRectF& rc, bool across = false) -> QBrush {
		if (!b.isValid()) return QBrush(a);
		QLinearGradient gr(rc.topLeft(), across ? rc.topRight() : rc.bottomLeft());
		gr.setColorAt(0, a);
		gr.setColorAt(1, b);
		return QBrush(gr);
	};
	p.setBrush(brushOf(skin.face1(), skin.face2(), outer));
	p.drawRoundedRect(outer, geom.outerRad, geom.outerRad);
	// an edge that stands up: lit from the top left, dark to the bottom right
	auto edgeOf = [&p](const QRectF& rc, double rad, double w, bool raised) {
		if (w <= 0) return;
		QLinearGradient gr(rc.topLeft(), rc.bottomRight());
		const QColor lit(255, 255, 255, 70);
		const QColor dark(0, 0, 0, 95);
		gr.setColorAt(0.0, raised ? lit : dark);
		gr.setColorAt(0.45, QColor(128, 128, 128, 0));
		gr.setColorAt(0.55, QColor(128, 128, 128, 0));
		gr.setColorAt(1.0, raised ? dark : lit);
		QPen pen(QBrush(gr), w);
		pen.setJoinStyle(Qt::RoundJoin);
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		const double in = w / 2;
		p.drawRoundedRect(rc.adjusted(in, in, -in, -in), std::max(rad - in, 0.0), std::max(rad - in, 0.0));
		p.setPen(Qt::NoPen);
	};
	if (!geom.flush) edgeOf(outer, geom.outerRad, skin.bevel * u, true);
	// the slope's outer edge, and a frame standing round it
	const QRectF well(outer.left() + skin.faceLeft * u, outer.top() + skin.faceTop * u,
		outer.width() - (skin.faceLeft + skin.faceRight) * u, outer.height() - (skin.faceTop + skin.faceBottom) * u);
	if (skin.insertWidth > 0) {
		const double iw = skin.insertWidth * u;
		const double gap = std::max(skin.insertGap * u, 1.0);
		const double rad = (skin.insertRadius >= 0) ? skin.insertRadius * u : geom.slopeRad + 0.4 * iw;
		const double* w = skin.insertW;
		const QRectF ins = well.adjusted(-w[0] * u, -w[2] * u, w[1] * u, w[3] * u);
		// the gap: a channel in the face's own plastic - its floor dark, the wall under
		// the light's side in shadow, the far one lit, and the insert standing up out of it
		const QRectF groove = ins.adjusted(-gap, -gap, gap, gap);
		p.setBrush(skin.face1().darker(240));
		p.drawRoundedRect(groove, rad + gap, rad + gap);
		const double wall = std::max(gap * 0.4, 0.75);
		edgeOf(groove, rad + gap, wall, false);
		edgeOf(ins.adjusted(-wall, -wall, wall, wall), rad + wall, wall, true);
		p.setBrush(brushOf(skin.insertColor, skin.insertColor2, ins));
		p.drawRoundedRect(ins, rad, rad);
	}
	QVector<QPair<const xBezelShape*, QPainterPath> > lamps;	// lit in the end
	for (const xBezelShape& s : skin.shapes) {
		const bool right = (s.from == xBezelShape::TopRight) || (s.from == xBezelShape::BottomRight);
		const bool bottom = (s.from == xBezelShape::BottomLeft) || (s.from == xBezelShape::BottomRight) || (s.from == xBezelShape::Bottom);
		const bool middle = (s.from == xBezelShape::Top) || (s.from == xBezelShape::Bottom);
		const QPointF org0(middle ? outer.center().x() : right ? outer.right() : outer.left(), bottom ? outer.bottom() : outer.top());
		// its rectangle: x, y, w, h from that corner, or as wide as the cabinet but for its insets
		auto place = [&](const QPointF& org) {
			return s.span ? QRectF(outer.left() + s.insetL * u, org.y() + s.y * u, outer.width() - (s.insetL + s.insetR) * u, s.h * u)
				: QRectF(org.x() + s.x * u, org.y() + s.y * u, s.w * u, s.h * u);
		};
		for (int rep = 0; rep < s.count; rep++) {
		const QPointF org = org0 + QPointF(s.dx * rep, s.dy * rep) * u;
		QPainterPath path;
		if (s.kind == xBezelShape::Poly) {
			QPolygonF poly;
			for (const QPointF& pt : s.points) poly << (org + pt * u);
			path.addPolygon(poly);
			path.closeSubpath();
			if (s.radius > 0) {
				// a pen with round joins drawn along its outline, and the two as one shape
				QPainterPathStroker pen;
				pen.setWidth(2 * s.radius * u);
				pen.setJoinStyle(Qt::RoundJoin);
				path = path.united(pen.createStroke(path)).simplified();
			}
		} else if (s.kind == xBezelShape::Text) {
			// drawn as a shape, from a font the build carries: the same on every system
			QFont font(s.serif ? serifFont() : faceFont());
			font.setPixelSize(100);
			const double cap = QFontMetricsF(font).capHeight();
			font.setLetterSpacing(QFont::AbsoluteSpacing, s.spacing * cap / s.h);
			QPainterPath text;
			text.addText(0, 0, font, s.text);
			const double k = s.h * u / std::max(cap, 1.0);
			QTransform tr;
			tr.translate(org.x() + s.x * u, org.y() + s.y * u);
			tr.scale(k * s.wide, k);
			tr.shear(-s.slant, 0);
			path = tr.map(text);
		} else if (s.kind == xBezelShape::Path) {
			// its own numbers in the box `view` fitted into x, y, w, h; with no box, units from x, y
			QTransform tr;
			tr.translate(org.x() + s.x * u, org.y() + s.y * u);
			if (s.view.isValid()) {
				tr.scale(s.w * u / s.view.width(), s.h * u / s.view.height());
				tr.translate(-s.view.x(), -s.view.y());
			} else {
				tr.scale(u, u);
			}
			path = tr.map(svgPath(s.d));
		} else if (s.kind == xBezelShape::Image) {
			// the user's own picture, smoothly scaled into its place (not ours to make sharp)
			const QImage pic(xres_path(BEZEL_KIND, s.file));
			if (!pic.isNull()) {
				p.setRenderHint(QPainter::SmoothPixmapTransform, true);
				p.drawImage(QRectF(org.x() + s.x * u, org.y() + s.y * u, s.w * u, s.h * u), pic);
				p.setRenderHint(QPainter::SmoothPixmapTransform, false);
			}
			continue;
		} else if (s.kind == xBezelShape::Holes) {
			// Round holes in a sheet, in rows, `pitch` apart: each dark, its wall away from
			// the light lit. Too small to tell apart: the sheet as gray as the holes make it
			const QRectF rc = place(org);
			const double pitch = s.pitch * u;
			const double dia = std::min(s.bar * u, pitch);
			const QColor sheet = s.color2.isValid() ? s.color2 : skin.face2().isValid() ? skin.face2() : skin.face1();
			const int nx = std::max(1, int((rc.width() - dia) / pitch) + 1);
			const int ny = std::max(1, int((rc.height() - dia) / pitch) + 1);
			// (more holes than that are a long time to draw: the sheet as a whole then)
			if ((pitch < 3.0) || (double(nx) * ny > 40000)) {
				const double share = 0.785 * (dia * dia) / (pitch * pitch);
				QColor mix;
				mix.setRgbF(sheet.redF() + (s.color.redF() - sheet.redF()) * share, sheet.greenF() + (s.color.greenF() - sheet.greenF()) * share,
					sheet.blueF() + (s.color.blueF() - sheet.blueF()) * share);
				p.setBrush(mix);
				p.drawRect(rc);
				continue;
			}
			const double x0 = rc.center().x() - ((nx - 1) * pitch) / 2;
			const double y0 = rc.center().y() - ((ny - 1) * pitch) / 2;
			const double wall = std::max(0.12 * dia, 0.6);
			for (int j = 0; j < ny; j++) {
				for (int i = 0; i < nx; i++) {
					const QRectF h(x0 + i * pitch - dia / 2, y0 + j * pitch - dia / 2, dia, dia);
					p.setBrush(QColor(255, 255, 255, 60));
					p.drawEllipse(h);
					p.setBrush(s.color);
					p.drawEllipse(h.translated(-wall, -wall).adjusted(wall, wall, 0, 0));
				}
			}
			continue;
		} else if (s.kind == xBezelShape::Grille) {
			// A lattice of the face's plastic over a dark opening: bars across, then bars
			// down over them. The lower ones lie in the upper ones' shadow; the upper
			// ones have a lit and a dark edge, so the ribs show on a dark cabinet too
			const QRectF rc = place(org);
			const double pitch = std::max(s.pitch * u, 3.0);
			const double bar = std::min(std::max(s.bar * u, 1.0), pitch - 1.0);
			const double line = std::max(0.07 * u, 0.6);
			// (a lattice finer than that is a gray field, and a long time to draw)
			const int nx = std::min(std::max(1, int((rc.width() + pitch - bar) / pitch)), 400);
			const int ny = std::min(std::max(1, int((rc.height() + pitch - bar) / pitch)), 400);
			// the holes whole: the lattice starts and ends with a bar
			const QRectF in(rc.center().x() - ((nx - 1) * pitch + bar) / 2, rc.center().y() - ((ny - 1) * pitch + bar) / 2,
				(nx - 1) * pitch + bar, (ny - 1) * pitch + bar);
			p.setBrush(s.color);
			p.drawRect(in);
			const QColor upper = skin.face2().isValid() ? skin.face2() : skin.face1();
			for (int j = 0; j < ny; j++) {
				const QRectF b(in.left(), in.top() + j * pitch, in.width(), bar);
				p.setBrush(upper.darker(150));
				p.drawRect(b);
				p.setBrush(QColor(255, 255, 255, 28));
				p.drawRect(QRectF(b.left(), b.top(), b.width(), line));
			}
			for (int i = 0; i < nx; i++) {
				const QRectF b(in.left() + i * pitch, in.top(), bar, in.height());
				// its shadow on what lies under it, to the right
				p.setBrush(QColor(0, 0, 0, 90));
				p.drawRect(QRectF(b.right(), b.top(), line * 1.5, b.height()));
				p.setBrush(upper);
				p.drawRect(b);
				p.setBrush(QColor(255, 255, 255, 75));
				p.drawRect(QRectF(b.left(), b.top(), line, b.height()));
				p.setBrush(QColor(0, 0, 0, 80));
				p.drawRect(QRectF(b.right() - line, b.top(), line, b.height()));
			}
			// the opening's own edge: pressed into the face
			edgeOf(in.adjusted(-line, -line, line, line), 0, line, false);
			continue;
		} else {
			const QRectF rc = place(org);
			if (s.kind == xBezelShape::Ellipse) path.addEllipse(rc);
			else path.addRoundedRect(rc, s.radius * u, s.radius * u);
		}
		if (s.stroke > 0) {
			// an outline: a line at least a pixel wide, a thinner one as much fainter
			const double w = s.stroke * u;
			QColor a = s.color;
			QColor b = s.color2;
			if (w < 1.0) {
				a.setAlphaF(a.alphaF() * w);
				if (b.isValid()) b.setAlphaF(b.alphaF() * w);
			}
			QPen pen(brushOf(a, b, path.boundingRect(), s.across), std::max(w, 1.0));
			pen.setJoinStyle(Qt::RoundJoin);
			p.setPen(pen);
			p.setBrush(Qt::NoBrush);
			p.drawPath(path);
			p.setPen(Qt::NoPen);
			continue;
		}
		if (s.relief != 0) {
			// pressed in: the light and the shadow change sides
			const double d = std::max(std::fabs(s.relief) * u, 0.75) * ((s.relief < 0) ? -1.0 : 1.0);
			p.setBrush(QColor(0, 0, 0, 120));
			p.drawPath(path.translated(d, d));
			p.setBrush(QColor(255, 255, 255, 80));
			p.drawPath(path.translated(-d, -d));
		}
		p.setBrush(brushOf(s.color, s.color2, path.boundingRect(), s.across));
		p.drawPath(path);
		if (s.glow > 0) lamps.append(qMakePair(&s, path));
		}
	}
	// What lies over all the plastic, on what is drawn only: broad bands of light, the grain
	p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
	if (skin.sheen > 0) {
		QLinearGradient gr(outer.topLeft(), outer.bottomRight());
		const int a = int(255 * skin.sheen);
		gr.setColorAt(0.18, QColor(255, 255, 255, 0));
		gr.setColorAt(0.30, QColor(255, 255, 255, a));
		gr.setColorAt(0.42, QColor(255, 255, 255, 0));
		gr.setColorAt(0.60, QColor(255, 255, 255, 0));
		gr.setColorAt(0.68, QColor(255, 255, 255, a * 6 / 10));
		gr.setColorAt(0.76, QColor(255, 255, 255, 0));
		p.setBrush(gr);
		p.drawRect(QRectF(0, 0, view.width(), view.height()));
	}
	if (skin.grain > 0) {
		// a speck grows with the cabinet, a pixel at the least: the same plastic at any size
		const double sz = std::max(skin.grainSize * u, 1.0);
		QBrush br(grainTile());
		br.setTransform(QTransform::fromScale(sz, sz));
		p.setRenderHint(QPainter::SmoothPixmapTransform, sz > 1.5);
		p.setOpacity(skin.grain);
		p.setBrush(br);
		p.drawRect(QRectF(0, 0, view.width(), view.height()));
		p.setOpacity(1.0);
		p.setRenderHint(QPainter::SmoothPixmapTransform, false);
	}
	// A dark room: the plastic in a dim warm light, a little more of it by the screen
	if (dark) {
		const QPointF mid = well.center();
		QRadialGradient gr(mid, std::max(outer.width(), outer.height()) * 0.75);
		gr.setColorAt(0.0, QColor(24, 20, 16, int(255 * (1.0 - 1.6 * BEZEL_DARK_LIGHT))));
		gr.setColorAt(1.0, QColor(10, 8, 7, int(255 * (1.0 - 0.6 * BEZEL_DARK_LIGHT))));
		p.setBrush(gr);
		p.drawRect(QRectF(0, 0, view.width(), view.height()));
	}
	// The lamps: lit over the dark, their light round them added - more of it in the dark
	p.setCompositionMode(QPainter::CompositionMode_SourceOver);
	for (const auto& lamp : lamps) {
		const xBezelShape& s = *lamp.first;
		if (dark) {
			p.setBrush(brushOf(s.color, s.color2, lamp.second.boundingRect(), s.across));
			p.drawPath(lamp.second);
		}
		const QRectF bb = lamp.second.boundingRect();
		const double r = 0.5 * std::max(bb.width(), bb.height()) + s.glow * u;
		QRadialGradient gr(bb.center(), r);
		QColor c = s.color;
		c.setAlphaF(dark ? 0.75 : 0.3);
		gr.setColorAt(0.0, c);
		c.setAlphaF(dark ? 0.25 : 0.08);
		gr.setColorAt(0.35, c);
		c.setAlphaF(0.0);
		gr.setColorAt(1.0, c);
		p.setCompositionMode(QPainter::CompositionMode_Plus);
		p.setBrush(gr);
		p.drawEllipse(bb.center(), r, r);
		p.setCompositionMode(QPainter::CompositionMode_SourceOver);
	}
	p.end();
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
	return img.flipped(Qt::Vertical);
#else
	return img.mirrored();
#endif
}

QStringList bezel_names() {
	QList<QPair<double, QString> > rows;
	// (by file name already)
	for (const QString& file : xres_list(BEZEL_KIND, QStringList() << "*.json")) {
		const QString name = QFileInfo(file).completeBaseName();
		if (name == "none") continue;		// the config's word for no cabinet
		xBezelSkin s;
		s.load(name);
		rows << qMakePair(s.order, name);
	}
	std::stable_sort(rows.begin(), rows.end(), [](const QPair<double, QString>& a, const QPair<double, QString>& b) {return a.first < b.first;});
	QStringList out;
	for (const auto& r : rows) out << r.second;
	return out;
}

QString bezel_title(const QString& name) {
	xBezelSkin s;
	s.load(name);
	return s.title;
}

// ---------------------------------------------------------------- each skin's settings

namespace {

#define	BEZEL_STORE	"values.conf"

// the sliders' names in the store, by xBezelSheet's order
const char* const storeKey[] = {"depth", "ring", "glass", "slope", "corner", "reflect"};
const int storeKeys = 6;

xBezelStore store;
bool storeRead = false;
bool storeDirty = false;
QMap<QString, xBezelSuits> suitsOf;		// what each skin says, read once

QString storePath() {
	return xres_dir(BEZEL_KIND) + "/" + BEZEL_STORE;
}

const xBezelSuits& suits(const QString& name) {
	auto it = suitsOf.find(name);
	if (it == suitsOf.end()) {
		xBezelSkin s;
		s.load(name);
		it = suitsOf.insert(name, s.suits);
	}
	return it.value();
}

int defaultOf(int i) {
	const int def[storeKeys] = {BEZEL_DEPTH_DEF, BEZEL_RING_DEF, BEZEL_GLASS_DEF, BEZEL_SLOPE_DEF, BEZEL_CORNER_DEF, BEZEL_REFLECT_DEF};
	return def[i];
}

// a value within its slider's range (a skin's own or values.conf's, written by hand)
int heldOf(int i, int v) {
	const int lo[storeKeys] = {BEZEL_DEPTH_MIN, 0, 0, 0, 0, 0};
	const int hi[storeKeys] = {BEZEL_DEPTH_MAX, BEZEL_RING_MAX, BEZEL_CORNER_MAX, BEZEL_CORNER_MAX, BEZEL_CORNER_MAX, 100};
	return std::min(std::max(v, lo[i]), hi[i]);
}

// the store's section for no cabinet: the look that was on without one ("none" names no skin)
const QString noneKey = QStringLiteral("none");

int* confOf(int i) {
	int* val[storeKeys] = {&conf.vid.bezelDepth, &conf.vid.bezelRing, &conf.vid.bezelGlass, &conf.vid.bezelSlope,
		&conf.vid.bezelCorner, &conf.vid.bezelReflect};
	return val[i];
}

void storeKeep(const QString& name, const QString& key, const QString& val, bool own) {
	if (own) {
		// (back at its own: nothing kept, no empty section either)
		auto it = store.find(name);
		if ((it == store.end()) || !it->contains(key)) return;
		it->remove(key);
		if (it->isEmpty()) store.erase(it);
	} else {
		QMap<QString, QString>& sect = store[name];
		if (sect.value(key) == val) return;
		sect[key] = val;
	}
	storeDirty = true;
}

// "[skin]" and "key = value" lines. The skin that is on keeps the values the configuration
// has (one of before, without the file, or one imported), so nothing moves
void storeRead_() {
	if (storeRead) return;
	storeRead = true;
	QFile file(storePath());
	if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		QString sect;
		while (!file.atEnd()) {
			const QString line = QString::fromUtf8(file.readLine()).trimmed();
			if (line.isEmpty() || line.startsWith('#')) continue;
			if (line.startsWith('[') && line.endsWith(']')) {
				sect = line.mid(1, line.size() - 2);
				continue;
			}
			const int eq = line.indexOf('=');
			if ((eq > 0) && !sect.isEmpty()) store[sect][line.left(eq).trimmed()] = line.mid(eq + 1).trimmed();
		}
	}
	const QString cur = QString::fromStdString(conf.vid.bezel);
	if (!cur.isEmpty()) {
		for (int i = 0; i < storeKeys; i++) bezel_keep(cur, i, *confOf(i));
	}
}

} // anonymous namespace

int bezel_own(const QString& name, int i) {
	if ((i < 0) || (i >= storeKeys)) return 0;
	const xBezelSuits& s = suits(name);
	const int own[storeKeys] = {s.depth, s.ring, s.glass, s.slope, s.corner, s.reflect};
	return (own[i] >= 0) ? heldOf(i, own[i]) : defaultOf(i);
}

int bezel_value(const QString& name, int i) {
	storeRead_();
	if ((i < 0) || (i >= storeKeys)) return 0;
	bool ok = false;
	const int val = store.value(name).value(storeKey[i]).toInt(&ok);
	return ok ? heldOf(i, val) : bezel_own(name, i);
}

void bezel_keep(const QString& name, int i, int value) {
	if (name.isEmpty() || (i < 0) || (i >= storeKeys)) return;
	storeRead_();
	storeKeep(name, storeKey[i], QString::number(value), value == bezel_own(name, i));
}

void bezel_keep_look(const QString& name, const QString& lookId, const QString& lookTitle) {
	storeRead_();
	// (no cabinet keeps its look too, for when the last one is taken away)
	const QString key = name.isEmpty() ? noneKey : name;
	const QString own = name.isEmpty() ? QString() : suits(name).look;
	storeKeep(key, "look", lookId, !own.isEmpty() && ((own == lookTitle) || (own == lookId)));
}

QString bezel_look(const QString& name) {
	storeRead_();
	if (name.isEmpty()) return store.value(noneKey).value("look");
	const QString kept = store.value(name).value("look");
	return kept.isEmpty() ? suits(name).look : kept;
}

bool bezel_pick(const QString& name) {
	const xLook was = look_current();
	const QString left = QString::fromStdString(conf.vid.bezel);
	if (left != name) bezel_keep_look(left, was.file + "#" + was.preset, was.title);
	conf.vid.bezel = name.toStdString();
	if (!name.isEmpty()) {
		for (int i = 0; i < storeKeys; i++) *confOf(i) = bezel_value(name, i);
	}
	// a look kept is "file#preset", the one a skin names is a title of the Display list
	const QString want = bezel_look(name);
	if (want.isEmpty() || !conf.vid.shd_support) return false;
	for (const xLook& lk : look_list()) {
		if ((lk.title != want) && (lk.file + "#" + lk.preset != want)) continue;
		if (lk == was) return false;
		look_choose(lk);
		return true;
	}
	return false;
}

void bezel_reset(const QString& name) {
	storeRead_();
	for (int i = 0; i < storeKeys; i++) storeKeep(name, storeKey[i], QString(), true);
}

xBezelStore bezel_store_take() {
	storeRead_();
	return store;
}

void bezel_store_put(const xBezelStore& was) {
	storeRead_();
	if (store == was) return;
	store = was;
	storeDirty = true;
}

void bezel_store_save() {
	if (!storeDirty) return;
	QDir().mkpath(xres_dir(BEZEL_KIND));
	QFile file(storePath());
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return;
	QByteArray out("# The Bezel settings changed, by cabinet\n");
	for (auto it = store.constBegin(); it != store.constEnd(); ++it) {
		out += "\n[" + it.key().toUtf8() + "]\n";
		for (auto kv = it.value().constBegin(); kv != it.value().constEnd(); ++kv)
			out += kv.key().toUtf8() + " = " + kv.value().toUtf8() + "\n";
	}
	file.write(out);
	storeDirty = false;
}

void bezel_store_read() {
	storeRead_();
}

void bezel_store_reload() {
	store.clear();
	suitsOf.clear();
	storeRead = false;
	storeDirty = false;
}
