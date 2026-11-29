#pragma once

// The cabinet drawn around the picture (Bezel). A skin is a small JSON file,
// res/bezels/<name>.json or the config's bezels/<name>.json over it; its lengths are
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
	enum {Rect = 0, Ellipse, Poly, Text, Grille};
	enum {TopLeft = 0, TopRight, BottomLeft, BottomRight};
	int kind = Rect;
	int from = TopLeft;		// the cabinet's corner x and y are counted from
	double x = 0;			// its top left corner; negative: leftwards, upwards
	double y = 0;
	double w = 0;
	double h = 0;
	double radius = 0;		// a polygon grows by it, its corners round
	QColor color;
	QColor color2;			// valid: color runs into it downwards
	QVector<QPointF> points;	// Poly: its corners, from the same corner of the cabinet
	QString text;			// Text: x, y its baseline's left end, h its capitals' height
	double slant = 0;		// ...leaning right by that much of its height
	double spacing = 0;		// ...its letters that much further apart
	double pitch = 1;		// Grille: bars `bar` wide, that far apart, across and over them down: square holes
	double bar = 0.4;
	double relief = 0;		// raised that much: lit from the top left, a shadow to the bottom right; below 0: pressed in
};

struct xBezelSkin {
	QString name;
	QString title;			// what the lists show
	double order = 1000;		// ...and where: the lower the earlier, then by file name
	double ring = 0.6;		// black, between the glass and the cabinet's opening
	QColor slopeColor = QColor(16, 16, 17);
	double shadeTop = 0.55;		// its light by side, times the color
	double shadeSide = 1.0;
	double shadeBottom = 1.6;
	double faceLeft = 9;		// the face past the slope
	double faceRight = 9;
	double faceTop = 7;
	double faceBottom = 17;
	QColor faceColor = QColor(52, 51, 47);
	QColor faceColor2;
	double shadow = 5;		// how far its shadow lies on what is behind
	double bevel = 0;		// the cabinet's edge: a lit line along the top and left, a dark one opposite, that wide
	double edge = 0.9;		// the edge the slope starts at is that round
	// An insert of another plastic round the slope, that wide past it, a gap between it
	// and the rest of the face, both flush; 0: none
	double insertWidth = 0;
	double insertGap = 0.3;
	QColor insertColor;
	QColor insertColor2;
	QVector<xBezelShape> shapes;
	// "theme" for the face's or the slope's color: the window's own, of the style chosen
	// in Options > Appearance - the cabinet then goes with the window round it
	bool faceTheme = false;
	bool slopeTheme = false;
	QColor face1() const;		// the face's color, and what it runs into (may be invalid)
	QColor face2() const;
	QColor slope() const;
	// false: no such skin, or not a skin (err says which); the skin is the default one then
	bool load(const QString& name, QString* err = nullptr);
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
	double edge = 0;		// the width the slope turns into the face over; 0: a sharp edge
	bool flush = false;		// it runs to the window's edges: no edge of its own is drawn
};

// glass: what the cabinet's opening shows; unit: a hundredth of the picture's height, pixels;
// glassRad: the radius of the glass's own corners, pixels; width, open, slope: conf.vid.bezelDepth,
// bezelOpen, bezelSlope (the slope's width and the radii of its inner and outer corners)
xBezelGeom bezel_geom(const xBezelSkin& skin, const QRect& glass, double unit, double glassRad, int width, int open, int slope);
// the black ring's width in units for an opening of that radius: a round opening over a
// square picture must stand off it
double bezel_ring(const xBezelSkin& skin, int open);
// the face over a window of that size: premultiplied RGBA, rows from the bottom, clear past the cabinet
QImage bezel_face(const xBezelSkin& skin, const xBezelGeom& geom, double unit, const QSize& view);
// the skins there are, by name: by their `order` (the built-in ones say theirs), then by file name
QStringList bezel_names();
QString bezel_title(const QString& name);
