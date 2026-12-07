#include <cmath>
#include <string.h>

#include "xcore.h"
#include "vscalers.h"

#include <QApplication>
#include <QScreen>
#include <QDebug>

int drawX = 0;
int drawY = 0;
int drawW = 0;
int drawH = 0;
int drawRoomW = 0;
int drawRoomH = 0;
int drawGX = 0;
int drawGY = 0;
int drawGW = 0;
int drawGH = 0;
double drawUnit = 0.0;
int drawZoom = 0;
int drawPX = 0;
int drawPY = 0;
int drawPW = 0;
int drawPH = 0;
double drawDpr = 1.0;

const char* brdModeTab[] = {
	"no",		// VID_BRD_NONE
	"tiny",
	"small",
	"medium",
	"full",
	"overscan",	// VID_BRD_OVERSCAN
	NULL
};

const char* brd_mode_name(int mode) {
	if ((mode < VID_BRD_NONE) || (mode > VID_BRD_OVERSCAN))
		mode = VID_BRD_FULL;
	return brdModeTab[mode];
}

int brd_mode_id(const char* nam) {
	for (int i = 0; brdModeTab[i]; i++) {
		if (!strcmp(brdModeTab[i], nam))
			return i;
	}
	return VID_BRD_FULL;
}

// pre-2026.4 configs kept the border as a percentage of the machine's own
int brd_mode_pcnt(int pcnt) {
	if (pcnt < 5) return VID_BRD_NONE;
	if (pcnt < 25) return VID_BRD_TINY;
	if (pcnt < 45) return VID_BRD_SMALL;
	if (pcnt < 70) return VID_BRD_MEDIUM;
	if (pcnt < 100) return VID_BRD_FULL;
	return VID_BRD_OVERSCAN;
}

static const char* sfillTab[] = {"black", "edges", "mirror", "letterbox", NULL};

const char* sfill_name(int mode) {
	if ((mode < SFILL_BLACK) || (mode > SFILL_LETTERBOX)) mode = SFILL_BLACK;
	return sfillTab[mode];
}

int sfill_id(const char* nam) {
	for (int i = 0; sfillTab[i]; i++) {
		if (!strcmp(sfillTab[i], nam))
			return i;
	}
	return SFILL_BLACK;
}

static const char* bezelBackTab[] = {"none", "carbon", "hexagons", "hexagons-lit", "picture", NULL};

const char* bezel_back_name(int back) {
	return ((back < 0) || (back >= BEZEL_BACK_COUNT)) ? nullptr : bezelBackTab[back];
}

int bezel_back_id(const char* nam) {
	for (int i = 0; bezelBackTab[i]; i++) {
		if (!strcmp(bezelBackTab[i], nam))
			return i;
	}
	return -1;
}

const int sfillItems[SFILL_ITEMS] = {
	SFILL_BORDER | SFILL_BLACK, SFILL_BORDER | SFILL_EDGES,
	SFILL_BORDER | SFILL_MIRROR, SFILL_BORDER | SFILL_LETTERBOX,
	SFILL_BLACK, SFILL_EDGES, SFILL_MIRROR, SFILL_LETTERBOX
};

QRect vid_paper(const Video* vid) {
	return QRect(vid->bord.x - vid->lcut.x, vid->bord.y - vid->lcut.y, vid->scrn.x, vid->scrn.y);
}

int sfill_item() {
	return conf.vid.sideFill | (conf.vid.fillBorder ? SFILL_BORDER : 0);
}

void sfill_set(int item) {
	conf.vid.sideFill = item & ~SFILL_BORDER;
	conf.vid.fillBorder = (item & SFILL_BORDER) ? 1 : 0;
}

bool sfill_sharp() {
	return (conf.vid.sideFill == SFILL_EDGES) && (conf.vid.fillBlur <= 0);
}

// the picture area of a window that is not the zoom's size, empty when it is
static QSize fitArea;
// the monitor the window is on, for fullscreen
static QSize fullscreenSize;
// device pixels per logical one on that monitor
static double fitDpr = 1.0;

// what a cabinet takes beside the picture: left, right, top, bottom, in picture heights
static double bezelM[4] = {0.0, 0.0, 0.0, 0.0};
static double bezelAspect = 0.0;

void vid_set_bezel_margins(double left, double right, double top, double bottom) {
	bezelM[0] = left;
	bezelM[1] = right;
	bezelM[2] = top;
	bezelM[3] = bottom;
}

void vid_set_bezel_glass(double aspect) {
	bezelAspect = aspect;
}

static bool bezelOverlay = false;

void vid_set_bezel_overlay(bool on) {
	bezelOverlay = on;
}

bool vid_bezel_inside() {
	return conf.vid.bezelInside && !bezelOverlay;
}

static QSize bezelMost;

void vid_set_bezel_most(const QSize& most) {
	bezelMost = most;
}

void vid_set_dpr(double dpr) {
	if (dpr > 0) fitDpr = dpr;
}

void vid_set_fit(const QSize& area) {
	fitArea = area;
	vid_upd_scale();
}

QSize vid_room(int fullscreen) {
	if (!fullscreen) return fitArea;
	// Before the main window is shown, configuration has no monitor yet.
	if (!fullscreenSize.isValid()) {
		fullscreenSize = QGuiApplication::primaryScreen()->size();
	}
	return fullscreenSize;
}

// Where the frame lands inside the window. In a window that is a whole number
// of pixels per dot, so a dot is never split. Fullscreen, and a window of
// another size - maximized, snapped, dragged - fit the picture to the room
// there is instead, keeping its shape: at a screen's resolution, and through
// a shader, a whole zoom is not worth the black bars it leaves. 'ignore aspect
// ratio' stretches it to fill. 'integer scale' keeps a fitted picture to whole
// pixels too, the largest number that fits.
vidFit vid_fit(Video* vid, int mode, const QSize& room, int zoom, int keepRatio, int intScale, int fillBorder,
	double xscale, double dpr) {
	vidFit f;
	f.crop = vid_crop_size(vid, mode);		// the frame the border size asks for
	f.widen = 0;
	f.wideW = 0;
	f.wideH = 0;
	int exact = 0;		// px..ph are set already, in device pixels
	if (room.isEmpty()) {
		f.kx = xscale * zoom;
		f.ky = zoom;
		f.w = (int)(f.crop.x * f.kx);
		f.h = f.crop.y * zoom;
		f.roomW = f.w;
		f.roomH = f.h;
		f.zoom = zoom;
	} else {
		f.roomW = room.width();
		f.roomH = room.height();
		// the most whole device pixels a dot the border size's frame fits at; 0 below 1:1, fitted as without
		f.devW = int(f.roomW * dpr + 0.5);
		f.devH = int(f.roomH * dpr + 0.5);
		int k = 0;
		if (keepRatio && intScale)
			k = (int)std::floor(std::min(f.devH / (double)f.crop.y, f.devW / (f.crop.x * xscale)) + 1e-6);
		if (k > 0) {
			// room on both sides: the border first grows both ways, then the scale steps up
			if (fillBorder) {
				f.widen = 1;
				f.wideW = (int)std::ceil(f.devW / (k * xscale) - 1e-6);
				f.wideH = (int)std::ceil(f.devH / (double)k - 1e-6);
				f.crop = vid_widen_size(vid, mode, f.wideW, f.wideH);
			}
			f.pw = (int)(f.crop.x * k * xscale + 0.5);
			f.ph = f.crop.y * k;
			f.px = (f.devW - f.pw) / 2;
			f.py = (f.devH - f.ph) / 2;
			exact = 1;
			f.kx = k * xscale / dpr;
			f.ky = k / dpr;
			f.w = (int)(f.pw / dpr + 0.5);
			f.h = (int)(f.ph / dpr + 0.5);
			// whole window pixels per dot too, at 100 and 200 percent
			const double z = k / dpr;
			f.zoom = (std::fabs(z - std::floor(z + 0.5)) < 1e-6) ? (int)std::floor(z + 0.5) : 0;
		} else if (keepRatio) {
			// The height sets the scale in a room wider than the picture, the
			// width in a taller one. With the border first, the free room shows
			// more border, as far as the raster goes: the frame takes a dot
			// more than fits and is cut at the room's edge, so the edge follows
			// the room smoothly instead of jumping a dot at a time.
			double picw = f.crop.x * xscale;
			double fit;
			if (f.roomW * (double)f.crop.y >= f.roomH * picw) {
				fit = f.roomH / (double)f.crop.y;
				f.wideW = (int)std::ceil(f.roomW / (fit * xscale) - 1e-6);
			} else {
				fit = f.roomW / picw;
				f.wideH = (int)std::ceil(f.roomH / fit - 1e-6);
			}
			if (fillBorder) {
				f.widen = 1;
				f.crop = vid_widen_size(vid, mode, f.wideW, f.wideH);
			}
			f.kx = fit * xscale;
			f.ky = fit;
			f.w = (int)(f.crop.x * f.kx + 0.5);
			f.h = (int)(f.crop.y * fit + 0.5);
			f.zoom = (fit == 1.0) ? 1 : 0;
		} else {
			f.w = f.roomW;
			f.h = f.roomH;
			f.kx = f.w / (double)f.crop.x;
			f.ky = f.h / (double)f.crop.y;
			f.zoom = 0;				// stretched: no whole zoom
		}
	}
	if (exact) {
		// py counts from the bottom, as GL does; y from the top
		f.x = (int)std::floor(f.px / dpr + 0.5);
		f.y = (int)std::floor((f.devH - f.py - f.ph) / dpr + 0.5);
	} else {
		f.x = (f.roomW - f.w) / 2;
		f.y = (f.roomH - f.h) / 2;
		f.px = int(f.x * dpr + 0.5);
		f.py = int(f.y * dpr + 0.5);
		f.pw = int(f.w * dpr + 0.5);
		f.ph = int(f.h * dpr + 0.5);
		f.devW = int(f.roomW * dpr + 0.5);
		f.devH = int(f.roomH * dpr + 0.5);
	}
	return f;
}

bool vid_bezel_room() {
	return (bezelM[0] + bezelM[1] + bezelM[2] + bezelM[3]) > 0.0;
}

// vid_fit() with the cabinet in use round the picture (vid_set_bezel_margins; Zoom and
// Fill inside as conf has them): the room is the cabinet's too.
// A cabinet stands around the picture whole: a fitted picture is made smaller by its
// margins, a window of the zoom's own size grows by them. Zoom takes the margins
// away again, up to the picture as without a cabinet - the cabinet then runs past
// the window's edges; of horizontal and vertical the wider first.
// A shaped glass (vid_set_bezel_glass): a narrower picture fills its width, its border under the frame.
// glass: the cabinet's glass where it is not the picture's own place (else empty), device
// pixels from the bottom left; unit: drawUnit where it is not the picture's own (else 0)
vidFit vid_fit_cab(Video* vid, int mode, const QSize& room, int zoom, int keepRatio, int intScale, int fillBorder,
	double xscale, double dpr, QRect* glassOut, double* unitOut) {
	const vCoord crop = vid_crop_size(vid, mode);
	// the glass's height in picture heights (Fill inside: the room the margins leave)
	const bool shaped = conf.vid.gl && (bezelAspect > 0.0) && keepRatio && !vid_bezel_inside() && vid_bezel_room();
	double tall = 1.0;
	if (shaped) {
		const double rows = std::max(crop.y, 1);
		tall = std::min(1.0, std::max(crop.x * xscale / rows / bezelAspect, vid->scrn.y / rows));
		fillBorder = 0;
	}
	// the margins in glass heights; the picture's top and bottom past the glass are under them already
	const double past = (1.0 - tall) / 2.0;
	// (the margins are 0 with no cabinet drawn)
	const double capX = conf.vid.gl ? std::max(bezelM[0], bezelM[1]) * (100 - conf.vid.bezelZoomX) / 100.0 : 0.0;
	const double capY = conf.vid.gl ? std::max(bezelM[2], bezelM[3]) * (100 - conf.vid.bezelZoomY) / 100.0 : 0.0;
	const double ml = std::min(bezelM[0], capX) * tall;
	const double mr = std::min(bezelM[1], capX) * tall;
	const double mt = std::max(0.0, std::min(bezelM[2], capY) * tall - past);
	const double mb = std::max(0.0, std::min(bezelM[3], capY) * tall - past);
	const bool cab = (ml + mr + mt + mb) > 0.0;
	QSize inner = room;
	QRect glass;
	double unit = 0.0;
	const int devW = int(room.width() * dpr + 0.5);
	const int devH = int(room.height() * dpr + 0.5);
	if (cab && !room.isEmpty()) {
		// the picture's height that lets the cabinet in: by the room's height, and by
		// its width at the picture's shape
		const double shape = crop.x * xscale / (double)std::max(crop.y, 1);
		double h = room.height() / (1.0 + mt + mb);
		if (keepRatio) h = std::min(h, room.width() / (shape + ml + mr));
		if (vid_bezel_inside()) {
			// the margins go by h, not by the picture: a border shown first makes it taller
			const double base = h * dpr;
			glass = QRect(int(ml * base + 0.5), int(mb * base + 0.5), 0, 0);
			glass.setWidth(std::max(1, devW - glass.x() - int(mr * base + 0.5)));
			glass.setHeight(std::max(1, devH - glass.y() - int(mt * base + 0.5)));
			// (logical pixels: over the glass where a border fills it anyway, else short of it)
			const double up = fillBorder ? 1.0 - 1e-6 : 1e-6;
			inner = QSize(std::max(1, int(glass.width() / dpr + up)), std::max(1, int(glass.height() / dpr + up)));
			unit = base / 100.0;
		} else {
			inner = QSize(std::max(1, int(room.width() - h * (ml + mr))), std::max(1, int(h)));
		}
	}
	vidFit f = vid_fit(vid, mode, inner, zoom, keepRatio, intScale, fillBorder, xscale, dpr);
	if (cab && room.isEmpty()) {
		// the window is the cabinet's size
		int left = int(ml * f.h + 0.5);
		int right = int(mr * f.h + 0.5);
		int top = int(mt * f.h + 0.5);
		int bottom = int(mb * f.h + 0.5);
		if (bezelOverlay && bezelMost.isValid()) {
			// an overlay with a small hole is many pictures across: the window no bigger than the
			// screen, the picture where it stands in it, the overlay past the edges as with Zoom
			const int roomX = std::max(0, bezelMost.width() - f.w);
			const int roomY = std::max(0, bezelMost.height() - f.h);
			if (left + right > roomX) {
				left = int(double(left) * roomX / (left + right));
				right = roomX - left;
			}
			if (top + bottom > roomY) {
				top = int(double(top) * roomY / (top + bottom));
				bottom = roomY - top;
			}
		}
		f.roomW = f.w + left + right;
		f.roomH = f.h + top + bottom;
		f.x = left;
		f.y = top;
		f.devW = int(f.roomW * dpr + 0.5);
		f.devH = int(f.roomH * dpr + 0.5);
		f.px = int(f.x * dpr + 0.5);
		f.py = f.devH - int(f.y * dpr + 0.5) - f.ph;
	} else if (cab) {
		// the cabinet in the window's middle, the picture where it stands in the cabinet
		f.roomW = room.width();
		f.roomH = room.height();
		f.devW = devW;
		f.devH = devH;
		if (!glass.isEmpty()) {
			// (a border shown first is a part of a dot over: the glass cuts it, not grows to it)
			f.px = glass.x() + int(std::floor((glass.width() - f.pw) / 2.0));
			f.py = glass.y() + int(std::floor((glass.height() - f.ph) / 2.0));
		} else {
			const double left = ml * f.ph;
			const double bottom = mb * f.ph;
			f.px = int((f.devW - (f.pw + left + mr * f.ph)) / 2 + left + 0.5);
			f.py = int((f.devH - (f.ph + bottom + mt * f.ph)) / 2 + bottom + 0.5);
		}
		f.px = std::max(0, std::min(f.px, f.devW - f.pw));
		f.py = std::max(0, std::min(f.py, f.devH - f.ph));
		f.x = (int)std::floor(f.px / dpr + 0.5);
		f.y = (int)std::floor((f.devH - f.py - f.ph) / dpr + 0.5);
	}
	// (no cabinet drawn: the picture is its own screen)
	if (shaped && cab && (tall < 1.0)) {
		// the glass: the picture's width, its height cut evenly off the top and bottom
		const int cut = (f.ph - int(f.ph * tall + 0.5)) / 2;
		if (cut > 0) {
			glass = QRect(f.px, f.py + cut, f.pw, f.ph - 2 * cut);
			unit = glass.height() / 100.0;
		}
	}
	if (glassOut) *glassOut = glass;
	if (unitOut) *unitOut = unit;
	return f;
}

void vid_upd_scale(const QSize& screenSize) {
	if (!screenSize.isEmpty()) fullscreenSize = screenSize;
	Video* vid = conf.zx->vid;
	QRect glass;
	double unit = 0.0;		// drawUnit, where it is not the picture's own
	// (pixel aspect: 1.0 on every zx)
	vidFit f = vid_fit_cab(vid, vid->brdmode, vid_room(conf.vid.fullScreen), conf.vid.scale, conf.vid.keepRatio,
		conf.vid.intScale, conf.vid.fillBorder, conf.zx->hw->xscale, fitDpr, &glass, &unit);
	vid_upd_crop(vid);
	if (f.widen) vid_widen_crop(vid, f.wideW, f.wideH);
	drawX = f.x;
	drawY = f.y;
	drawW = f.w;
	drawH = f.h;
	drawRoomW = f.roomW;
	drawRoomH = f.roomH;
	if (glass.isEmpty()) glass = QRect(f.px, f.py, f.pw, f.ph);
	drawGX = glass.x();
	drawGY = glass.y();
	drawGW = glass.width();
	drawGH = glass.height();
	drawUnit = (unit > 0.0) ? unit : f.ph / 100.0;
	drawZoom = f.zoom;
	drawPX = f.px;
	drawPY = f.py;
	drawPW = f.pw;
	drawPH = f.ph;
	drawDpr = fitDpr;
}

void vid_set_zoom(int zoom) {
	if (zoom < 1) return;
	if (zoom > 6) return;
	conf.vid.scale = zoom;
	vid_upd_scale();
}

void vid_set_fullscreen(int f) {
	conf.vid.fullScreen = f ? 1 : 0;
	vid_upd_scale();
}

void vid_set_border_mode(int mode) {
	Computer* comp = conf.zx;
	conf.vid.border = mode;
	vid_set_border(comp->vid, mode);
	vid_upd_scale();
}

void vid_set_ratio(int f) {
	conf.vid.keepRatio = f ? 1 : 0;
	vid_upd_scale();
}

void vid_set_int_scale(int f) {
	conf.vid.intScale = f ? 1 : 0;
	vid_upd_scale();
}

