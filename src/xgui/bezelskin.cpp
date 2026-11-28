#include "bezelskin.h"

#include "xcore/xcore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace {

const char* const kBuiltin[] = {"dark", "light"};

QString userDir() {
	return QString::fromLocal8Bit(conf.path.confDir.c_str()) + "/bezels";
}

// the config's file wins over the built-in one of the same name
QByteArray skinText(const QString& name) {
	QFile own(userDir() + "/" + name + ".json");
	if (own.open(QIODevice::ReadOnly)) return own.readAll();
	QFile res(":/res/bezel/" + name + ".json");
	if (res.open(QIODevice::ReadOnly)) return res.readAll();
	return QByteArray();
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

double num(const QJsonObject& o, const char* key, double def) {
	const QJsonValue v = o.value(QLatin1String(key));
	return v.isDouble() ? v.toDouble() : def;
}

} // anonymous namespace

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
	ring = num(o, "ring", ring);
	openRadius = num(o.value("opening").toObject(), "radius", openRadius);
	const QJsonObject sl = o.value("slope").toObject();
	QColor none;
	colors(sl.value("color"), &slopeColor, &none);
	slopeCorner = num(sl, "corner", slopeCorner);
	shadeTop = num(sl, "top", shadeTop);
	shadeSide = num(sl, "side", shadeSide);
	shadeBottom = num(sl, "bottom", shadeBottom);
	const QJsonObject fc = o.value("face").toObject();
	faceLeft = num(fc, "left", faceLeft);
	faceRight = num(fc, "right", faceRight);
	faceTop = num(fc, "top", faceTop);
	faceBottom = num(fc, "bottom", faceBottom);
	faceRadius = num(fc, "radius", faceRadius);
	shadow = num(fc, "shadow", shadow);
	colors(fc.value("color"), &faceColor, &faceColor2);
	const QJsonArray arr = o.value("shapes").toArray();
	for (const QJsonValue& v : arr) {
		const QJsonObject so = v.toObject();
		xBezelShape s;
		s.kind = (so.value("type").toString() == "ellipse") ? xBezelShape::Ellipse : xBezelShape::Rect;
		const QString from = so.value("from").toString();
		s.from = (from == "top-right") ? xBezelShape::TopRight : (from == "bottom-left") ? xBezelShape::BottomLeft
			: (from == "bottom-right") ? xBezelShape::BottomRight : xBezelShape::TopLeft;
		s.x = num(so, "x", 0);
		s.y = num(so, "y", 0);
		s.w = num(so, "w", 0);
		s.h = num(so, "h", 0);
		s.radius = num(so, "radius", 0);
		colors(so.value("color"), &s.color, &s.color2);
		if ((s.w > 0) && (s.h > 0) && s.color.isValid()) shapes.append(s);
	}
	return true;
}

xBezelGeom bezel_geom(const xBezelSkin& skin, const QRect& pic, double glassRad, int width) {
	xBezelGeom g;
	const double u = pic.height() / 100.0;
	g.ring = std::max(skin.ring * u, 2.0);
	g.slope = std::max(width / 10.0 * u, 2.0);
	// a round opening over a square corner: the ring keeps the arc off the picture
	g.openRad = std::min(std::max(glassRad + g.ring, skin.openRadius * u), glassRad + 3.4 * g.ring);
	g.slopeRad = g.openRad + skin.slopeCorner * g.slope;
	const double in = g.ring + g.slope;
	// rows from the bottom: the face's bottom part lies under the picture
	g.outer = QRectF(pic.x() - in - skin.faceLeft * u, pic.y() - in - skin.faceBottom * u,
		pic.width() + 2 * in + (skin.faceLeft + skin.faceRight) * u,
		pic.height() + 2 * in + (skin.faceTop + skin.faceBottom) * u);
	g.outerRad = skin.faceRadius * u;
	g.shadow = std::max(skin.shadow * u, 1.0);
	return g;
}

QImage bezel_face(const xBezelSkin& skin, const xBezelGeom& geom, const QRect& pic, const QSize& view) {
	QImage img(view, QImage::Format_RGBA8888_Premultiplied);
	img.fill(Qt::transparent);
	const double u = pic.height() / 100.0;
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
	p.setBrush(brushOf(skin.faceColor, skin.faceColor2, outer));
	p.drawRoundedRect(outer, geom.outerRad, geom.outerRad);
	for (const xBezelShape& s : skin.shapes) {
		const bool right = (s.from == xBezelShape::TopRight) || (s.from == xBezelShape::BottomRight);
		const bool bottom = (s.from == xBezelShape::BottomLeft) || (s.from == xBezelShape::BottomRight);
		const QRectF rc((right ? outer.right() : outer.left()) + s.x * u, (bottom ? outer.bottom() : outer.top()) + s.y * u,
			s.w * u, s.h * u);
		p.setBrush(brushOf(s.color, s.color2, rc));
		if (s.kind == xBezelShape::Ellipse) p.drawEllipse(rc);
		else p.drawRoundedRect(rc, s.radius * u, s.radius * u);
	}
	p.end();
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
	return img.flipped(Qt::Vertical);
#else
	return img.mirrored();
#endif
}

QStringList bezel_names() {
	QStringList out;
	for (const char* n : kBuiltin) out << QString::fromLatin1(n);
	const QFileInfoList own = QDir(userDir()).entryInfoList(QStringList() << "*.json", QDir::Files, QDir::Name);
	for (const QFileInfo& f : own)
		if (!out.contains(f.completeBaseName())) out << f.completeBaseName();
	return out;
}

QString bezel_title(const QString& name) {
	xBezelSkin s;
	s.load(name);
	return s.title;
}
