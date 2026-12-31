#include "convars.h"

#include <QDir>
#include <QFileInfo>
#include <cmath>

#include "xcore/xcore.h"
#include "xcore/log.h"
#include "xcore/single.h"
#include "xcore/sound.h"
#include "xcore/drivesound.h"
#include "xcore/npsync.h"
#include "xcore/rewind.h"
#include "xcore/update.h"
#include "xcore/vfat_scan.h"
#include "xcore/vidrec.h"
#include "xcore/vscalers.h"
#include "osdfont.h"
#include "vkeyboard.h"
#include "xgui/xgui.h"
#include "xgui/bezelskin.h"
#include "xgui/displaylook.h"
#include "xgui/netplaywin.h"

static std::deque<xConVar> cvTab;		// the makers hand out references into it

typedef std::function<double()> cvNum;
typedef std::function<void(double)> cvSetNum;
typedef std::function<QString()> cvStr;
typedef std::function<QString(const QString&)> cvSetStr;
typedef std::function<QStringList()> cvList;

// a field of conf (or any number), read and written
#define CV_IO(fld)	[]() -> double {return fld;}, [](double v) {fld = int(v);}
// ...with something done after the write
#define CV_IO_THEN(fld, then)	[]() -> double {return fld;}, [](double v) {fld = int(v); then;}
#define CV_NO_SET	cvSetNum()

static xConVar& cv_add(int type, const QString& name, const QString& key, const QString& help) {
	xConVar v;
	v.type = type;
	v.name = name;
	v.key = key;
	v.help = help;
	cvTab.push_back(v);
	return cvTab.back();
}

static xConVar& yn(const QString& name, const QString& key, const QString& help, cvNum get, cvSetNum set, int apply = CVA_NONE, int flags = 0) {
	xConVar& v = cv_add(CVT_YN, name, key, help);
	v.hi = 1;
	v.num = get;
	v.setNum = set;
	v.apply = apply;
	v.flags = flags;
	return v;
}

static xConVar& num(const QString& name, const QString& key, const QString& help, double lo, double hi, cvNum get, cvSetNum set,
		int apply = CVA_NONE, int flags = 0) {
	xConVar& v = yn(name, key, help, get, set, apply, flags);
	v.type = CVT_INT;
	v.lo = lo;
	v.hi = hi;
	return v;
}

static xConVar& word(const QString& name, const QString& key, const QString& help, const char* const* words, cvNum get, cvSetNum set,
		int apply = CVA_NONE, int flags = 0) {
	xConVar& v = yn(name, key, help, get, set, apply, flags);
	v.type = CVT_WORD;
	v.words = words;
	return v;
}

static xConVar& text(const QString& name, const QString& key, const QString& help, cvStr get, cvSetStr set, int apply = CVA_NONE, int flags = 0) {
	xConVar& v = cv_add(CVT_TEXT, name, key, help);
	v.text = get;
	v.setText = set;
	v.apply = apply;
	v.flags = flags;
	return v;
}

static xConVar& pick(const QString& name, const QString& key, const QString& help, cvList list, cvStr get, cvSetStr set,
		int apply = CVA_NONE, int flags = 0) {
	xConVar& v = text(name, key, help, get, set, apply, flags);
	v.type = CVT_LIST;
	v.list = list;
	return v;
}

// a plain string of conf; the config is read and written in UTF-8
static void str(const QString& name, const QString& key, const QString& help, std::string* field, int apply = CVA_NONE, int flags = 0) {
	text(name, key, help, [field]() {return QString::fromUtf8(field->c_str());},
		[field](const QString& s) {*field = s.toUtf8().constData(); return QString();}, apply, flags);
}

// one of a few numbers
static void one_of(const QString& name, const QString& key, const QString& help, const QStringList& list, cvNum get, cvSetNum set,
		int apply = CVA_NONE) {
	pick(name, key, help, [list]() {return list;}, [get]() {return QString::number(int(get()));},
		[set](const QString& s) {set(s.toInt()); return QString();}, apply);
}

static QStringList steps(const int* tab) {
	QStringList res;
	for (int i = 0; tab[i]; i++) res << QString::number(tab[i]);
	return res;
}

static QStringList with_none(const char* none, const QStringList& list) {
	return QStringList(none) + list;
}

// what the session's machine reads of the tape's settings
static void tape_told() {
	tape_apply_options(conf.zx->tape);
}

static void sound_open() {
	setOutput(sndGetName().c_str());
}

static void video_vars() {
	num("video.size", "VIDEO scale", "Window size", 1, 6, CV_IO(conf.vid.scale), CVA_ZOOM);
	yn("video.fullscreen", "VIDEO fullscreen", "Fullscreen", CV_IO(conf.vid.fullScreen), CVA_WINDOW);
	yn("video.ratio", "VIDEO keepratio", "Keep the aspect ratio, or stretch to fill", CV_IO(conf.vid.keepRatio), CVA_WINDOW);
	yn("video.integerscale", "VIDEO integerscale", "Scale by whole pixels only", CV_IO(conf.vid.intScale), CVA_WINDOW);
	word("video.border", "VIDEO border", "Border size", brdModeTab, []() -> double {return conf.vid.border;},
		[](double v) {vid_set_border_mode(int(v));}, CVA_WINDOW);
	word("video.crisptext", "VIDEO smalltext", "Redraw small text sharper", stxt_name, CV_IO(conf.vid.smallText), CVA_CRISP).yes = stxt_name[STXT_AUTO];
	// the config's 0..50, in percent as Options and the hotkey say it
	num("video.antiflicker", "VIDEO noflick", "Anti-flicker strength, %", 0, 100, []() -> double {return noflic * 2;},
		[](double v) {noflic = int(v) / 2;}, CVA_PICTURE, CVF_LOCK);
	static const char* modes[] = {"2-frames", "2-adaptive", "3-frames", "3-adaptive", NULL};	// AF_* order
	word("video.antiflicker.mode", "VIDEO noflick.mode", "Anti-flicker method", modes, CV_IO(noflicMode), CVA_PICTURE, CVF_LOCK);
	xConVar& gam = num("video.antiflicker.gamma", "VIDEO noflick.gamma", "Gamma used to blend frames", 1, 3,
		[]() -> double {return noflicGamma;}, [](double v) {noflicGamma = float(v);}, CVA_PICTURE, CVF_LOCK);
	gam.type = CVT_REAL;
	yn("video.antiflicker.ahead", "VIDEO noflick.ahead", "Use frames run ahead for Anti-flicker", CV_IO(noflicAhead), CVA_PICTURE, CVF_LOCK);
	yn("video.grayscale", "VIDEO greyscale", "Black and white picture", []() -> double {return greyScale;},
		[](double v) {vid_set_grey(int(v));}, CVA_PICTURE, CVF_LOCK);
	pick("video.palette", "VIDEO palette", "Color palette",
		[]() {return with_none("default", xres_list("palettes", QStringList() << "*.txt" << "*.pal"));},
		[]() {return conf.palette.empty() ? QString("default") : QString::fromUtf8(conf.palette.c_str());},
		[](const QString& s) {conf.palette = (s == "default") ? std::string() : s.toStdString(); return QString();}, CVA_PALETTE);
	pick("video.shader", "VIDEO shader", "Display shader", []() {
			QStringList res("none");
			foreach(const xLook& lk, look_list())
				if (!lk.file.isEmpty() && !res.contains(lk.file)) res << lk.file;
			return res;
		}, []() {
			const QString file = look_current().file;
			return file.isEmpty() ? QString("none") : file;
		}, [](const QString& s) {
			xLook lk;
			if (s != "none") lk.file = s;
			look_choose(lk);
			return QString();
		}, CVA_LOOK);
	pick("video.shader.preset", "VIDEO shader.preset", "The shader's preset", []() {
			QStringList res("none");
			const QString file = look_current().file;
			foreach(const xLook& lk, look_list())
				if ((lk.file == file) && !lk.preset.isEmpty()) res << lk.preset;
			return res;
		}, []() {
			const QString name = look_current().preset;
			return name.isEmpty() ? QString("none") : name;
		}, [](const QString& s) {
			xLook lk = look_current();
			lk.preset = (s == "none") ? QString() : s;
			look_choose(lk);
			return QString();
		}, CVA_LOOK);
	yn("video.shader.flat", "VIDEO shader.flat", "Turn off the shader's screen curvature", CV_IO(conf.vid.flatScreen), CVA_LOOK);

	word("video.sidefill", "VIDEO sidefill", "What fills the sides of the picture", sfillTab, CV_IO(conf.vid.sideFill), CVA_FILL);
	yn("video.sidefill.border", "VIDEO sidefill.border", "Show the machine's border beside the picture first", CV_IO(conf.vid.fillBorder), CVA_FILL);
	num("video.sidefill.blur", "VIDEO sidefill.blur", "Side fill's blur", SFILL_BLUR_MIN, SFILL_BLUR_MAX, CV_IO(conf.vid.fillBlur), CVA_FILL);
	num("video.sidefill.brightness", "VIDEO sidefill.brightness", "Side fill's brightness, %", SFILL_DIM_MIN, 100, CV_IO(conf.vid.fillDim), CVA_FILL);
	num("video.sidefill.fade", "VIDEO sidefill.fade", "Darker towards the screen's edge, %", 0, 100, CV_IO(conf.vid.fillFade), CVA_FILL);
	num("video.sidefill.edge", "VIDEO sidefill.edge", "Soft edge beside the picture, dots", 0, SFILL_EDGE_MAX, CV_IO(conf.vid.fillEdge), CVA_FILL);
	num("video.sidefill.stretch", "VIDEO sidefill.stretch", "Mirror's stretch, %", 0, 100, CV_IO(conf.vid.fillStretch), CVA_FILL);

	pick("video.bezel", "VIDEO bezel", "Monitor bezel around the picture", []() {return with_none("none", bezel_names());},
		[]() {return conf.vid.bezel.empty() ? QString("none") : QString::fromStdString(conf.vid.bezel);},
		[](const QString& s) {bezel_pick((s == "none") ? QString() : s); return QString();}, CVA_FILL);
	// a bezel keeps values of its own, but for the zoom, one for all
	static const struct {
		const char* name;
		const char* key;
		const char* help;
		int lo, hi;
		int* field;
		int slot;		// bezel_keep's
	} sizes[] = {
		{"video.bezel.depth", "VIDEO bezel.depth", "How deep the screen sits in the bezel", BEZEL_DEPTH_MIN, BEZEL_DEPTH_MAX, &conf.vid.bezelDepth, 0},
		{"video.bezel.ring", "VIDEO bezel.ring", "Black rim around the glass", 0, BEZEL_RING_MAX, &conf.vid.bezelRing, 1},
		{"video.bezel.glass", "VIDEO bezel.glass", "Glass corner radius", 0, BEZEL_CORNER_MAX, &conf.vid.bezelGlass, 2},
		{"video.bezel.slope", "VIDEO bezel.slope.corner", "Slope corner radius", 0, BEZEL_CORNER_MAX, &conf.vid.bezelSlope, 3},
		{"video.bezel.corner", "VIDEO bezel.corner", "Outer corner radius", 0, BEZEL_CORNER_MAX, &conf.vid.bezelCorner, 4},
		{"video.bezel.reflect", "VIDEO bezel.reflect", "Picture reflected in the bezel, %", 0, 100, &conf.vid.bezelReflect, 5},
		{"video.bezel.blur", "VIDEO bezel.blur", "How fast the bezel's reflection blurs, %", 0, 100, &conf.vid.bezelBlur, 6},
		{"video.bezel.zoom.x", "VIDEO bezel.zoom.x", "Horizontal zoom into the picture, %", 0, 100, &conf.vid.bezelZoomX, -1},
		{"video.bezel.zoom.y", "VIDEO bezel.zoom.y", "Vertical zoom into the picture, %", 0, 100, &conf.vid.bezelZoomY, -1},
	};
	for (const auto& s : sizes) {
		int* field = s.field;
		const int slot = s.slot;
		num(s.name, s.key, s.help, s.lo, s.hi, [field]() -> double {return *field;}, [field, slot](double v) {
				*field = int(v);
				if (slot >= 0) bezel_keep(QString::fromStdString(conf.vid.bezel), slot, int(v));
			}, CVA_FILL);
	}
	word("video.bezel.behind", "VIDEO bezel.behind", "What is behind the bezel", bezelBackTab, []() -> double {
			bezel_store_read();
			return bezel_back_name(conf.vid.bezelBackdrop) ? conf.vid.bezelBackdrop : BEZEL_BACK_NONE;
		}, [](double v) {
			conf.vid.bezelBackdrop = int(v);
			bezel_keep(QString::fromStdString(conf.vid.bezel), BEZEL_BACKDROP, int(v));
		}, CVA_FILL);
	text("video.bezel.light", "VIDEO bezel.light", "Color of the light in the hexagons, as #rrggbb", []() {
			bezel_store_read();
			return QColor::fromRgb(QRgb(conf.vid.bezelLight)).name();
		}, [](const QString& s) {
			const QColor col(s);
			if (!col.isValid()) return QString("not a color");
			conf.vid.bezelLight = int(col.rgb() & 0xffffff);
			bezel_keep(QString::fromStdString(conf.vid.bezel), BEZEL_LIGHT, conf.vid.bezelLight);
			return QString();
		}, CVA_FILL);
	yn("video.bezel.inside", "VIDEO bezel.inside", "Bezel as wide as the window", CV_IO(conf.vid.bezelInside), CVA_FILL);
	yn("video.bezel.dark", "VIDEO bezel.dark", "Bezel in a dark room", CV_IO(conf.vid.bezelDark), CVA_FILL);

	yn("video.vsync", "VIDEO vsync", "Wait for the display's refresh", CV_IO(conf.vid.vsync), CVA_WINDOW);
	yn("video.lowlatency", "VIDEO lowlatency", "Show each frame at once", CV_IO(conf.vid.lowLatency));
	yn("video.frameskip", "VIDEO frameskip", "Skip frames when the computer is too slow", CV_IO(conf.vid.frameSkip));
	num("video.runahead", "VIDEO runahead", "Frames to run ahead", 0, 2, CV_IO(conf.emu.runahead));
}

static void time_vars() {
	one_of("time.slowmo", "VIDEO slowmo", "Slow motion, times slower", steps(xtime_slow_steps), CV_IO(conf.emu.slowDiv), CVA_ACTIONS);
	word("time.slowmo.hold", "VIDEO slowmo.hold", "How the Slow motion key works", holdNames, CV_IO(conf.emu.slowHold));
	one_of("time.ffwd", "VIDEO ffwd", "Fast forward, times faster", steps(xtime_ffwd_steps), CV_IO(conf.emu.ffMul), CVA_ACTIONS);
	word("time.ffwd.hold", "VIDEO ffwd.hold", "How the Fast forward key works", holdNames, CV_IO(conf.emu.ffHold));
	word("time.fast.hold", "VIDEO fast.hold", "How Fast mode's key works", holdNames, CV_IO(conf.emu.fastHold));
	word("time.fast.picture", "VIDEO fast.picture", "Picture in Fast mode", fastPicName, CV_IO(conf.emu.fastPic));
	num("time.fast.fps", "VIDEO fast.fps", "Frames a second shown in Fast mode", 1, 100, CV_IO(conf.emu.fastFps));
	yn("time.rewind", "VIDEO rewind", "Allow rewind", CV_IO(conf.emu.rewind.on), CVA_ACTIONS);
	num("time.rewind.step", "VIDEO rewind.step", "Frames between rewind points", 1, 50, CV_IO_THEN(conf.emu.rewind.step, rewind_clear()));
	num("time.rewind.secs", "VIDEO rewind.secs", "Seconds kept for rewind", 5, 300, CV_IO_THEN(conf.emu.rewind.secs, rewind_clear()));
}

static void window_vars() {
	yn("window.menubar", "VIDEO menubar", "Menu bar", []() -> double {return conf.win.menubar;}, CV_NO_SET, CVA_MENUBAR);
	yn("window.toolbar", "VIDEO toolbar", "Toolbar", CV_IO(conf.win.toolbar), CVA_WINDOW);
	pick("window.toolbar.icons", "VIDEO toolbar.icons", "Toolbar icon size", []() {return QStringList() << "auto" << "16" << "24";},
		[]() {return conf.win.tbIcons ? QString::number(conf.win.tbIcons) : QString("auto");},
		[](const QString& s) {conf.win.tbIcons = s.toInt(); return QString();}, CVA_ICONS);
	yn("window.toolbar.locked", "VIDEO toolbar.locked", "Toolbar buttons stay where they are", CV_IO(conf.win.tbLocked), CVA_TOOLBAR);
	yn("window.statusbar", "VIDEO statusbar", "Status bar", CV_IO(conf.win.statusbar), CVA_WINDOW);
	yn("window.ontop", "VIDEO ontop", "Always on top", CV_IO(conf.win.onTop), CVA_ONTOP);
	yn("window.borderless", "VIDEO borderless", "Borderless window", []() -> double {return conf.win.borderless;}, CV_NO_SET, CVA_BORDERLESS);
	yn("window.pointer.hide", "VIDEO pointer.hide", "Auto-hide the pointer", CV_IO(conf.win.ptrHide), CVA_POINTER);
	pick("window.style", "GENERAL style", "Style of the windows",
		[]() {return with_none("system", xres_list("styles", QStringList() << "*.qss"));},
		[]() {return conf.style.empty() ? QString("system") : QString::fromStdString(conf.style);},
		[](const QString& s) {
			const std::string style = (s == "system") ? std::string() : s.toStdString();
			if (style == conf.style) return QString();
			conf.style = style;
			dbgPaletteDefaults();		// the Debugger's colors go with the style
			loadStylePalette(style);
			return QString();
		}, CVA_ALL);
}

static void shot_vars() {
	str("shot.dir", "VIDEO scrDir", "Folder for screenshots", &conf.scrShot.dir, CVA_NONE, CVF_LOCAL | CVF_LOCK);
	pick("shot.format", "VIDEO scrFormat", "Screenshot format", []() {
			QStringList res;
			for (const auto& f : shotFormat) res << QString::fromStdString(f.first);
			return res;
		}, []() {return QString::fromStdString(conf.scrShot.format);},
		[](const QString& s) {conf.scrShot.format = s.toStdString(); return QString();}, CVA_NONE, CVF_LOCK);
	num("shot.count", "VIDEO scrCount", "Screenshots in a series", 0, 99, CV_IO(conf.scrShot.count));
	num("shot.interval", "VIDEO scrInterval", "Frames between a series' shots", 0, 99, CV_IO(conf.scrShot.interval));
	yn("shot.noborder", "VIDEO scrNoBord", "Shots without the border", CV_IO(conf.scrShot.noBorder));
	word("shot.source", "VIDEO scrSource", "The machine's picture, or the screen as shown", recSrcName, CV_IO(conf.scrShot.source));
	num("shot.scale", "VIDEO scrScale", "Scale of the machine's picture", 1, SHOT_SCALE_MAX, CV_IO(conf.scrShot.scale));
	str("shot.name", "VIDEO scrName", "Screenshot file name", &conf.scrShot.name, CVA_NONE, CVF_LOCK);
}

// the automatic recording's ends: "ram" (or "reset") and "==#6000"
static void auto_at(const QString& name, const QString& key, const QString& help, int* op, int* adr, const char* own, int flags) {
	text(name, key, help, [op, adr, own]() {return vrec_auto_text(*op, *adr, own);},
		[op, adr, own](const QString& s) {
			if (!vrec_auto_parse(s, op, adr)) return QString("%0, or an address as #6000, >=#6000").arg(own);
			vrec_auto_settings();
			return QString();
		}, CVA_NONE, flags);
}

static void rec_vars() {
	str("rec.ffmpeg", "VIDEO rec.ffmpeg", "Path to FFmpeg", &conf.rec.ffmpeg, CVA_NONE, CVF_LOCAL);
	str("rec.dir", "VIDEO rec.dir", "Folder for videos", &conf.rec.dir, CVA_NONE, CVF_LOCAL);
	word("rec.source", "VIDEO rec.source", "The machine's picture, or the screen as shown", recSrcName, CV_IO(conf.rec.source));
	num("rec.scale", "VIDEO rec.scale", "Scale of the machine's picture", 1, VREC_SCALE_MAX, CV_IO(conf.rec.scale));
	word("rec.fps", "VIDEO rec.fps", "Frame rate of videos", recFpsName, CV_IO(conf.rec.fps));
	word("rec.container", "VIDEO rec.container", "Video file format", recBoxName, CV_IO(conf.rec.container));
	word("rec.codec", "VIDEO rec.codec", "Video codec", recCodecName, CV_IO(conf.rec.codec));
	word("rec.chroma", "VIDEO rec.chroma", "Color subsampling", recChromaName, CV_IO(conf.rec.chroma));
	num("rec.crf", "VIDEO rec.crf", "Quality, lower is better", 0, 51, CV_IO(conf.rec.crf));
	pick("rec.preset", "VIDEO rec.preset", "Encoder speed", []() {
			QStringList res;
			for (int i = 0; vrecPresets[i]; i++) res << vrecPresets[i];
			return res;
		}, []() {return QString::fromStdString(conf.rec.preset);},
		[](const QString& s) {conf.rec.preset = s.toStdString(); return QString();});
	yn("rec.fps60", "VIDEO rec.fps60", "Play 50 FPS machines at 60", CV_IO(conf.rec.fps60));
	yn("rec.keeppitch", "VIDEO rec.keeppitch", "Keep the sound's pitch in videos at 60 FPS", CV_IO(conf.rec.keepPitch));
	yn("rec.autostart", "VIDEO rec.autostart", "Start recording by itself", CV_IO_THEN(conf.rec.autoStart, vrec_auto_settings()), CVA_NONE, CVF_LOCAL | CVF_LOCK);
	auto_at("rec.autostart.at", "VIDEO rec.autostart.at", "Where recording starts by itself", &conf.rec.autoStartOp, &conf.rec.autoStartAdr, "ram", CVF_LOCAL | CVF_LOCK);
	yn("rec.autostop", "VIDEO rec.autostop", "Stop recording by itself", CV_IO_THEN(conf.rec.autoStop, vrec_auto_settings()), CVA_NONE, CVF_LOCK);
	auto_at("rec.autostop.at", "VIDEO rec.autostop.at", "Where recording stops by itself", &conf.rec.autoStopOp, &conf.rec.autoStopAdr, "reset", CVF_LOCK);
	str("rec.name", "VIDEO rec.name", "Video file name", &conf.rec.name);
	word("rec.audio", "VIDEO rec.audio", "Sound codec", recAudioName, CV_IO(conf.rec.acodec));
	num("rec.abitrate", "VIDEO rec.abitrate", "Sound bitrate, kbps", 64, 512, CV_IO(conf.rec.abitrate));
	str("rec.extra", "VIDEO rec.extra", "More FFmpeg options", &conf.rec.extra, CVA_NONE, CVF_LOCAL);
	str("rec.override.video", "VIDEO rec.video.override", "FFmpeg options in place of the video ones", &conf.rec.videoOver, CVA_NONE, CVF_LOCAL);
	str("rec.override.sound", "VIDEO rec.sound.override", "FFmpeg options in place of the sound ones", &conf.rec.soundOver, CVA_NONE, CVF_LOCAL);
}

static void osd_vars() {
	yn("osd.show", "VIDEO osd", "Indicators and OSD, all at once", CV_IO(conf.osdShow), CVA_ACTIONS);
	pick("osd.icons", "VIDEO osd.icons", "Size of the signs", []() {return QStringList() << "auto" << "16" << "24";},
		[]() {return conf.osdIcons ? QString::number(conf.osdIcons) : QString("auto");},
		[](const QString& s) {conf.osdIcons = s.toInt(); return QString();});
	yn("osd.mouse", "LEDS mouse", "Mouse sign", CV_IO(conf.led.mouse));
	yn("osd.joystick", "LEDS joystick", "Joystick sign", CV_IO(conf.led.joy));
	yn("osd.keys", "LEDS keyscan", "Keyboard scan sign", CV_IO(conf.led.keys));
	yn("osd.tape", "LEDS tape", "Tape sign", CV_IO(conf.led.tape));
	yn("osd.disk", "LEDS disk", "Disk sign", CV_IO(conf.led.disk));
	yn("osd.messages", "LEDS message", "Messages over the picture", CV_IO(conf.led.message));
	text("osd.font", "VIDEO osd.font", "Font over the picture, as name,size,bold, or default", []() {
			QFont fnt;
			if (!OsdFont::readFont(conf.osdFont, &fnt)) return QString("default");
			return QString("%0,%1").arg(fnt.family()).arg(fnt.pointSize()) + (fnt.bold() ? ",bold" : "") + (fnt.italic() ? ",italic" : "");
		}, [](const QString& s) {
			if (s.isEmpty() || (s.compare("default", Qt::CaseInsensitive) == 0)) {
				conf.osdFont.clear();
				return QString();
			}
			const QStringList parts = s.split(',');
			QFont fnt(parts.first().trimmed());
			const int size = parts.value(1, "10").trimmed().toInt();
			bool ok = !fnt.family().isEmpty() && (size >= 4) && (size <= OSD_FONT_MAX);
			for (const QString& part : parts.mid(2)) {
				const QString word = part.trimmed().toLower();
				if (word == "bold") fnt.setBold(true);
				else if (word == "italic") fnt.setItalic(true);
				else ok = false;
			}
			if (!ok) return QString("a name, a size of 4 to %0 and bold if wanted: Consolas,10,bold").arg(OSD_FONT_MAX);
			if (!OsdFont::installed(fnt)) return QString("no such font on this computer");
			fnt.setPointSize(size);
			conf.osdFont = fnt.toString();
			return QString();
		});
	yn("watches.osd", "VIDEO watches.osd", "Watches over the picture", CV_IO(conf.watchOsd));
	yn("osd.fps", "LEDS fps", "FPS sign", CV_IO(conf.led.fps));
	yn("osd.halt", "LEDS halt", "HALT sign", CV_IO(conf.led.halt));
	yn("osd.clock", "LEDS clock", "CPU clock sign", CV_IO(conf.led.clock));
	yn("osd.fade", "LEDS fade", "Signs and messages fade away", CV_IO(conf.led.fade));
	yn("osd.snownotice", "LEDS snownotice", "Say when a game snows", CV_IO(conf.led.snowNotice));
	yn("osd.input", "VIDEO input.osd", "Input overlay", CV_IO(conf.iosd.on), CVA_IOSD);
	yn("osd.input.keys", "VIDEO input.osd.keys", "Keyboard in the input overlay", CV_IO(conf.iosd.keys), CVA_IOSD);
	yn("osd.input.joystick", "VIDEO input.osd.joy", "Joystick in the input overlay", CV_IO(conf.iosd.joy), CVA_IOSD);
	yn("osd.input.mouse", "VIDEO input.osd.mouse", "Mouse in the input overlay", CV_IO(conf.iosd.mouse), CVA_IOSD);
	word("osd.input.source", "VIDEO input.osd.source", "Input overlay shows the machine's reads, or your keys", iosdSrcName, CV_IO(conf.iosd.source), CVA_IOSD);
	word("osd.input.pos", "VIDEO input.osd.pos", "Input overlay's place", iosdPosName, CV_IO(conf.iosd.pos), CVA_IOSD);
	num("osd.input.size", "VIDEO input.osd.size", "Input overlay's size, % of the picture", IOSD_SIZE_MIN, IOSD_SIZE_MAX, CV_IO(conf.iosd.size), CVA_IOSD);
	num("osd.input.opacity", "VIDEO input.osd.opacity", "Input overlay's opacity, %", IOSD_OPACITY_MIN, 100, CV_IO(conf.iosd.opacity), CVA_IOSD);
}

// a machine with a pick of its own goes on with it
#define OWN_NOTE	"This machine keeps the one set for it in Options"

// snd_vol_heard() and xm_snd_apply() take the lock themselves: no CVF_LOCK with them. The master volume,
// Mute and the cuts are a number each, read by itself, by the sound's thread as well, which has no such lock.
static void sound_vars() {
	yn("sound.enabled", "SOUND enabled", "Sound", CV_IO(conf.snd.enabled));
	num("sound.volume", "SOUND volume.master", "Master volume, %", 0, 100, CV_IO(conf.snd.vol.master), CVA_ACTIONS);
	yn("sound.mute", "SOUND mute", "Mute", CV_IO(conf.snd.mute), CVA_ACTIONS);
	static const char* devs[SND_CH_COUNT] = {"Beeper", "Tape", "PSG", "General Sound", "DAC", "SAA1099"};
	for (int i = 0; i < SND_CH_COUNT; i++) {
		const QString ch = snd_ch_key(i);
		num("sound.volume." + ch, "SOUND volume." + ch, QString("%0 volume, %").arg(devs[i]), 0, SND_VOL_MAX,
			[i]() -> double {return conf.snd.lev[i];}, [i](double v) {conf.snd.lev[i] = int(v); snd_vol_heard();});
		yn("sound.mute." + ch, "SOUND mute." + ch, QString("Mute %0").arg(devs[i]),
			[i]() -> double {return !conf.snd.heard[i];}, [i](double v) {conf.snd.heard[i] = !v; snd_vol_heard();});
	}
	yn("sound.lowcut", "SOUND dc.filter", "Low cut (DC)", CV_IO(conf.snd.vol.dc));
	yn("sound.highcut", "SOUND filter", "High cut (anti-alias)", CV_IO(conf.snd.filter));
	pick("sound.board", "SOUND board.filter", "Board filter", []() {
			QStringList res("machine");
			for (int t = BEEP_LINE; t < BEEP_ALL; t++) res << snd_board_name(t);
			return res;
		}, []() {return QString(snd_board_name(conf.snd.all.board));},
		[](const QString& s) {conf.snd.all.board = snd_board_named(s.toStdString()); xm_snd_apply(); return QString();})
		.note = []() {return QString((conf.snd.own.board != SND_GLOBAL) ? OWN_NOTE : "");};
	pick("sound.psg.layout", "SOUND psg.layout", "PSG stereo layout", []() {
			QStringList res("machine");
			for (int t = AY_MONO; t <= AY_CBA; t++) res << xm_lay_name(t);
			return res;
		}, []() {return QString((conf.snd.all.lay < 0) ? "machine" : xm_lay_name(conf.snd.all.lay));},
		[](const QString& s) {
			conf.snd.all.lay = (s == "machine") ? LAY_MACHINE : xm_lay_named(s.toStdString(), LAY_MACHINE);
			xm_snd_apply();
			return QString();
		}).note = []() {return QString((conf.snd.own.lay != SND_GLOBAL) ? OWN_NOTE : "");};
	num("sound.separation", "SOUND separation", "Stereo width, %", 0, 100, CV_IO_THEN(conf.snd.sep, xm_snd_apply()));
	pick("sound.output", "SOUND soundsys", "Sound output", []() {
			QStringList res;
			for (int i = 0; sndTab[i].name; i++) res << sndTab[i].name;
			return res;
		}, []() {return QString::fromStdString(sndGetName());},
		[](const QString& s) {setOutput(s.toStdString().c_str()); return QString();});
	// a rate picked is no longer the device's
	one_of("sound.rate", "SOUND rate", "Sample rate, Hz", steps(sndRateTab), []() -> double {return conf.snd.rate;},
		[](double v) {conf.snd.rate = int(v); conf.snd.rateauto = 0; sound_open();});
	yn("sound.rate.auto", "SOUND rate_auto", "Use the device's sample rate", CV_IO_THEN(conf.snd.rateauto, sound_open()));
	num("sound.latency", "SOUND latency", "Sound buffer, ms", SND_LATENCY_MIN, SND_LATENCY_MAX, CV_IO_THEN(conf.snd.latency, sound_open()));
	yn("sound.latency.auto", "SOUND latency_auto", "Adjust the latency automatically", CV_IO(conf.snd.latauto));
	yn("sound.drive", "SOUND drive.on", "Drive sound", CV_IO_THEN(conf.snd.drive.on, ds_apply()));
	num("sound.drive.volume", "SOUND drive.volume", "Drive sound volume, %", 0, SND_VOL_MAX, CV_IO(conf.snd.drive.vol));
	static const char* packs[DS_KINDS][3] = {
		{"sound.drive.pack.5.25", "SOUND drive.pack.5.25", "Sound set for 5.25\" drives, or a folder of sounds"},
		{"sound.drive.pack.3.5", "SOUND drive.pack.3.5", "Sound set for 3.5\" drives, or a folder of sounds"}};
	for (int k = 0; k < DS_KINDS; k++) {
		pick(packs[k][0], packs[k][1], packs[k][2],
			[]() {return QDir(":/res/drives").entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);},
			[k]() {return QString::fromStdString(conf.snd.drive.pack[k]);},
			[k](const QString& s) {
				const bool folder = s.contains('/') || s.contains('\\');
				if (!QFileInfo(folder ? s : ":/res/drives/" + s).isDir()) return QString("no such sounds or folder");
				conf.snd.drive.pack[k] = s.toStdString();
				ds_apply();
				return QString();
			}, CVA_NONE, CVF_ANY | CVF_LOCAL);
	}
	yn("sound.gs.reset", "SOUND gs.reset", "Reset General Sound with the machine", CV_IO(conf.zx->gs->reset), CVA_NONE, CVF_GUEST);
	yn("sound.gs.stereo", "SOUND gs.stereo", "General Sound in stereo", []() -> double {return conf.zx->gs->stereo != GS_MONO;},
		[](double v) {conf.zx->gs->stereo = v ? GS_12_34 : GS_MONO;}, CVA_NONE, CVF_LOCK);
	text("sound.gs.neogs.rom", "SOUND gs.neogs.rom", "NeoGS ROM file", []() {return QString::fromUtf8(conf.ngsFile.c_str());},
		[](const QString& s) {xm_set_ngs_rom(s.toUtf8().constData()); return QString();}, CVA_NONE, CVF_GUEST | CVF_LOCAL);
}

static void media_vars() {
	num("tape.speed", "TAPE speed", "Tape speed, %", 95, 105, []() -> double {return conf.zx->tape->speed;},
		[](double v) {tape_set_speed(conf.zx->tape, int(v));}, CVA_TAPE, CVF_GUEST);
	yn("tape.autoplay", "TAPE autoplay", "Auto play and stop", CV_IO_THEN(conf.tape.autostart, tape_told()), CVA_TAPE, CVF_GUEST);
	yn("tape.fast", "TAPE fast", "Fast loading", CV_IO_THEN(conf.tape.fast, tape_told()), CVA_TAPE, CVF_GUEST);
	yn("tape.flash", "TAPE flash", "Load standard blocks at once", CV_IO_THEN(conf.tape.flash, tape_told()), CVA_TAPE, CVF_GUEST);
	yn("tape.edge", "TAPE edge", "Speed up turbo loaders", CV_IO_THEN(conf.tape.edge, tape_told()), CVA_TAPE, CVF_GUEST);
	yn("tape.rewind", "TAPE rewind", "Play starts a finished tape again", CV_IO_THEN(conf.tape.rewind, tape_told()), CVA_TAPE, CVF_GUEST);
	yn("tape.rewind.set", "TAPE rewind.set", "Play continues a finished tape with the next one of its set", CV_IO_THEN(conf.tape.setNext, tape_told()), CVA_TAPE, CVF_GUEST);
	one_of("tape.export.rate", "TAPE export.rate", "WAV export's sample rate, 0 is auto", QStringList("0") + steps(wav_export_rates()),
		CV_IO(conf.tape.exp.rate));
	one_of("tape.export.bits", "TAPE export.bits", "WAV export's bits", QStringList() << "16" << "8", CV_IO(conf.tape.exp.bits));
	num("tape.export.level", "TAPE export.level", "WAV export's level, %", 1, 100, CV_IO(conf.tape.exp.level));
	num("tape.export.lead", "TAPE export.lead", "Silence before the WAV export's sound, ms", 0, 10000, CV_IO(conf.tape.exp.lead));
	num("tape.export.tail", "TAPE export.tail", "Silence after the WAV export's sound, ms", 0, 10000, CV_IO(conf.tape.exp.tail));

	yn("disk.fast", "GENERAL fdcturbo", "Fast disk access", []() -> double {return (fdcFlag & FDC_FAST) ? 1 : 0;},
		[](double v) {setFlagBit(v != 0, &fdcFlag, FDC_FAST);}, CVA_NONE, CVF_GUEST);
	num("disk.interleave", "GENERAL flpinterleave", "Sector interleave of new TR-DOS disks", 1, 8, []() -> double {return flp_get_interleave();},
		[](double v) {flp_set_interleave(int(v));}, CVA_NONE, CVF_GUEST);
	word("disk.boot", "GENERAL boot", "What a TR-DOS disk with no boot file starts", boot_name, CV_IO_THEN(conf.boot, boot_apply_options()));
	text("disk.boot.file", "GENERAL boot.file", "Boot file, or empty for boot.$B in the config folder",
		[]() {return QString::fromUtf8(conf.bootFile.c_str());},
		[](const QString& s) {conf.bootFile = QDir::fromNativeSeparators(s.trimmed()).toUtf8().constData(); boot_apply_options(); return QString();}, CVA_NONE, CVF_LOCAL);
	text("disk.boot.color", "GENERAL boot.color", "Color of the TR-DOS file menu, as #rrggbb",
		[]() {return conf.bootColor.name();},
		[](const QString& s) {
			const QColor col(s);
			if (!col.isValid()) return QString("not a color");
			conf.bootColor = col;
			return QString();
		}, CVA_PICTURE, CVF_LOCK);
	yn("folder.write", "GENERAL folder.write", "Write to folders used as disks", []() -> double {return conf.fold.rw;},
		[](double v) {
			if (conf.fold.rw && !v) {
				emu_lock();
				fold_read_only(conf.zx, "made read-only");
				emu_unlock();
			}
			conf.fold.rw = v ? 1 : 0;
		});
	yn("folder.trash", "GENERAL folder.trash", "Move files deleted from folder disks to the trash", CV_IO(conf.fold.trash));

	yn("saves.pergame", "SAVES pergame", "Keep saves in a folder for each game", CV_IO(conf.saves.perGame));
	num("saves.quick.keep", "SAVES quick.keep", "Quick saves kept", 1, 99, CV_IO(conf.saves.quickKeep));
	word("saves.media", "SAVES media", "Keep tapes and disks inside saves, or only link them", saveMediaName, CV_IO(conf.saves.carry));
	word("saves.snapshot.media", "SAVES snapshot.media", "Keep tapes and disks inside snapshots, or only link them", snapMediaName,
		CV_IO(conf.saves.snapMedia));
	yn("saves.snapshot.load", "SAVES snapshot.load", "Open a snapshot's tape and disks", CV_IO(conf.saves.snapLoad));
	yn("saves.exit", "SAVES exit", "Save on exit", CV_IO(conf.saves.exitOn));
	num("saves.exit.keep", "SAVES exit.keep", "Saves on exit kept", 1, 99, CV_IO(conf.saves.exitKeep));
	yn("saves.auto", "SAVES auto", "Save every few minutes", CV_IO(conf.saves.timedOn));
	num("saves.auto.minutes", "SAVES auto.minutes", "Minutes between autosaves", 1, 60, CV_IO(conf.saves.timedMin));
	num("saves.auto.keep", "SAVES auto.keep", "Autosaves kept", 1, 99, CV_IO(conf.saves.timedKeep));
	text("saves.folder", "SAVES folder", "Folder for saves, \"\" for the default one", []() {return conf.saves.dir;},
		[](const QString& s) {conf.saves.dir = QDir::fromNativeSeparators(s); return QString();}, CVA_NONE, CVF_LOCAL);
	yn("saves.clean", "SAVES clean", "Delete old saves at start", CV_IO(conf.saves.cleanOn));
	num("saves.clean.days", "SAVES clean.days", "Days after which a save is old", 1, 999, CV_IO(conf.saves.cleanDays));
	yn("saves.keep.one", "SAVES keep.one", "Always keep a game's newest save", CV_IO(conf.saves.keepOne));
}

static void input_vars() {
	yn("input.mouse.swap", "INPUT mouse.swapButtons", "Swap mouse buttons", CV_IO(conf.zx->mouse->swapButtons), CVA_NONE, CVF_LOCK);
	num("input.mouse.sensitivity", "INPUT mouse.sensitivity", "Mouse sensitivity", 0.1, 1.9,
		[]() -> double {return conf.zx->mouse->sensitivity;}, [](double v) {conf.zx->mouse->sensitivity = float(v);}, CVA_NONE, CVF_LOCK).type = CVT_REAL;
	pick("input.keymap", "INPUT keymap", "Keyboard layout", []() {
			QStringList res(KMAP_MACHINE);
			for (const auto& km : keymap_list()) res << (km.second.isEmpty() ? QString(KMAP_BUILTIN) : km.second);
			return res;
		}, []() {
			return conf.kmapBymac ? QString(KMAP_MACHINE) : conf.kmapName.empty() ? QString(KMAP_BUILTIN) : QString::fromUtf8(conf.kmapName.c_str());
		}, [](const QString& s) {
			conf.kmapBymac = (s == KMAP_MACHINE) ? 1 : 0;
			if (!conf.kmapBymac) conf.kmapName = (s == KMAP_BUILTIN) ? std::string() : s.toStdString();
			loadKeys();
			return QString();
		});
	yn("input.keyboard.typing", "INPUT keyboard.typing", "Keys type the symbols printed on them", CV_IO(conf.kbdTyping));
	yn("input.keyboard.basic", "INPUT keyboard.basic", "48 BASIC is typed letter by letter", CV_IO(conf.kbdBasic), CVA_NONE, CVF_LOCK);
	word("input.keyboard.ghosting", "INPUT keyboard.ghosting", "Keyboard ghosting", ghost_name, []() -> double {return conf.kbdGhost;},
		[](double v) {xm_ghost_pick(int(v));});
	for (int i = 0; i < 2; i++) {
		// in percent, as the Gamepads window has it
		num(i ? "input.gamepad.deadzone2" : "input.gamepad.deadzone", i ? "INPUT deadzone2" : "INPUT deadzone",
			i ? "Gamepad 2 dead zone, %" : "Gamepad 1 dead zone, %", 0, 100,
			[i]() -> double {return (i ? conf.gpctrl->gpadb : conf.gpctrl->gpada)->deadPercent();},
			[i](double v) {(i ? conf.gpctrl->gpadb : conf.gpctrl->gpada)->setDeadPercent(int(v));});
		pick(i ? "input.gamepad.layout2" : "input.gamepad.layout", i ? "INPUT padlayout2" : "INPUT padlayout",
			i ? "Gamepad 2 is an Xbox or a six-button pad" : "Gamepad 1 is an Xbox or a six-button pad",
			[]() {return QStringList({pad_layout_key[GPL_XBOX], pad_layout_key[GPL_SIX]});},
			[i]() {return QString(pad_layout_key[(i ? conf.gpctrl->gpadb : conf.gpctrl->gpada)->layout()]);},
			[i](const QString& s) {
				const bool ok = (i ? conf.gpctrl->gpadb : conf.gpctrl->gpada)->pickLayout((s == pad_layout_key[GPL_SIX]) ? GPL_SIX : GPL_XBOX);
				return ok ? QString() : QString("pick a gamepad for player %0 first").arg(i + 1);
			}, CVA_PADWIN);
	}
	yn("input.gamepad.files", "INPUT padfiles", "Use the gamepad files that come with games", []() -> double {return conf.gpctrl->gameOn;},
		[](double v) {
			conf.gpctrl->gameOn = (v != 0);
			if (!v) conf.gpctrl->gameRevert();
		});
	yn("keywin.dock", "GENERAL keywin.dock", "Virtual keyboard under the window", CV_IO(conf.keywin.dock), CVA_KEYWIN);
	pick("keywin.skin", "GENERAL keywin.skin", "Virtual keyboard skin", vkbd_skins,
		[]() {return QString::fromStdString(conf.keywin.skin);}, [](const QString& s) {vkbd_pick(s); return QString();}, CVA_KEYWIN);
	static const char* tones[] = {"black", "white", "magenta", "washed"};
	pick("keywin.plain", "GENERAL keywin.plain", "Skin color when the skin goes by machine", []() {
			QStringList res;
			for (const char* t : tones) res << t;
			return res;
		}, []() {return QString::fromStdString(conf.keywin.plain);},
		[](const QString& s) {conf.keywin.plain = s.toStdString(); return QString();}, CVA_KEYWIN);
	yn("keywin.bymachine", "GENERAL keywin.bymachine", "Choose the skin by machine", CV_IO(conf.keywin.bymac), CVA_KEYWIN);
	yn("keywin.hover", "GENERAL keywin.hover", "Highlight the key under the pointer", CV_IO(conf.keywin.hover), CVA_KEYWIN);
}

static void debugger_vars() {
	num("debugger.data.rows", "DEBUGA dbsize", "Bytes in a DB line", 1, 16, CV_IO(conf.dbg.dbsize), CVA_ALL);
	num("debugger.data.words", "DEBUGA dwsize", "Words in a DW line", 1, 16, CV_IO(conf.dbg.dwsize), CVA_ALL);
	num("debugger.data.text", "DEBUGA dmsize", "Characters in a text line", 1, 128, CV_IO(conf.dbg.dmsize), CVA_ALL);
	num("debugger.stack.offset", "DEBUGA stack.offset", "First offset in the stack panel, even", -16, 16,
		[]() -> double {return conf.dbg.stackofs;}, [](double v) {conf.dbg.stackofs = int(v) & ~1;}, CVA_ALL);
	yn("debugger.labels.image", "DEBUGA labels.image", "Load an image's labels with it", []() -> double {return conf.dbg.imglabels;},
		[](double v) {
			conf.dbg.imglabels = v ? 1 : 0;
			if (!v) labels_image(QString());	// the set from before is back
		}, CVA_ALL);
	yn("debugger.labels.rom", "DEBUGA labels.rom", "Names of ROM routines", CV_IO_THEN(conf.dbg.romlabels, labels_touch()), CVA_ALL);
	yn("debugger.labels.sysvars", "DEBUGA labels.sysvars", "Names of system variables", CV_IO_THEN(conf.dbg.sysvars, labels_touch()), CVA_ALL);
	yn("debugger.session.machine", "DEBUGA session.machine", "Save the machine in a session", CV_IO(conf.dbg.sessmac));
	yn("debugger.session.images", "DEBUGA session.images", "Save the tape and disks in a session", CV_IO(conf.dbg.sessimg));
	word("debugger.numbers", "DEBUGA numbers", "How numbers look: #FFFF, $FFFF, FFFFh or 65535", numFmtNames, []() -> double {return conf.dbg.numfmt;},
		[](double v) {dbg_set_numfmt(int(v));}, CVA_ALL);
	yn("debugger.numbers.tips", "DEBUGA number.tips", "Tips on numbers", CV_IO(conf.dbg.numtips));
	yn("debugger.show.ports", "DEBUGA show.ports", "Ports in the side panel", CV_IO(conf.dbg.showports), CVA_ALL);
	yn("debugger.show.signals", "DEBUGA show.signals", "Signals in the side panel", CV_IO(conf.dbg.showsig), CVA_ALL);
	yn("debugger.show.ray", "DEBUGA show.ray", "The beam in the side panel", CV_IO(conf.dbg.showray), CVA_ALL);
	yn("debugger.show.frame", "DEBUGA show.frame", "The frame in the side panel", CV_IO(conf.dbg.showfrm), CVA_ALL);
	text("debugger.font", "DEBUGA font", "Debugger font, as name,size", []() {
			return QString("%0,%1").arg(conf.dbg.font.family()).arg(conf.dbg.font.pointSize());
		}, [](const QString& s) {
			QFont fnt = conf.dbg.font;
			const QString name = s.section(',', 0, 0).trimmed();
			bool ok = true;
			const int size = s.contains(',') ? s.section(',', 1).trimmed().toInt(&ok) : fnt.pointSize();
			if (name.isEmpty() || !ok || (size < 4) || (size > 72)) return QString("a name and a size of 4 to 72: Consolas,10");
			fnt.setFamily(name);
			fnt.setPointSize(size);
			conf.dbg.font = fnt;
			return QString();
		}, CVA_ALL);
}

static void app_vars() {
	pick("app.start", "GENERAL start", "Machine at start", []() {
			QStringList res;
			for (int i = 0; start_name[i]; i++)
				if (i != MS_UNSET) res << start_name[i];
			return res;
		},
		[]() {return QString(start_name[(conf.macStart == MS_UNSET) ? MS_LAST : conf.macStart]);},
		[](const QString& s) {
			for (int i = 0; start_name[i]; i++)
				if (s == start_name[i]) conf.macStart = i;
			if ((conf.macStart == MS_THIS) && !xm_find(conf.macStartId)) conf.macStartId = conf.macId;
			return QString();
		});
	pick("app.start.machine", "GENERAL start.machine", "The machine that \"this\" starts", []() {
			QStringList res;
			for (const xMachine& mac : xm_list()) res << QString::fromLocal8Bit(mac.id.c_str());
			return res;
		}, []() {return QString::fromLocal8Bit(conf.macStartId.c_str());},
		[](const QString& s) {conf.macStartId = s.toLocal8Bit().constData(); return QString();});
	word("app.autorun", "GENERAL autorun", "Mount or run a tape or disk you open", autorun_name, CV_IO(conf.autorun));
	yn("app.savepaths", "GENERAL savepaths", "Remember tapes and disks", CV_IO(conf.storePaths));
	word("library.source", "DEBUGA library.source", "Where the Online Library searches", library_name, CV_IO(conf.dbg.libsrc), CVA_LIBRARY);
	yn("library.screens", "DEBUGA library.screens", "Screens in the Online Library", CV_IO(conf.dbg.libscr), CVA_LIBRARY);
	xConVar& rate = num("slideshow.rating", "DEBUGA slideshow.rating", "Lowest rating of the Slide Show's pictures", 1, 5,
		[]() -> double {return conf.slides.rating;}, [](double v) {conf.slides.rating = qRound(v * 10) / 10.0;});
	rate.type = CVT_REAL;
	num("slideshow.from", "DEBUGA slideshow.from", "First year of the Slide Show's pictures, 0 for any", 0, 2100,
		[]() -> double {return conf.slides.from;}, [](double v) {conf.slides.from = slide_year(int(v));});
	num("slideshow.to", "DEBUGA slideshow.to", "Last year of the Slide Show's pictures, 0 for any", 0, 2100,
		[]() -> double {return conf.slides.to;}, [](double v) {conf.slides.to = slide_year(int(v));});
	num("slideshow.seconds", "DEBUGA slideshow.seconds", "Seconds each picture of the Slide Show stays", SLIDE_SECS_MIN, SLIDE_SECS_MAX, CV_IO(conf.slides.secs));
	yn("slideshow.names", "DEBUGA slideshow.names", "Names in the Slide Show", CV_IO(conf.slides.names));
	word("slideshow.order", "DEBUGA slideshow.order", "Which picture of the Slide Show is next", slides_order_name, CV_IO(conf.slides.order));
	word("slideshow.music", "DEBUGA slideshow.music", "Music of the Slide Show", slides_music_name, CV_IO(conf.slides.music));
	yn("media.autosave", "GENERAL savemedia", "Save changed disks and tapes automatically", CV_IO(conf.mediaSave));
	yn("cheats.offer", "GENERAL cheats.offer", "Offer cheats for the games Xpeccy+ knows", CV_IO(conf.cheatOffer));
	yn("app.exit.confirm", "GENERAL exit.confirm", "Confirm exit", CV_IO(conf.confexit));
	yn("app.single", "GENERAL single.instance", "Allow only one running copy", CV_IO_THEN(conf.single, single_apply(conf.single)));
	yn("app.pause.inactive", "GENERAL pause.inactive", "Pause in the background", CV_IO(conf.pauseInactive));
	yn("app.pause.menu", "GENERAL pause.menu", "Pause while a menu is open", CV_IO(conf.pauseMenu));
	yn("app.pause.resume", "GENERAL pause.resume", "Any key resumes", CV_IO(conf.pauseResume));
	yn("app.control", "GENERAL control", "Control port", CV_IO(conf.control.on), CVA_PORTS, CVF_LOCAL);
	num("app.control.port", "GENERAL port", "Control port's number", 1, 65535, CV_IO(conf.control.port), CVA_PORTS, CVF_LOCAL);
	yn("app.dezog", "GENERAL dezog", "DeZog port", CV_IO(conf.dezog.on), CVA_PORTS, CVF_LOCAL);
	num("app.dezog.port", "GENERAL dezog.port", "DeZog port's number", 1, 65535, CV_IO(conf.dezog.port), CVA_PORTS, CVF_LOCAL);
	word("app.update.check", "GENERAL update.check", "Check for updates", upd_check_name, []() -> double {return upd_period();},
		[](double v) {conf.upd.check = int(v);});
	word("app.update.channel", "GENERAL update.channel", "Update channel", upd_channel_name, []() -> double {return upd_channel();},
		[](double v) {conf.upd.channel = int(v);});

	text("netplay.server", "GENERAL netplay.server", "Lobby address, \"\" for the default one",
		[]() {return QString::fromStdString(conf.netplay.server);},
		[](const QString& s) {
			const QString url = net_lobby_url(s);
			if (s.isEmpty()) conf.netplay.server.clear();
			else if (url.isEmpty()) return QString("an address as https://host");
			else net_keep_server(url);
			return QString();
		}, CVA_NONE, CVF_LOCAL);
	text("netplay.name", "GENERAL netplay.name", "Your name", []() {return QString::fromStdString(conf.netplay.name);},
		[](const QString& s) {
			if (s.size() > NET_NAME_MAX) return QString("%0 characters at most").arg(NET_NAME_MAX);
			conf.netplay.name = s.toStdString();
			return QString();
		});
	text("netplay.session", "GENERAL netplay.session", "Session name", []() {return QString::fromStdString(conf.netplay.session);},
		[](const QString& s) {
			if (s.size() > NET_SESSION_MAX) return QString("%0 characters at most").arg(NET_SESSION_MAX);
			conf.netplay.session = s.toStdString();
			return QString();
		});
	yn("netplay.relayonly", "GENERAL netplay.relayonly", "Hide your address by connecting only through a relay", CV_IO(conf.netplay.relayOnly), CVA_NONE, CVF_LOCAL);
	word("netplay.guestpause", "GENERAL netplay.guestpause", "Guests may pause", guestPauseName, CV_IO(conf.netplay.guestPause), CVA_GUESTPAUSE);
	yn("netplay.marksshot", "GENERAL netplay.marksshot", "Marks in screenshots and video", CV_IO(conf.netplay.marksShot));
	yn("netplay.hostatstart", "GENERAL netplay.hostatstart", "Host a session at start", CV_IO(conf.netplay.hostAtStart), CVA_NONE, CVF_LOCAL);
	yn("netplay.admitall", "GENERAL netplay.admitall", "Let guests in without asking", CV_IO(conf.netplay.admitAll), CVA_NONE, CVF_LOCAL);
	word("netplay.sessionend", "GENERAL netplay.sessionend", "Keep the host's machine after a session, or return to yours", sessionEndName, CV_IO(conf.netplay.endOwn));
	word("netplay.guestlost", "GENERAL netplay.guestlost", "Go on or wait when a guest loses the connection", lost_wait_name, CV_IO(conf.netplay.lostWait));
	static const int secs[] = NPLW_SECONDS;
	QStringList waits;
	for (int s : secs) waits << QString::number(s);
	one_of("netplay.guestlost.wait", "GENERAL netplay.guestlostwait", "Seconds to wait for a lost guest, 0 for no limit", waits, CV_IO(conf.netplay.lostWaitS));

	yn("log.enabled", "LOG enabled", "Write the event log", CV_IO_THEN(conf.log.enabled, log_conf_changed(LOGC_ENABLED)));
	yn("log.console", "LOG console", "Write the log to the terminal too", CV_IO_THEN(conf.log.console, log_conf_changed(LOGC_CONSOLE)));
	pick("log.level", "LOG level", "Log level", []() {
			QStringList res;
			for (int i = XLL_ERROR; i <= XLL_TRACE; i++) res << QString(xlog_level_name(i)).toLower();
			return res;
		}, []() {return QString(xlog_level_name(conf.log.level)).toLower();},
		[](const QString& s) {conf.log.level = xlog_level_id(s.toLatin1().constData()); log_conf_changed(LOGC_LEVEL); return QString();});
	text("log.groups", "LOG groups", "Log levels of groups, as video:debug,net:off", log_groups_text,
		[](const QString& s) {log_groups_set(s); log_conf_changed(LOGC_GROUPS); return QString();});
	text("log.dir", "LOG dir", "Folder for logs, \"\" for the default one", []() {return QString::fromUtf8(conf.log.dir.c_str());},
		[](const QString& s) {conf.log.dir = s.toUtf8().constData(); log_conf_changed(LOGC_DIR); return QString();}, CVA_NONE, CVF_LOCAL);
}

const std::deque<xConVar>& cv_all() {
	if (cvTab.empty()) {
		video_vars();
		time_vars();
		window_vars();
		osd_vars();
		shot_vars();
		rec_vars();
		sound_vars();
		media_vars();
		input_vars();
		debugger_vars();
		app_vars();
	}
	return cvTab;
}

const xConVar* cv_find(const QString& name) {
	for (const xConVar& v : cv_all()) {
		if (v.name.compare(name, Qt::CaseInsensitive) == 0) return &v;
	}
	return nullptr;
}

static QString real_text(double val) {
	return QString::number(val, 'g', 4);
}

QString cv_value(const xConVar& v) {
	switch (v.type) {
		case CVT_YN: return YESNO(v.num() != 0);
		case CVT_INT: return QString::number(int(v.num()));
		case CVT_REAL: return real_text(v.num());
		case CVT_WORD: {
			const int num = int(v.num());
			for (int i = 0; v.words[i]; i++)
				if (i == num) return v.words[i];
			return QString::number(num);
		}
	}
	return v.text();
}

QStringList cv_choices(const xConVar& v) {
	QStringList res;
	if (v.type == CVT_YN) res << "yes" << "no";
	for (int i = 0; (v.type == CVT_WORD) && v.words[i]; i++) res << v.words[i];
	if (v.type == CVT_LIST) res = v.list();
	return res;
}

QString cv_allowed(const xConVar& v) {
	if (v.type == CVT_INT) return QString("%0 to %1").arg(int(v.lo)).arg(int(v.hi));
	if (v.type == CVT_REAL) return QString("%0 to %1").arg(real_text(v.lo), real_text(v.hi));
	return cv_choices(v).join(" | ");
}

QString cv_unquoted(const QString& s) {
	return ((s.size() > 1) && s.startsWith('"') && s.endsWith('"')) ? s.mid(1, s.size() - 2) : s;
}

bool cv_read(const xConVar& v, const QString& typed, QString* val) {
	QString s = cv_unquoted(typed.trimmed());
	bool ok = true;
	if ((v.type == CVT_INT) || (v.type == CVT_REAL)) {
		const double num = (v.type == CVT_INT) ? s.toInt(&ok) : s.toDouble(&ok);
		*val = s;
		return ok && std::isfinite(num) && (num >= v.lo) && (num <= v.hi);
	}
	if (v.type == CVT_TEXT) {
		*val = s;
		return true;
	}
	if ((v.type == CVT_YN) || v.yes) {
		static const char* const other[][2] = {{"on", "yes"}, {"1", "yes"}, {"off", "no"}, {"0", "no"}};
		for (const auto& o : other)
			if (s.compare(o[0], Qt::CaseInsensitive) == 0) s = o[1];
	}
	if (v.yes && (s.compare("yes", Qt::CaseInsensitive) == 0)) s = v.yes;
	const QStringList all = cv_choices(v);
	// a file's name goes without its extension too
	for (int bare = 0; bare < ((v.type == CVT_LIST) ? 2 : 1); bare++) {
		for (const QString& c : all) {
			if ((bare ? QFileInfo(c).completeBaseName() : c).compare(s, Qt::CaseInsensitive) != 0) continue;
			*val = c;
			return true;
		}
	}
	*val = s;
	return (v.flags & CVF_ANY) && !s.isEmpty();
}

QString cv_set(const xConVar& v, const QString& val) {
	if ((v.type == CVT_LIST) || (v.type == CVT_TEXT)) return v.setText(val);
	double num = val.toDouble();
	if (v.type == CVT_YN) num = (val == "yes") ? 1 : 0;
	for (int i = 0; (v.type == CVT_WORD) && v.words[i]; i++)
		if (val == v.words[i]) num = i;
	if (v.setNum) v.setNum(num);
	return QString();
}
