#include "bezelskin.h"

#include "xcore/xcore.h"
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
#include <QPolygonF>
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
	const QJsonObject in = fc.value("insert").toObject();
	insertWidth = held(num(in, "width", insertWidth), 0, 20);
	insertGap = held(num(in, "gap", insertGap), 0, 5);
	colors(in.value("color"), &insertColor, &insertColor2);
	if (!insertColor.isValid()) insertWidth = 0;
	const QJsonArray arr = o.value("shapes").toArray();
	for (const QJsonValue& v : arr) {
		const QJsonObject so = v.toObject();
		xBezelShape s;
		const QString type = so.value("type").toString();
		s.kind = (type == "ellipse") ? xBezelShape::Ellipse : (type == "poly") ? xBezelShape::Poly
			: (type == "text") ? xBezelShape::Text : (type == "grille") ? xBezelShape::Grille : xBezelShape::Rect;
		s.pitch = held(num(so, "pitch", s.pitch), 0.1, 100);
		s.bar = held(num(so, "bar", s.bar), 0.02, 100);
		const QString from = so.value("from").toString();
		s.from = (from == "top-right") ? xBezelShape::TopRight : (from == "bottom-left") ? xBezelShape::BottomLeft
			: (from == "bottom-right") ? xBezelShape::BottomRight : xBezelShape::TopLeft;
		// (a cabinet is a few picture heights at the most: nothing on it is further or bigger)
		s.x = held(num(so, "x", 0), -400, 400);
		s.y = held(num(so, "y", 0), -400, 400);
		s.w = held(num(so, "w", 0), 0, 400);
		s.h = held(num(so, "h", 0), 0, 400);
		s.radius = held(num(so, "radius", 0), 0, 100);
		s.slant = num(so, "slant", 0);
		s.spacing = num(so, "spacing", 0);
		s.relief = num(so, "relief", 0);
		s.text = so.value("text").toString();
		const QJsonArray pts = so.value("points").toArray();
		for (const QJsonValue& pv : pts) {
			const QJsonArray pt = pv.toArray();
			if (pt.size() == 2) s.points.append(QPointF(pt[0].toDouble(), pt[1].toDouble()));
		}
		colors(so.value("color"), &s.color, &s.color2);
		if (!s.color.isValid()) continue;
		if (s.kind == xBezelShape::Poly) {
			if (s.points.size() < 3) continue;
		} else if (s.kind == xBezelShape::Text) {
			if (s.text.isEmpty() || (s.h <= 0)) continue;
		} else if ((s.w <= 0) || (s.h <= 0)) {
			continue;
		}
		shapes.append(s);
	}
	return true;
}

xBezelGeom bezel_geom(const xBezelSkin& skin, const QRect& pic, double unit, double glassRad, int ring, int depth, int glassCorner, int slopeCorner) {
	xBezelGeom g;
	const double u = unit;
	// (a rim that is asked for is a pixel at the least: a line of shadow at any scale)
	g.ring = (ring > 0) ? std::max(ring / 10.0 * u, 1.0) : 0.0;
	g.slope = std::max(depth / 10.0 * u, 2.0);
	// (the rim's width out from the glass's corners, so the rim is even round them)
	g.openRad = std::max(glassRad, glassCorner / 10.0 * u) + g.ring;
	const double in = g.ring + g.slope;
	// At Glass corners' value the slope's outer corner runs with the glass as it is (the
	// look's own corners may be rounder), the slope's width out; under it it goes from
	// square to that, past it it is that much rounder (a glass under a step: over a step)
	const double s = slopeCorner / 10.0 * u;
	const double at = std::max(glassCorner / 10.0 * u, 0.2 * u);
	const double with = g.openRad + g.slope;
	const double rad = (s < at) ? with * s / at : with + s - at;
	g.slopeRad = std::min(rad, 0.5 * std::min(pic.width(), pic.height()) + in);
	// rows from the bottom: the face's bottom part lies under the picture
	g.outer = QRectF(pic.x() - in - skin.faceLeft * u, pic.y() - in - skin.faceBottom * u,
		pic.width() + 2 * in + (skin.faceLeft + skin.faceRight) * u,
		pic.height() + 2 * in + (skin.faceTop + skin.faceBottom) * u);
	g.outerRad = 0;		// the user's: conf.vid.bezelCorner, set by who draws
	g.shadow = std::max(skin.shadow * u, 1.0);
	g.edge = (skin.edge > 0) ? std::max(skin.edge * u, 1.0) : 0.0;
	return g;
}

QImage bezel_face(const xBezelSkin& skin, const xBezelGeom& geom, double unit, const QSize& view) {
	QImage img(view, QImage::Format_RGBA8888_Premultiplied);
	img.fill(Qt::transparent);
	const double u = unit;
	// QPainter's rows go down
	const QRectF outer(geom.outer.x(), view.height() - geom.outer.y() - geom.outer.height(),
		geom.outer.width(), geom.outer.height());
	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setPen(Qt::NoPen);
	auto brushOf = [](const QColor& a, const QColor& b, const QRectF& rc) -> QBrush {
		if (!b.isValid()) return QBrush(a);
		QLinearGradient gr(rc.topLeft(), rc.bottomLeft());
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
		const double rad = geom.slopeRad + 0.4 * iw;
		const QRectF ins = well.adjusted(-iw, -iw, iw, iw);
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
	for (const xBezelShape& s : skin.shapes) {
		const bool right = (s.from == xBezelShape::TopRight) || (s.from == xBezelShape::BottomRight);
		const bool bottom = (s.from == xBezelShape::BottomLeft) || (s.from == xBezelShape::BottomRight);
		const QPointF org(right ? outer.right() : outer.left(), bottom ? outer.bottom() : outer.top());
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
			// drawn as a shape, from the font the keyboards' skins carry: the same on every system
			QFont font(faceFont());
			font.setPixelSize(100);
			const double cap = QFontMetricsF(font).capHeight();
			font.setLetterSpacing(QFont::AbsoluteSpacing, s.spacing * cap / s.h);
			QPainterPath text;
			text.addText(0, 0, font, s.text);
			const double k = s.h * u / std::max(cap, 1.0);
			QTransform tr;
			tr.translate(org.x() + s.x * u, org.y() + s.y * u);
			tr.scale(k, k);
			tr.shear(-s.slant, 0);
			path = tr.map(text);
		} else if (s.kind == xBezelShape::Grille) {
			// A lattice of the face's plastic over a dark opening: bars across, then bars
			// down over them. The lower ones lie in the upper ones' shadow; the upper
			// ones have a lit and a dark edge, so the ribs show on a dark cabinet too
			const QRectF rc(org.x() + s.x * u, org.y() + s.y * u, s.w * u, s.h * u);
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
			const QRectF rc(org.x() + s.x * u, org.y() + s.y * u, s.w * u, s.h * u);
			if (s.kind == xBezelShape::Ellipse) path.addEllipse(rc);
			else path.addRoundedRect(rc, s.radius * u, s.radius * u);
		}
		if (s.relief != 0) {
			// pressed in: the light and the shadow change sides
			const double d = std::max(std::fabs(s.relief) * u, 0.75) * ((s.relief < 0) ? -1.0 : 1.0);
			p.setBrush(QColor(0, 0, 0, 120));
			p.drawPath(path.translated(d, d));
			p.setBrush(QColor(255, 255, 255, 80));
			p.drawPath(path.translated(-d, -d));
		}
		p.setBrush(brushOf(s.color, s.color2, path.boundingRect()));
		p.drawPath(path);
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
