// Where the picture goes in a window with a bezel (vscalers.cpp, vid_fit_cab): Integer Scale
// keeps its step as the window grows, over the shipped bezels and an overlay
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../../../src/xcore/xcore.h"
#include "../../../src/xcore/vscalers.h"

xConfig conf;
void emu_lock() {}
void emu_unlock() {}

static int failures;
static std::map<std::string, int> shown;

static void check(const char* name, int bad, int all) {
	std::printf("%s: %i of %i wrong: %s\n", name, bad, all, (!bad && all) ? "ok" : "FAIL");
	if (bad || !all) failures++;
	shown.clear();
}

struct Cab {
	QString name;
	double m[4];
	double glass;
	bool overlay;
	bool inside;
};

// the margins as MainWin::bezelSync() counts them, each skin with its own depth and rim
static std::vector<Cab> cabinets(const QString& dir) {
	std::vector<Cab> res;
	for (const QString& file : QDir(dir).entryList(QStringList() << "*.json", QDir::Files, QDir::Name)) {
		QFile f(dir + "/" + file);
		if (!f.open(QIODevice::ReadOnly)) continue;
		const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
		const QJsonObject set = o.value("settings").toObject();
		const QJsonObject face = o.value("face").toObject();
		const QJsonArray wid = o.value("slope").toObject().value("widths").toArray();
		const char* side[4] = {"left", "right", "top", "bottom"};
		for (int inside = 0; inside < 2; inside++) {
			Cab c;
			c.name = file + (inside ? " full width" : "");
			c.glass = o.value("glassAspect").toDouble(4.0 / 3.0);
			c.overlay = false;
			c.inside = inside;
			for (int i = 0; i < 4; i++) {
				const double k = (wid.size() == 4) ? wid[i].toDouble(1.0) : 1.0;
				double v = set.value("ring").toDouble(BEZEL_RING_DEF / 10.0) + set.value("depth").toDouble(BEZEL_DEPTH_DEF / 10.0) * k;
				if (!inside) v += 1.5 + ((i == 3) ? face.value("foot").toDouble(0.0) : 0.0);
				c.m[i] = (v + face.value(side[i]).toDouble(0.0)) / 100.0;
			}
			res.push_back(c);
		}
	}
	// a 1920x1080 picture, its screen off the middle
	res.push_back({"overlay", {300 / 810.0, 540 / 810.0, 90 / 810.0, 180 / 810.0}, 1080 / 810.0, true, false});
	return res;
}

static void use(const Cab& c, int zoomX, int zoomY) {
	vid_set_bezel_margins(c.m[0], c.m[1], c.m[2], c.m[3]);
	vid_set_bezel_glass(c.glass);
	vid_set_bezel_overlay(c.overlay);
	conf.vid.bezelInside = c.inside;
	conf.vid.bezelZoomX = zoomX;
	conf.vid.bezelZoomY = zoomY;
}

static Video vid;
static double dpr;
static int mode;
static int fill;

static vidFit fit(const QSize& room, int zoom, QRect* glass = nullptr) {
	return vid_fit_cab(&vid, mode, room, zoom, 1, 1, fill, 1.0, dpr, glass);
}

// device pixels per dot, 0: not whole
static int step_of(const vidFit& f) {
	const int k = f.ph / f.crop.y;
	return ((k > 0) && (f.ph == k * f.crop.y) && (f.pw == k * f.crop.x)) ? k : 0;
}

// what MainWin::glassRect() takes for the picture's own glass
static bool on_glass(const vidFit& f, const QRect& glass) {
	const int over = int(std::ceil(f.ph / double(f.crop.y) + dpr)) + 1;
	return glass.adjusted(-over, -over, over, over).contains(QRect(f.px, f.py, f.pw, f.ph));
}

static void tell(const char* what, const Cab& c, int zoom, const QSize& room, const vidFit& f) {
	if (shown[what]++ >= 5) return;
	std::printf("  %s: %s, border %i, x%i, %g, fill %i: %ix%i, step %i, picture %i,%i %ix%i\n", what, c.name.toLocal8Bit().constData(),
		mode, zoom, dpr, fill, room.width(), room.height(), step_of(f), f.px, f.py, f.pw, f.ph);
}

int main(int argc, char** argv) {
	const std::vector<Cab> cabs = cabinets((argc > 1) ? argv[1] : "res/bezels");
	check("bezels read", (cabs.size() < 15) ? 1 : 0, 1);
	// the 48K's raster
	vid.full.x = 448;
	vid.full.y = 312;
	vid.bord.x = 72;
	vid.bord.y = 64;
	vid.scrn.x = 256;
	vid.scrn.y = 192;
	vid.send.x = vid.bord.x + vid.scrn.x;
	vid.send.y = vid.bord.y + vid.scrn.y;
	conf.vid.gl = 1;
	const double scales[] = {1.0, 1.25, 1.5, 1.75, 2.0};
	const int cuts[][2] = {{0, 0}, {50, 0}, {0, 50}, {100, 0}, {0, 100}, {50, 50}, {100, 100}};
	const int grow[] = {0, 1, 2, 7, 60, 400};

	// a zoom's own window, and one bigger: whole on the screen, and cut by it
	for (const QSize& most : {QSize(), QSize(1904, 1005), QSize(1280, 700)}) {
		int all = 0, less = 0, moved = 0, out = 0, glassBad = 0;
		vid_set_bezel_most(most);
		for (const Cab& c : cabs) for (const auto& cut : cuts) {
			use(c, cut[0], cut[1]);
			for (double d : scales) for (mode = VID_BRD_NONE; mode <= VID_BRD_OVERSCAN; mode++) for (fill = 0; fill < 2; fill++) {
				dpr = d;
				for (int zoom = 1; zoom <= 6; zoom++) {
					const vidFit own = fit(QSize(), zoom);
					const int want = int(std::floor(zoom * dpr + 1e-6));
					for (int dw : grow) for (int dh : grow) {
						const QSize room(own.roomW + dw, own.roomH + dh);
						QRect glass;
						const vidFit f = fit(room, zoom, &glass);
						all++;
						if (step_of(f) < want) {
							less++;
							tell("a smaller step", c, zoom, room, f);
						}
						// (a border shown first is a part of a dot over)
						const int over = fill ? 2 * step_of(f) : 0;
						if ((f.px < -over) || (f.py < -over) || (f.px + f.pw > f.devW + over) || (f.py + f.ph > f.devH + over)) {
							out++;
							tell("out of the window", c, zoom, room, f);
						}
						if (vid_bezel_inside() && !glass.isEmpty() && !(fill ? on_glass(f, glass) : glass.contains(QRect(f.px, f.py, f.pw, f.ph)))) {
							glassBad++;
							tell("over the glass", c, zoom, room, f);
						}
						// the same window: the picture stays where the zoom has it
						if (!dw && !dh && (std::fabs(zoom * dpr - want) < 1e-6)
							&& ((std::abs(2 * f.px + f.pw - 2 * own.px - own.pw) > 4) || (std::abs(2 * f.py + f.ph - 2 * own.py - own.ph) > 4)
							|| (f.pw > own.pw + over) || (f.ph > own.ph + over))) {
							moved++;
							tell("moved", c, zoom, room, f);
						}
					}
				}
			}
		}
		std::printf("screen's room %ix%i\n", most.width(), most.height());
		check("step kept", less, all);
		check("inside the window", out, all);
		check("inside the glass", glassBad, all);
		check("picture's place kept", moved, all);
	}

	// as wide as the screen, a cabinet cut by it: every height
	int all = 0, bad = 0;
	for (const Cab& c : cabs) {
		if (!c.inside) continue;
		use(c, 0, 0);
		for (double d : scales) for (mode = VID_BRD_NONE; mode <= VID_BRD_OVERSCAN; mode++) for (fill = 0; fill < 2; fill++) {
			dpr = d;
			for (int zoom = 1; zoom <= 6; zoom++) for (int high = 600; high < 1100; high++) {
				const QSize room(1900, high);
				QRect glass;
				vid_set_bezel_most(QSize(1904, high));
				const vidFit f = fit(room, zoom, &glass);
				all++;
				if (!glass.isEmpty() && !on_glass(f, glass)) {
					bad++;
					tell("not its glass", c, zoom, room, f);
				}
			}
		}
	}
	check("its own glass", bad, all);

	// whole screens, Full width: the margins' rounding does not cost a step
	const struct {
		const char* skin;
		int mode, fill, wide, high;
		double dpr;
		bool full;		// else maximized, 63 pixels of bars
		int step;
	} screens[] = {
		{"pvm", VID_BRD_SMALL, 0, 1920, 1080, 1.75, true, 3},
		{"pvm", VID_BRD_SMALL, 0, 2880, 1800, 1.0, true, 5},
		{"pvm", VID_BRD_SMALL, 0, 2880, 1800, 1.25, true, 5},
		{"pvm", VID_BRD_SMALL, 0, 2880, 1800, 2.0, true, 5},
		{"pvm", VID_BRD_SMALL, 1, 2560, 1440, 1.75, true, 4},
		{"pvm", VID_BRD_NONE, 1, 3840, 2160, 1.5, true, 7},
		{"pvm", VID_BRD_SMALL, 1, 3840, 2160, 1.75, true, 6},
		{"pvm", VID_BRD_SMALL, 1, 5120, 2880, 1.75, true, 8},
		{"1084", VID_BRD_TINY, 0, 1680, 1050, 1.5, false, 3},
		{"1084", VID_BRD_TINY, 1, 1920, 1080, 2.0, false, 3},
	};
	all = bad = 0;
	for (const auto& s : screens) for (const Cab& c : cabs) {
		if (!c.inside || !c.name.startsWith(QString(s.skin) + ".json")) continue;
		use(c, 0, 0);
		dpr = s.dpr;
		mode = s.mode;
		fill = s.fill;
		const QSize most(int(s.wide / dpr), int(s.high / dpr));
		const QSize room = s.full ? most : most - QSize(0, 63);
		vid_set_bezel_most(most - QSize(16, 79));
		// (x1: the cabinet is whole)
		const vidFit f = fit(room, s.full ? 0 : 1);
		all++;
		if (step_of(f) < s.step) {
			bad++;
			tell("a step lost", c, 0, room, f);
		}
	}
	check("screens listed", (all != int(sizeof(screens) / sizeof(screens[0]))) ? 1 : 0, 1);
	check("whole screens", bad, all);

	// one way, then the other, a pixel at a time
	all = 0;
	int falls = 0;
	vid_set_bezel_most(QSize(1904, 1005));
	for (const Cab& c : cabs) {
		use(c, 0, 0);
		for (double d : scales) for (mode = VID_BRD_NONE; mode <= VID_BRD_OVERSCAN; mode++) for (fill = 0; fill < 2; fill++) {
			dpr = d;
			const int rows = vid_crop_size(&vid, mode).y;
			for (int zoom : {0, 3}) for (int side = 0; side < 2; side++) for (int other : {500, 941, 1316, 1900}) {
				double was = 0.0;
				for (int n = 250; n < 2200; n++) {
					const QSize room = side ? QSize(other, n) : QSize(n, other);
					const vidFit f = fit(room, zoom);
					// device pixels per dot; about 1:1 a fitted picture may waver by a window pixel or two
					const double k = f.ph / double(f.crop.y);
					all++;
					if ((k < was - 1e-9) && ((was >= 2.0) || ((was - k) * rows > 2.0 * dpr))) {
						falls++;
						tell("the step falls", c, zoom, room, f);
					}
					was = k;
				}
			}
		}
	}
	check("step never falls", falls, all);
	return failures ? 1 : 0;
}
