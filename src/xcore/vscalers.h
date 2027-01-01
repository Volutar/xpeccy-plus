#pragma once

#include <QRect>
#include <QSize>

#include "../libxpeccy/video/vidcommon.h"

typedef struct Video Video;

// One name per VID_BRD_* mode, in enum order, closed with a NULL
extern const char* brdModeTab[];
extern const char* sfillTab[];		// ...per SFILL_*
extern const char* bezelBackTab[];	// ...per BEZEL_BACK_*

const char* brd_mode_name(int);
int brd_mode_id(const char*);
int brd_mode_pcnt(int);

// What fills the room beside a fitted picture (conf.vid.sideFill)
enum {
	SFILL_BLACK = 0,
	SFILL_EDGES,		// the edge rows and columns carried outwards, blurred and dimmed
	SFILL_MIRROR,		// the picture reflected at its edge, blurred and dimmed
	SFILL_LETTERBOX		// the screen area blown up to cover the room, run into from the edges
};
const char* sfill_name(int);
int sfill_id(const char*);
// The Side Fill list, in the menu and in Options: the border widened into the
// room first and the fill past it, or the fill from the border size's edge. An
// item is a fill, | SFILL_BORDER for the border first (conf.vid.fillBorder).
#define SFILL_BORDER	0x10
#define SFILL_ITEMS	8
extern const int sfillItems[SFILL_ITEMS];
int sfill_item();		// the one conf has
void sfill_set(int item);
// the screen area in the shown frame, in its dots from the top left, not clipped to it
QRect vid_paper(const Video* vid);
// Stretched Edges with Blur Off: the picture itself drawn on past its edges, sharp
bool sfill_sharp();
// the ranges of conf.vid.fill*, and what they start at; Blur 0 is Off, Stretched
// Edges' own - Mirror and Letterbox take it as 1
#define SFILL_BLUR_MIN	0
#define SFILL_BLUR_LOW	1
#define SFILL_BLUR_MAX	16
#define SFILL_DIM_MIN	10
#define SFILL_EDGE_MAX	32
#define SFILL_BLUR_DEF	2
#define SFILL_DIM_DEF	75
#define SFILL_FADE_DEF	50
#define SFILL_EDGE_DEF	12
#define SFILL_STRETCH_DEF	50

// the cabinet around the picture (conf.vid.bezel*, xgui/bezelskin)
#define BEZEL_DEPTH_MIN		10
#define BEZEL_DEPTH_MAX		120
#define BEZEL_DEPTH_DEF		45
#define BEZEL_RING_MAX		30
#define BEZEL_RING_DEF		1
#define BEZEL_RING_OLD		8	// the rim of before it was a setting (config: bezel.open)
#define BEZEL_REFLECT_DEF	50
#define BEZEL_BLUR_DEF		50
#define BEZEL_CORNER_MAX		60
#define BEZEL_GLASS_DEF		12
#define BEZEL_SLOPE_DEF		12	// as the glass: the slope runs with it
#define BEZEL_CORNER_DEF		12
#define BEZEL_LIGHT_DEF		0xff3426	// the hexagons' light (conf.vid.bezelLight): red
// what is behind it (conf.vid.bezelBackdrop); bezels/values.conf has these numbers: a new one goes last
enum {
	BEZEL_BACK_NONE = 0,	// the side fill
	BEZEL_BACK_CARBON,
	BEZEL_BACK_HEX,
	BEZEL_BACK_HEX_LIT,	// ...with a light running along the walls' channels
	BEZEL_BACK_PICTURE,	// the user's (or the skin's) picture
	BEZEL_BACK_HEX_RAINBOW,	// the hexagons, each running light of a color of its own
	BEZEL_BACK_COUNT,
	BEZEL_BACK_TICK = 100	// a config of the Backdrop tick, on: made one of these when the skins are read
};
const char* bezel_back_name(int);		// NULL: none of them (not read yet, the old tick)
int bezel_back_id(const char*);		// -1: no such
// what the cabinet in use takes beside the picture: left, right, top, bottom, in picture heights
void vid_set_bezel_margins(double left, double right, double top, double bottom);
// ...and its glass's shape, width by height (0: the picture's, whatever it is): a narrower
// picture fills its width, its top and bottom border under the frame (never the screen)
void vid_set_bezel_glass(double aspect);
// a cabinet is in use: it has been given room (none for one that is named and not drawn)
bool vid_bezel_room();
// an overlay is in use: its picture is not made as wide as the window (Full width does not apply)
void vid_set_bezel_overlay(bool on);
// Full width as it applies: conf.vid.bezelInside, not with an overlay
bool vid_bezel_inside();
// the most a window of the zoom's own size may take for the picture, a cabinet's margins and
// all (the screen's room less the window's bars); past it the cabinet runs past the edges
void vid_set_bezel_most(const QSize& most);

// Where the frame goes inside the window, in window pixels. The picture is
// always drawn at a whole multiple of the dot, so this is the window itself in
// windowed mode and a centered rectangle with black around it in fullscreen
// and in a window of another size (maximized, say).
extern int drawX;
extern int drawY;
extern int drawW;
extern int drawH;
extern int drawRoomW;	// the room the picture stands in: the window's, a cabinet's margins in it
extern int drawRoomH;
// a cabinet's glass, device pixels from the bottom left: the picture's own place, or with
// conf.vid.bezelInside what the cabinet's margins leave of the window
extern int drawGX;
extern int drawGY;
extern int drawGW;
extern int drawGH;
// a hundredth of the height a cabinet's lengths are counted from, device pixels: the picture's,
// or with conf.vid.bezelInside the one the picture was planned at (a border shown first may make it taller)
extern double drawUnit;
// window pixels per dot, or 0 when the picture is stretched to the screen
extern int drawZoom;
// the same in device pixels, as GL draws it, and the screen scale it was laid out at
extern int drawPX;
extern int drawPY;
extern int drawPW;
extern int drawPH;
extern double drawDpr;

void vid_set_zoom(int);
void vid_set_fullscreen(int);
void vid_set_ratio(int);
void vid_set_int_scale(int);
// the window's device pixels per logical one, for the fits that follow
void vid_set_dpr(double);
void vid_set_border_mode(int);
// the picture area of a window that is not the zoom's size, fitted as fullscreen
// is; empty: the window is the zoom's size
void vid_set_fit(const QSize& area);
// what vid_upd_scale() fits the picture into: the screen in fullscreen, a window
// not of the zoom's size; empty: the window is the zoom's size
QSize vid_room(int fullscreen);

// Where the picture goes, from the settings given, changing nothing:
// vid_upd_scale() lays the window out by it, Options shows sizes by it.
typedef struct {
	vCoord crop;		// the frame shown, in dots: the border mode's, widened into spare room
	int x, y, w, h;		// the picture in the room, in window pixels; x or y < 0: cut at the edge
	int roomW, roomH;	// the room it is in
	double kx, ky;		// window pixels per dot
	int zoom;		// whole pixels per dot, 0: fitted
	int widen;		// the crop is widened by vid_widen_crop(wideW, wideH)
	int wideW, wideH;
	int px, py, pw, ph;	// the picture in device pixels, at dpr; py from the bottom
	int devW, devH;		// the room in device pixels
} vidFit;
// step: Integer Scale's whole number of device pixels per dot, 0: not whole (keepRatio only)
vidFit vid_fit(Video* vid, int mode, const QSize& room, int zoom, int keepRatio, int step, int fillBorder,
	double xscale, double dpr);
// ...with the cabinet in use round the picture: its margins are in the room too. intScale: the
// largest step that fits. zoom: the one chosen; up to it Integer Scale lets the screen cut the
// cabinet. 0 (fullscreen): never cut
vidFit vid_fit_cab(Video* vid, int mode, const QSize& room, int zoom, int keepRatio, int intScale, int fillBorder,
	double xscale, double dpr, QRect* glass = nullptr, double* unit = nullptr);
// The GUI supplies the current monitor size in logical pixels; setters reuse it.
void vid_upd_scale(const QSize& screenSize = QSize());
