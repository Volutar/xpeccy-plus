#pragma once

// The cabinet drawn around the picture (Bezel). A skin is a small JSON file,
// res/bezel/<name>.json or the config's bezels/<name>.json over it; its lengths are
// hundredths of the picture's height, so the cabinet grows with the picture.
// By the glass - the black ring, the slope with the picture's reflection - the
// window's own shader draws from the skin's numbers (emw_around.cpp); the face
// with what stands on it is drawn here, by QPainter, at the window's pixels.

#include <QColor>
#include <QImage>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

struct xBezelShape {
	enum {Rect = 0, Ellipse, Poly, Text};
	enum {TopLeft = 0, TopRight, BottomLeft, BottomRight};
	int kind = Rect;
	int from = TopLeft;		// the cabinet's corner x and y are counted from
	double x = 0;			// its top left corner; negative: leftwards, upwards
	double y = 0;
	double w = 0;
	double h = 0;
	double radius = 0;
	QColor color;
	QColor color2;			// valid: color runs into it downwards
	QVector<QPointF> points;	// Poly: its corners, from the same corner of the cabinet
	QString text;			// Text: x, y its baseline's left end, h its capitals' height
	double slant = 0;		// ...leaning right by that much of its height
	double spacing = 0;		// ...its letters that much further apart
	double relief = 0;		// raised that much: lit from the top left, a shadow to the bottom right
};

struct xBezelSkin {
	QString name;
	QString title;			// what the lists show
	double ring = 0.6;		// black, between the glass and the cabinet's opening
	double openRadius = 1.8;	// the opening's corners
	QColor slopeColor = QColor(16, 16, 17);
	double slopeCorner = 0.6;	// its outer corners: the opening's radius plus this share of its width
	double shadeTop = 0.55;		// its light by side, times the color
	double shadeSide = 1.0;
	double shadeBottom = 1.6;
	double faceLeft = 9;		// the face past the slope
	double faceRight = 9;
	double faceTop = 7;
	double faceBottom = 17;
	double faceRadius = 2.5;
	QColor faceColor = QColor(52, 51, 47);
	QColor faceColor2;
	double shadow = 5;		// how far its shadow lies on what is behind
	QVector<xBezelShape> shapes;
	// false: no such skin, or not a skin (err says which); the skin is the default one then
	bool load(const QString& name, QString* err = nullptr);
	// how far above the cabinet's middle the picture's middle stands, in picture heights
	double bias() const {return (faceBottom - faceTop) / 200.0;}
};

// where a skin's parts stand around a picture: device pixels, rows from the bottom as GL counts
struct xBezelGeom {
	double ring = 0;
	double slope = 0;
	double openRad = 0;
	double slopeRad = 0;
	QRectF outer;			// the cabinet
	double outerRad = 0;
	double shadow = 0;
};

// glassRad: the radius of the screen's own corners, pixels; width: conf.vid.bezelWidth
xBezelGeom bezel_geom(const xBezelSkin& skin, const QRect& pic, double glassRad, int width);
// the face over a window of that size: premultiplied RGBA, rows from the bottom, clear past the cabinet
QImage bezel_face(const xBezelSkin& skin, const xBezelGeom& geom, const QRect& pic, const QSize& view);
// the skins there are, by name: the built-in ones, then the config's own
QStringList bezel_names();
QString bezel_title(const QString& name);
