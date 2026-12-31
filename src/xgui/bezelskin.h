#pragma once

// The cabinet drawn around the picture (Bezel). A skin is a small JSON file,
// res/bezels/<name>.json or the config's bezels/<name>.json over it; its lengths are
// hundredths of the glass's height, so the cabinet grows with the picture.
// By the glass - the black rim, the slope with the picture's reflection - the
// window's own shader draws from the skin's numbers (emw_around.cpp); the face
// with what stands on it is drawn here, by QPainter, at the window's pixels.

#include <QColor>
#include <QImage>
#include <QMap>
#include <QPainterPath>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

struct xBezelShape {
	enum {Rect = 0, Ellipse, Poly, Text, Grille, Holes, Path, Image};
	enum {TopLeft = 0, TopRight, BottomLeft, BottomRight, Top, Bottom};
	int kind = Rect;
	int from = TopLeft;		// the cabinet's corner x and y are counted from; Top, Bottom: that edge's middle
	double x = 0;			// its top left corner; negative: leftwards, upwards
	double y = 0;
	double w = 0;
	double h = 0;
	double radius = 0;		// a polygon grows by it, its corners round
	double downTo = -1;		// (from the top) its bottom that far above the cabinet's, h unused
	double radiusB = -1;		// a rect's bottom corners' (or holes'), where not as its top ones (radius)
	QColor color;
	QColor color2;			// valid: color runs into it downwards
	QVector<QColor> stops;		// three colors or more: color through them to color2, evenly
	bool radial = false;		// the colors run from a point up left of the middle outwards
	double shine = 0;		// a gloss over its upper half, that strong
	double drop = 0;		// a soft shadow that far below it, on what is behind
	int knurl = 0;			// Ellipse: that many grooves round its rim
	bool center = false;		// Text: x is its middle, not its left end
	QVector<QPointF> points;	// Poly: its corners, from the same corner of the cabinet
	QString text;			// Text: x, y its baseline's left end, h its capitals' height
	double slant = 0;		// ...leaning right by that much of its height
	double wide = 1;		// ...its letters that much wider
	double spacing = 0;		// ...its letters that much further apart
	bool serif = false;		// ...in the serif font, not the keyboards' sans
	double pitch = 1;		// Grille: bars `bar` wide, that far apart, across and over them down: square holes
	double bar = 0.4;		// ...Holes: round holes that wide, `pitch` apart, in rows
	bool stagger = false;		// ...every other row half a pitch along: the holes in triangles
	double relief = 0;		// raised that much: lit from the top left, a shadow to the bottom right; below 0: pressed in
	double stroke = 0;		// an outline that wide instead of a fill
	bool tube = false;		// ...a round bar along the outline: its colors from the rim in to the lit crest
	bool across = false;		// the colors run left to right, not down
	bool clip = false;		// painted on the cabinet only, not past its outline (light, shade)
	bool onAir = false;		// drawn only while a video recording runs (a tally lamp)
	double glow = 0;		// a lamp: a halo that far round it, its light added
	double lit = 0;			// lit from behind: in a dark room it keeps that much of its own light
	bool span = false;		// as wide as the cabinet, but for insetL and insetR at its sides (x, w unused)
	double insetL = 0;
	double insetR = 0;
	int count = 1;			// drawn that many times, each (dx, dy) on from the one before
	double dx = 0;
	double dy = 0;
	QString d;			// Path: SVG path data, in the box `view` fitted into x, y, w, h
	QRectF view;			// ...invalid: its numbers are units, from x, y
	QString file;			// Image: a PNG of the config's bezels/, fitted into x, y, w, h
	// made once when the skin is read: Path's outline in its own numbers, Text's at 100 pixels
	// (cap: its capitals' height there), Image's picture
	QPainterPath outline;
	double cap = 1;
	QImage image;
};

// The sliders conf.vid.bezel* by xBezelSheet's order (Depth .. Blur) that a skin has, then Backdrop and its light's color
#define	BEZEL_BACKDROP	7
#define	BEZEL_LIGHT	8
#define	BEZEL_VALUES	9

// what a skin says suits it, by the order above (the sliders in their tenths); -1: not said
struct xBezelSuits {
	int v[BEZEL_VALUES] = {-1, -1, -1, -1, -1, -1, -1, -1, -1};
};

struct xBezelSkin {
	QString name;
	QString title;			// what the lists show
	double order = 1000;		// ...and where: the lower the earlier, then by file name
	QColor slopeColor = QColor(16, 16, 17);
	double shadeTop = 0.55;		// its light by side, times the color
	double shadeSide = 1.0;
	double shadeBottom = 1.6;
	double shadeRight = -1;		// ...the right side's, where it is not the left's (side)
	double slopeK[4] = {1, 1, 1, 1};	// its width by side - left, right, top, bottom - times Depth
	double faceLeft = 9;		// the face past the slope
	double faceRight = 9;
	double faceTop = 7;
	double faceBottom = 17;
	double chamfer[4] = {0, 0, 0, 0};	// its corners cut off: the top ones across and down, the bottom ones; 0: round
	QColor faceColor = QColor(52, 51, 47);
	QColor faceColor2;
	double shadow = 5;		// how far its shadow lies on what is behind
	double bevel = 0;		// the cabinet's edge: a lit line along the top and left, a dark one opposite, that wide
	double edge = 0.9;		// the edge the slope starts at is that round
	double foot = 0;		// room under the cabinet, for what stands below it (feet)
	double glassAspect = 4.0 / 3.0;	// its glass's shape, width by height; 0: the picture's
	double ringCorner = -1;		// the black rim's outer corners' radius; -1: round the glass's (as wide all round)
	double grain = 0;		// the plastic's grain: how strong...
	double grainSize = 0.08;	// ...and how big a speck is, at least a pixel
	double sheen = 0;		// broad bands of light across it, that strong
	// An insert of another plastic round the slope, that wide past it (left, right, top,
	// bottom), a gap between it and the rest of the face, both flush; 0: none
	double insertWidth = 0;
	double insertW[4] = {0, 0, 0, 0};
	double insertRadius = -1;	// its outer corners' radius; below 0: by its width
	double insertGap = 0.3;
	QColor insertColor;
	QColor insertColor2;
	QVector<xBezelShape> shapes;
	bool onAir = false;		// some of them are drawn only while a video recording runs
	xBezelSuits suits;
	// "theme" for the face's or the slope's color: the window's own, of the style chosen
	// in Options > Appearance - the cabinet then goes with the window round it
	bool faceTheme = false;
	bool slopeTheme = false;
	QColor face1() const;		// the face's color, and what it runs into (may be invalid)
	QColor face2() const;
	QColor slope() const;
	// carbon behind it is in backdropColor
	QColor backdropColor = QColor(38, 38, 39);
	bool backdropTheme = false;
	QString backdropImage;
	QColor backdrop() const;
	QString backdropFile() const;		// Your picture: the user's, else the skin's own; empty: none
	// An overlay: a picture of the user's own laid over the screen, which shows in a
	// rectangle of it; the cabinet's numbers above do not apply to one
	QString overlayFile;		// a PNG of the config's bezels/; empty: a cabinet
	QRect overlayScreen;		// the screen's rectangle in the PNG's pixels
	QImage overlayImage;		// the PNG, premultiplied, magenta made clear (load, not loadInfo)
	bool overlayCut = false;	// its rectangle mostly opaque (a picture with no hole): cut clear
	bool overlay() const {return !overlayFile.isEmpty();}
	QString overlayPath() const;		// its PNG's whole path
	// the screen's rectangle set, held inside the picture, its glass and cut with it; false:
	// less than 8 pixels across or down there
	bool placeScreen(const QRect& r);
	// false: no such skin, or not a skin (err says which); the skin is the default one then
	bool load(const QString& name, QString* err = nullptr);
	// ...its name, title, order and suits only: what the lists need
	bool loadInfo(const QString& name);
};

// where a skin's parts stand around a picture: device pixels, rows from the bottom as GL counts
struct xBezelGeom {
	double ring = 0;
	double slope = 0;		// the slope's width, its narrowest side's...
	double extra[4] = {0, 0, 0, 0};	// ...and how much wider it is on each: left, right, top, bottom
	double glassRad = 0;		// the glass's own corners'
	double openRad = 0;		// ...and the opening's: the rim's outer ones
	double slopeRad = 0;
	QRectF outer;			// the cabinet
	double outerRad = 0;
	double cham[4] = {0, 0, 0, 0};	// its cut corners, pixels: the top ones across and down, the bottom ones
	double shadow = 0;
	double edge = 0;		// the width the slope turns into the face over; 0: a sharp edge
	bool flush = false;		// it runs to the window's edges: no edge of its own is drawn
};

// glass: what the cabinet's opening shows; unit: a hundredth of the glass's height, pixels;
// glassRad: the radius the look cut the picture's corners with, pixels; the rest: conf.vid.bezel*.
// The glass's own corners come out as glassRad; slopeCorner at their value makes
// the slope's outer ones run with them
xBezelGeom bezel_geom(const xBezelSkin& skin, const QRect& glass, double unit, double glassRad, int ring, int depth, int glassCorner, int slopeCorner);
// the face over a window of that size: premultiplied RGBA, rows from the bottom, clear past the cabinet;
// dark: as in a dark room - the plastic in a dim warm light, the lamps the brighter; onAir: a video recording runs
QImage bezel_face(const xBezelSkin& skin, const xBezelGeom& geom, double unit, const QSize& view, bool dark = false, bool onAir = false);
// how much of the light a dark room leaves the slope
#define	BEZEL_DARK_LIGHT	0.3
// carbon fiber in that color (its brightest), a tile of a twill weave, its cells that many
// pixels across; rows from the top
QImage bezel_carbon(const QColor& color, int cell);
// the Hexagons tile (tools/make_hex_tile.py) for a window that tall: RGBA, the channels' light in alpha
QImage bezel_hex_tile(int height);
#define	BEZEL_HEX_CELLS	4		// its lattice: cells across, double rows down (pointy top)
#define	BEZEL_HEX_ROWS	2
// a picture picked for the backdrop, copied in as bezels/backdrop.png or .jpg: BEZEL_PIC_*
enum {BEZEL_PIC_OK = 0, BEZEL_PIC_KIND, BEZEL_PIC_BIG, BEZEL_PIC_COPY, BEZEL_PIC_SMALL};
#define	BEZEL_PIC_MOST	64e6		// pixels at most
#define	BEZEL_PIC_LEAST	8		// ...and an overlay's least width and height
int bezel_backdrop_take(const QString& file);
// The pictures' changes since the mark (Options opened, applied) undone (Options cancelled):
// the backdrop picture of before back, overlays added deleted, ones placed put back; true:
// an overlay's files changed
void bezel_files_mark();
bool bezel_files_undo();
int bezel_backdrop_serial();		// counts the changes
// the skins there are, by name: by their `order` (the built-in ones say theirs), then by file name
QStringList bezel_names();
QString bezel_title(const QString& name);
bool bezel_is_overlay(const QString& name);
int bezel_skins_serial();		// counts the changes to the skins' files (overlays added, placed, removed)

// Overlays: a PNG copied into the config's bezels/ with a skin JSON beside it.
// a PNG read for one: premultiplied, #ff00ff and what is near it made clear; null: not a PNG, too big
// (the last one read is kept till forgotten: no overlay on)
QImage bezel_overlay_image(const QString& file);
void bezel_overlay_forget();
// the screen's place in it found: the clear region round its middle (or the largest one), its
// bounding box, 8 x 8 at the least; empty: none
QRect bezel_overlay_hole(const QImage& img);
QRect bezel_overlay_found(const QString& file);		// ...of that PNG, kept with it
// a PNG taken in as a new overlay (its name in *name, its title the file's): BEZEL_PIC_*
int bezel_overlay_take(const QString& file, QString* name);
// the screen's rectangle tried on, over the one its JSON says, till cleared
void bezel_overlay_try(const QString& name, const QRect& screen);
void bezel_overlay_untry();
int bezel_overlay_try_serial();		// counts the tries
bool bezel_overlay_tried(const QString& name, QRect* screen);		// false: none for it
// ...or written into its JSON; false: it could not be
bool bezel_overlay_save(const QString& name, const QString& title, const QRect& screen);
// its PNG and JSON deleted, its kept values forgotten
void bezel_overlay_remove(const QString& name);

// Each skin keeps its own settings, the user's changes over what it says (bezels/values.conf).
// what it says itself, and the defaults where it says nothing
int bezel_own(const QString& name, int slider);
// a slider moved while that skin was on: kept for it, unless it is back at its own
void bezel_keep(const QString& name, int slider, int value);
void bezel_reset(const QString& name);		// the sliders back at its own
// the hexagons' light as conf.vid.bezelLight has it, 0xRRGGBB; -1: not a color
int bezel_light_of(const QColor& col);
QColor bezel_light_color(int light);
// a skin picked (empty: none) goes on with its settings; the look stays the user's
void bezel_pick(const QString& name);
// the kept values as a whole, for a window that can be cancelled
typedef QMap<QString, QMap<QString, QString> > xBezelStore;
xBezelStore bezel_store_take();
void bezel_store_put(const xBezelStore&);
void bezel_store_save();			// to bezels/values.conf, if anything changed
void bezel_store_reload();			// the configuration is read again...
void bezel_store_read();			// ...and its values read (after conf.vid.bezel*)
