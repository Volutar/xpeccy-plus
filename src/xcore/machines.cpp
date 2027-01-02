#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QTimer>
#include <QCoreApplication>
#include <QRegularExpression>
#include <QVersionNumber>

#include "xcore.h"
#include "dezog.h"
#include "rzxrecord.h"
#include "../filer.h"
#include "szxmount.h"
#include "arcpath.h"
#include "../xgui/xgui.h"
#include "autostart.h"
#include "rewind.h"
#include "serial.h"
#include "../libxpeccy/xreplay.h"
#include "vfat_scan.h"
#include "pathways.h"
#include "vscalers.h"
#include "sysnext.h"
#include "npsync.h"
#include "netplay.h"
#include "../libxpeccy/xhash.h"

#include <QDirIterator>

#include <fstream>
#include <algorithm>
#include <map>

// Machines: what a machine is, and the one that is running.
//
// A definition says what a machine is - one file per machine, named by its id.
// The built-in ones ship in the binary's resources; machines/ in the config
// directory holds the user's. A user file whose id is a built-in one is a patch
// *over* it, not a replacement: the machine keeps taking the fixes an update
// brings and carries what the user changed on top. A user file with an id of
// its own is a machine of its own, inheriting the one it was made from. Either
// way that file is the only place the user's settings live - there is nothing
// about a machine in config.conf. The last part of this file brings a
// pre-machines profile, and a pre-patch config, across.
// See docs/machine-format.md for the format.

#define	MAC_DIR		"machines"
#define	MAC_SUFFIX	".conf"

// Every machine as the user has it, and - built on demand, since only the one
// that is running is ever asked for - the same machine without its patch, which
// is what a patch is written against. A machine of the user's own has no
// built-in half, so its "stock" is the machine it inherits.
static QList<xMachine> macList;
static QMap<QString, xMachine> macStock;

static QString xm_user_path(const std::string& id) {
	return xres_dir(MAC_DIR) + SLASH + QString::fromLocal8Bit(id.c_str()) + MAC_SUFFIX;
}

// one key of one file, kept as read so inherit can be resolved before any of
// it is applied

// a value is in the local code page, as the rest of the program has it, but in
// [rom] it is UTF-8: a ROM is opened by its UTF-8 name (rom_open), so a path
// with letters the code page has not still reaches the file

typedef struct {
	std::string sect;
	std::string name;
	std::string val;
} xMacLine;

typedef struct {
	QList<xMacLine> lines;
} xMacFile;

// Both stay loaded for the life of the process: which ids are in them is what
// tells a machine that ships from one of the user's own, and xm_stock() builds
// from them long after the list is up.
static QMap<QString, xMacFile> macSrc;		// what ships
static QMap<QString, xMacFile> macUsr;		// what the user wrote

// value vocabularies

typedef struct {
	const char* name;
	int val;
} xMacWord;

static xMacWord psgTypeTab[] = {
	{"none", SND_NONE}, {"ay", SND_AY}, {"ym", SND_YM}, {"ym2203", SND_YM2203},
	{"fuller", MAC_PSG_FULLER}, {NULL, 0}
};

static xMacWord stereoTab[] = {
	{"mono", AY_MONO}, {"abc", AY_ABC}, {"acb", AY_ACB}, {"bac", AY_BAC},
	{"bca", AY_BCA}, {"cab", AY_CAB}, {"cba", AY_CBA}, {NULL, 0}
};

// the old yes/no, and its other spellings, still read: yes is the card there
// always was. A value is written as the first name it has here
static xMacWord gsTab[] = {
	{"no", MAC_GS_NONE}, {"yes", MAC_GS_ORIGINAL}, {"neogs", MAC_GS_NEOGS},
	{"off", MAC_GS_NONE}, {"on", MAC_GS_ORIGINAL}, {"false", MAC_GS_NONE}, {"true", MAC_GS_ORIGINAL},
	{"0", MAC_GS_NONE}, {"1", MAC_GS_ORIGINAL}, {NULL, 0}
};

static xMacWord sdrvTab[] = {
	{"none", SDRV_NONE}, {"covox", SDRV_COVOX},
	{"soundrive1", SDRV_105_1}, {"soundrive2", SDRV_105_2}, {NULL, 0}
};

// what the beeper goes out through (BEEP_*, sndcommon.h)
static xMacWord beepTab[] = {
	{"line", BEEP_LINE}, {"speaker", BEEP_SPEAKER}, {"tv", BEEP_TV}, {"plus3", BEEP_PLUS3}, {"evo", BEEP_EVO},
	{"scorpion", BEEP_SCORPION}, {"atm", BEEP_ATM}, {"piezo", BEEP_PIEZO},
	{"lp5k", BEEP_LP5}, {"x-lp5-4", BEEP_LP5}, {NULL, 0}	// x-lp5-4: its name in the nightlies
};

static xMacWord joyTab[] = {
	{"none", MAC_JOY_NONE}, {"kempston", MAC_JOY_KEMPSTON}, {"kempston8", MAC_JOY_KEMPSTON8}, {NULL, 0}
};

static xMacWord joy2Tab[] = {
	{"none", MAC_JOY2_NONE}, {"kempston2", MAC_JOY2_KEMPSTON}, {"kempston2-8", MAC_JOY2_KEMPSTON8},
	{"fuller", MAC_JOY2_FULLER}, {NULL, 0}
};

static xMacWord diskTab[] = {
	{"none", DIF_NONE}, {"trdos", DIF_BDI}, {"plus3", DIF_P3DOS}, {NULL, 0}
};

static xMacWord divTab[] = {
	{"none", DIV_NONE}, {"divmmc", DIV_MMC}, {NULL, 0}
};

static xMacWord ideTab[] = {
	{"none", IDE_NONE}, {"nemo", IDE_NEMO}, {"nemo-a8", IDE_NEMOA8},
	{"nemo-evo", IDE_NEMO_EVO}, {"smuc", IDE_SMUC}, {"atm", IDE_ATM},
	{"profi", IDE_PROFI}, {"smuc2", IDE_SMUC2}, {NULL, 0}
};

// what a machine's PC keyboard talks; "none" leaves the core's own type alone
static xMacWord scanTab[] = {
	{"none", 0}, {"xt", KBD_XT}, {"at", KBD_AT}, {"ps2", KBD_PS2}, {NULL, 0}
};

// how its key matrix is wired: what ghosting has to go by (kbd_ghost_make)
static xMacWord ghostTab[] = {
	{"no", KBD_GW_NONE}, {"yes", KBD_GW_MATRIX}, {"plus3", KBD_GW_PLUS3}, {NULL, 0}
};

static xMacWord joySinTab[] = {
	{"bus", 0}, {"matrix", 1}, {NULL, 0}
};

static xMacWord clockTab[] = {
	{"none", MAC_CLOCK_NONE}, {"gluk", MAC_CLOCK_GLUK}, {NULL, 0}
};

static xMacWord zifiTab[] = {
	{"none", MAC_ZIFI_NONE}, {"esp", MAC_ZIFI_ESP}, {NULL, 0}
};

// the shadow RAM's switch; the first name of a value is the one written
static xMacWord shadowTab[] = {
	{"no", MAC_SHADOW_NONE}, {"robik", MAC_SHADOW_ROBIK},
	{"none", MAC_SHADOW_NONE}, {"yes", MAC_SHADOW_ROBIK}, {NULL, 0}
};

static xMacWord resetTab[] = {
	{"basic128", RES_128}, {"basic48", RES_48},
	{"dos", RES_DOS}, {"shadow", RES_SHADOW}, {NULL, 0}
};

// how much of the last out #FE the machine hears back on the ear input
static xMacWord earTab[] = {
	{"none", EAR_NONE}, {"2", EAR_ISSUE2}, {"3", EAR_ISSUE3}, {NULL, 0}
};

// what a snapshot calls the machine where its core alone does not say
static xMacWord snapTab[] = {
	{"core", 0}, {"plus2", SNAP_HW_PLUS2}, {NULL, 0}
};

// what a port nothing answers reads back
static xMacWord fbusTab[] = {
	{"none", FBUS_NONE}, {"ula", FBUS_ULA},
	{"asic", FBUS_ASIC}, {"attr", FBUS_ATTR}, {NULL, 0}
};

static int mac_snd_of(xMacWord* tab, const std::string& key, const std::string& val);

static const char* mac_word_name(xMacWord* tab, int val);

// While set, mac_apply() puts here the first key, or value of a key's words, this build does not
// know, with no warning (netplay: a machine sent as text)
struct macLack {
	std::string at;			// the key being read
	std::string key, val;		// the first not known, key empty: none
	bool word = false;		// ...a value: the key is known
	std::string meant;		// ...and what the machine takes it for
};
static thread_local macLack* macLackTo = nullptr;

// meant NULL: the key itself is not known
static void mac_lack(const std::string& val, const char* meant) {
	if (!macLackTo || !macLackTo->key.empty()) return;
	macLackTo->key = macLackTo->at;
	macLackTo->val = val;
	macLackTo->word = (meant != NULL);
	if (meant) macLackTo->meant = meant;
}

// id NULL: no warning for a value not in the table
static int mac_word(xMacWord* tab, const std::string& val, int def, const char* id) {
	for (int i = 0; tab[i].name; i++) {
		if (!strcmp(tab[i].name, val.c_str())) return tab[i].val;
	}
	if (id && macLackTo) {
		mac_lack(val, mac_word_name(tab, def));
		return def;
	}
	if (id) xlog(XLG_CONF, XLL_WARN, "machine %s: unknown value '%s'", id, val.c_str());
	return def;
}

// no port 55 without port 31
static void mac_joy_pair(int joy, int* joy2) {
	if ((joy == MAC_JOY_NONE) && (*joy2 != MAC_JOY2_FULLER)) *joy2 = MAC_JOY2_NONE;
}

// `joy` holds both joysticks in one key in a file; in netplay's signature the second is `joy2`
static void mac_joy_read(const std::string& val, int* joy, int* joy2, const char* id) {
	QStringList w = QString::fromLocal8Bit(val.c_str()).split(' ', X_SkipEmptyParts);
	*joy = mac_word(joyTab, w.isEmpty() ? val : w.at(0).toStdString(), MAC_JOY_KEMPSTON, id);
	*joy2 = (w.size() > 1) ? mac_word(joy2Tab, w.at(1).toStdString(), MAC_JOY2_NONE, id) : MAC_JOY2_NONE;
	mac_joy_pair(*joy, joy2);
}

static std::string mac_joy_text(int joy, int joy2) {
	std::string res = mac_word_name(joyTab, joy);
	if (joy2 != MAC_JOY2_NONE) res += std::string(" ") + mac_word_name(joy2Tab, joy2);
	return res;
}

// file

static QList<xMacLine> mac_read(const QString& path) {
	QList<xMacLine> res;
	QFile file(path);		// QFile, not ifstream: the built-in ones are resources
	if (!file.open(QFile::ReadOnly | QFile::Text)) {
		xlog(XLG_CONF, XLL_ERROR, "can't read machine %s", path.toLocal8Bit().data());
		return res;
	}
	// UTF-8; a file an earlier build wrote is in the system's code page, which a
	// Qt 6 stream would read as UTF-8 and lose every letter outside ASCII
	QByteArray raw = file.readAll();
	if (raw.startsWith("\xEF\xBB\xBF")) raw.remove(0, 3);
	QString txt = text_8bit(raw);
	std::string sect;
	xMacLine ln;
	foreach(QString line, txt.split('\n')) {
		line = line.section('#', 0, 0).section(';', 0, 0).trimmed();
		if (line.isEmpty()) continue;
		if (line.startsWith('[')) {
			sect = line.mid(1, line.indexOf(']') - 1).trimmed().toLower().toLocal8Bit().data();
			continue;
		}
		if (!line.contains('=')) continue;
		std::pair<std::string,std::string> spl = splitline((sect == "rom") ? line.toUtf8().data() : line.toLocal8Bit().data());
		ln.sect = sect;
		ln.name = spl.first;
		ln.val = spl.second;
		res << ln;
	}
	return res;
}

// rom

// an empty file name empties the bank, which is how a child or the user says
// "there is nothing here" over a set that has something

static void mac_rom_put(QList<xRomFile>& roms, const std::string& name, int foff, int fsize, int bank) {
	if (name.empty()) {
		for (int i = 0; i < roms.size(); i++) {
			if (roms[i].roffset == bank * 16) {
				roms.removeAt(i);
				return;
			}
		}
		return;
	}
	xRomFile rom;
	rom.name = name;
	rom.foffset = foff;
	rom.fsize = fsize;
	rom.roffset = bank * 16;
	for (int i = 0; i < roms.size(); i++) {
		if (roms[i].roffset == rom.roffset) {
			roms[i] = rom;		// a child names the banks it changes
			return;
		}
	}
	roms << rom;
}

// file[:foffset[:fsize]], both in KB, 0 size = as far as the file reaches. The
// numbers are read from the end, so a path with colons in it (C:/roms/x.rom) is
// a name.

static void mac_rom_add(QList<xRomFile>& roms, const std::string& val, int bank) {
	std::vector<int> num;
	std::string name = split_tail_nums(val, 2, num);
	mac_rom_put(roms, name, (num.size() > 0) ? num[0] : 0, (num.size() > 1) ? num[1] : 0, bank);
}

// where a key of the flat block goes in a definition file: its section,
// and the name it has there

static const struct {
	const char* key;
	const char* sect;
} macSectTab[] = {
	{"hw", "machine"}, {"cpu", "machine"}, {"cpu.frq", "machine"}, {"cpu.turbo", "machine"},
	{"memory", "machine"}, {"ram.cold", "machine"}, {"ram.noise", "machine"},
	{"reset", "machine"}, {"contio", "machine"}, {"issue", "machine"}, {"ear.rc", "machine"},
	{"contmem", "machine"}, {"scrp.wait", "machine"}, {"builtin", "machine"}, {"snapshot", "machine"},
	{"clock", "machine"}, {"shadow", "machine"}, {"zifi", "machine"},
	{"geometry", "video"}, {"contPattern", "video"}, {"earlyTiming", "video"},
	{"4t-border", "video"}, {"ULAplus", "video"}, {"DDpal", "video"},
	{"snow", "video"}, {"snow.crash", "video"}, {"floatbus", "video"}, {"border.min", "video"},
	{"border.any", "video"},
	{"bright", "video"}, {"cell.edges", "video"},
	{"psg.count", "sound"}, {"psg.type", "sound"}, {"psg.frq", "sound"},
	{"psg.stereo", "sound"}, {"gs", "sound"},
	{"saa", "sound"}, {"soundrive", "sound"}, {"beeper", "sound"}, {"beeper.mic", "sound"},
	{"psg.layout", "sound"}, {"board.filter", "sound"},
	{"disk", "storage"}, {"ide", "storage"}, {"drives", "storage"}, {"drive.sound", "storage"},
	{"divmmc", "storage"}, {"divmmc.ram", "storage"}, {"divmmc.eeprom", "storage"},
	{"zcontroller", "storage"},
	{"mouse", "input"}, {"mouse.wheel", "input"}, {"joy", "input"}, {"joy.buttons", "input"},
	{"kbd.scantab", "input"}, {"kbd.ghost", "input"}, {"joy.sinclair", "input"},
	{NULL, NULL}
};

static QString mac_key_place(const QString& key, QString* sect) {
	if (key.startsWith("rom")) {		// rom0..rom4, rom.gs, rom.font
		*sect = "rom";
		return key.startsWith("rom.") ? key.mid(4) : key;
	}
	*sect = "machine";
	for (int i = 0; macSectTab[i].key; i++) {
		if (key == macSectTab[i].key) *sect = macSectTab[i].sect;
	}
	return key;
}

// one line of a machine file, and the same thing out of a flat key: the table
// above is the only place that says where a key lives

static xMacLine mac_line(const char* sect, const char* name, const std::string& val) {
	xMacLine ln;
	ln.sect = sect;
	ln.name = name;
	ln.val = val;
	return ln;
}

static xMacLine mac_line_of_key(const QString& key, const std::string& val) {
	QString sect;
	QString nam = mac_key_place(key, &sect);	// fills sect, so not inline
	return mac_line(sect.toLocal8Bit().data(), nam.toLocal8Bit().data(), val);
}

static void mac_line_set(QList<xMacLine>& lines, const xMacLine& ln) {
	for (int i = 0; i < lines.size(); i++) {
		if ((lines[i].sect == ln.sect) && (lines[i].name == ln.name)) {
			lines[i] = ln;
			return;
		}
	}
	lines << ln;
}

// "1,2,4" - the turbo steps a board has, x1 always first. Anything the list
// cannot be read as leaves the board with no turbo rather than a made up one.
static int mac_turbo_tab(const std::string& src, double* tab) {
	int cnt = 0;
	tab[cnt++] = 1.0;
	foreach (QString part, QString::fromStdString(src).split(',', X_SkipEmptyParts)) {
		bool ok = false;
		double v = part.trimmed().toDouble(&ok);
		if (!ok || (v < 0.1) || (v > 8.0)) continue;
		if (v <= tab[cnt - 1]) continue;		// x1 is already there, and the list rises
		if (cnt >= TURBO_STEP_MAX) break;
		tab[cnt++] = v;
	}
	return cnt;
}

static std::string mac_turbo_str(const double* tab, int cnt) {
	QStringList out;
	for (int i = 0; i < cnt; i++)
		out << QString::number(tab[i], 'g', 4);
	return out.join(",").toStdString();
}

// the live board's steps, for the options page and the hotkey

std::string xm_turbo_str(Computer* comp) {
	if (!comp) return std::string("1");
	return mac_turbo_str(comp->turboTab, comp->turboCount);
}

static int turbo_find(Computer* comp, double mul) {
	for (int i = 0; i < comp->turboCount; i++) {
		if (fabs(comp->turboTab[i] - mul) < 1e-6) return i;
	}
	return -1;
}

// which of them the board runs at - a port turbo may have set it, not the
// switch - or -1 for a clock the list does not have
int xm_turbo_index(Computer* comp) {
	return comp ? turbo_find(comp, comp->hwMul) : -1;
}

// put the board on one of them; a reset brings hwMul back from turboStep
void xm_turbo_step(Computer* comp, int idx) {
	emu_lock();		// the change and its event with no frame end between
	comp->turboStep = (idx < 0) ? 1 : comp->turboTab[idx];
	compSetHwTurbo(comp, comp->turboStep);
	ts_bus_anew(comp);
	np_event(NPV_SPEED);
	emu_unlock();
}

// a board that takes it, picked or on the board
bool xm_gluk_fitted(Computer* comp, const xMachine* mac, int clock) {
	bool board = mac && (mac->builtin & MAC_BI_CLOCK);
	return hw_takes_gluk(comp->hw) && ((clock == MAC_CLOCK_GLUK) || board);
}

// the AVR is on the board either way: fitted is the module on its line and the ports that reach it
void xm_zifi_set(Computer* comp, int zifi) {
	zifi_fit(comp, (hw_takes_zifi(comp->hw) && (zifi == MAC_ZIFI_ESP)) ? 1 : 0);
}

void xm_turbo_set(Computer* comp, std::string src) {
	if (!comp) return;
	comp->turboCount = mac_turbo_tab(src, comp->turboTab);
	if (turbo_find(comp, comp->turboStep) < 0)		// a step that is gone: back to the base clock
		xm_turbo_step(comp, -1);
}

static void mac_defaults(xMachine& mac) {
	mac.memory = 128;
	mac.cpu = "Z80";
	mac.cpufrq = 3500000;
	mac.turboSteps = "1";
	mac.builtin = 0;
	mac.resbank = RES_128;
	mac.clock = MAC_CLOCK_NONE;
	mac.zifi = MAC_ZIFI_NONE;
	mac.earback = EAR_ISSUE3;
	mac.earrc = 0;
	mac.contio = 0;
	mac.contmem = 0;
	mac.scrpwait = 0;
	mac.snapModel = 0;
	mac.contPattern = 0;
	mac.early = 0;
	mac.brd4t = 0;
	mac.snow = 0;
	mac.snowcrash = 0;
	mac.shadow = 0;
	mac.bright = 1;
	mac.edges = 0;
	mac.floatbus = FBUS_NONE;
	mac.brdmin = VID_BRD_NONE;
	mac.brdany = 0;
	mac.ramCold.clear();
	mac.ramNoise = 0;
	mac.psgCount = 1;
	mac.psgType = SND_AY;
	mac.psgFrq = 0;
	mac.psgStereo = AY_MONO;
	mac.soundrive = SDRV_NONE;
	mac.disk = DIF_NONE;
	mac.ide = IDE_NONE;
	mac.drives = 2;		// more is rare enough to be asked for
	mac.drvSound = DS_DRIVES_DEF;
	mac.divmmc = DIV_NONE;
	mac.divmmcRam = 128;
	mac.divmmcWr = 0;
	mac.zc = 0;
	mac.mouse = 0;
	mac.mouseWheel = 0;
	mac.joy = MAC_JOY_KEMPSTON;
	mac.joy2 = MAC_JOY2_NONE;
	mac.scantab = 0;
	mac.kbdWiring = KBD_GW_NONE;
	mac.joyMatrix = 0;
	mac.gs = 0;
	mac.saa = 0;
	mac.beepmic = 0;
	mac.beepType = BEEP_LINE;
	mac.snd.lay = SND_GLOBAL;
	mac.snd.board = SND_GLOBAL;
	mac.ulaplus = 0;
	mac.ddpal = 0;
	mac.romBanks = 4;
}

static void mac_apply(xMachine& mac, const QList<xMacLine>& lines) {
	const char* id = mac.id.c_str();
	xArg arg;
	foreach(const xMacLine& ln, lines) {
		const std::string& nam = ln.name;
		const std::string& val = ln.val;
		if (macLackTo) macLackTo->at = nam;
		arg.s = val.c_str();
		arg.b = str2bool(val) ? 1 : 0;
		arg.i = strtol(arg.s, NULL, 0);
		arg.d = strtod(arg.s, NULL);
		if (ln.sect == "machine") {
			if (nam == "name") mac.name = val;
			else if (nam == "family") mac.family = val;
			else if (nam == "hw") mac.hw = val;
			else if (nam == "cpu") mac.cpu = val;
			else if (nam == "memory") mac.memory = arg.i;
			else if (nam == "ram.cold") mac.ramCold = val;
			else if (nam == "ram.noise") mac.ramNoise = toLimits(arg.i, 0, 1000);
			else if (nam == "cpu.frq") mac.cpufrq = arg.i;
			else if (nam == "cpu.turbo") mac.turboSteps = val;
			else if (nam == "builtin") {
				mac.builtin = 0;
				std::string taken;
				bool lack = false;
				foreach(QString w, QString::fromStdString(val).split(QRegularExpression("[ ,]+"), X_SkipEmptyParts)) {
					if (w == "disk") mac.builtin |= MAC_BI_DISK;
					else if (w == "ide") mac.builtin |= MAC_BI_IDE;
					else if (w == "clock") mac.builtin |= MAC_BI_CLOCK;
					else {
						lack = true;
						if (!macLackTo) xlog(XLG_CONF, XLL_WARN, "machine %s: unknown builtin '%s'", id, w.toLocal8Bit().data());
						continue;
					}
					taken += (taken.empty() ? "" : " ") + w.toStdString();
				}
				if (lack) mac_lack(val, taken.c_str());
			}
			else if (nam == "reset") mac.resbank = mac_word(resetTab, val, RES_128, id);
			else if (nam == "clock") mac.clock = mac_word(clockTab, val, MAC_CLOCK_NONE, id);
			else if (nam == "zifi") mac.zifi = mac_word(zifiTab, val, MAC_ZIFI_NONE, id);
			else if (nam == "issue") mac.earback = mac_word(earTab, val, EAR_ISSUE3, id);
			else if (nam == "ear.rc") mac.earrc = arg.b;
			else if (nam == "contio") mac.contio = arg.b;
			else if (nam == "contmem") mac.contmem = arg.b;
			else if (nam == "scrp.wait") mac.scrpwait = arg.b;
			else if (nam == "shadow") mac.shadow = mac_word(shadowTab, val, MAC_SHADOW_NONE, id);
			else if (nam == "snapshot") mac.snapModel = mac_word(snapTab, val, 0, id);
			else if (nam == "inherit") {}	// mac_build's, and it is done with
			else if (macLackTo) mac_lack(val, NULL);
			else
				xlog(XLG_CONF, XLL_WARN, "machine %s: unknown setting '%s'", id, nam.c_str());
		} else if (ln.sect == "video") {
			if (nam == "geometry") mac.geometry = val;
			else if (nam == "contPattern") mac.contPattern = arg.i;
			else if (nam == "earlyTiming") mac.early = arg.b;
			else if (nam == "4t-border") mac.brd4t = arg.b;
			else if (nam == "snow") mac.snow = arg.b;
			else if (nam == "snow.crash") mac.snowcrash = arg.b;
			else if (nam == "bright") mac.bright = arg.b;
			else if (nam == "cell.edges") mac.edges = arg.b;
			else if (nam == "floatbus") mac.floatbus = mac_word(fbusTab, val, FBUS_NONE, id);
			else if (nam == "border.min") mac.brdmin = brd_mode_id(val.c_str());
			else if (nam == "border.any") mac.brdany = arg.b;
			else if (nam == "ULAplus") mac.ulaplus = arg.b;
			else if (nam == "DDpal") mac.ddpal = arg.b;
			else mac_lack(val, NULL);
		} else if (ln.sect == "sound") {
			if (nam == "psg.count") mac.psgCount = toLimits(arg.i, 0, 3);
			else if (nam == "psg.type") mac.psgType = mac_word(psgTypeTab, val, SND_AY, id);
			else if (nam == "psg.frq") mac.psgFrq = arg.d;
			else if (nam == "psg.stereo") mac.psgStereo = mac_word(stereoTab, val, AY_MONO, id);
			else if (nam == "soundrive") mac.soundrive = mac_word(sdrvTab, val, SDRV_NONE, id);
			else if (nam == "gs") mac.gs = mac_word(gsTab, val, MAC_GS_NONE, id);
			else if (nam == "saa") mac.saa = arg.b;
			else if (nam == "beeper") mac.beepType = mac_word(beepTab, val, mac.beepType, id);	// a type gone: the one before
			else if (nam == "beeper.mic") mac.beepmic = arg.b;
			// the user's picks over Global, in their file only
			else if (nam == "psg.layout") mac.snd.lay = mac_snd_of(stereoTab, nam, val);
			else if (nam == "board.filter") mac.snd.board = mac_snd_of(beepTab, nam, val);
			else mac_lack(val, NULL);
		} else if (ln.sect == "storage") {
			if (nam == "disk") mac.disk = mac_word(diskTab, val, DIF_NONE, id);
			else if (nam == "ide") mac.ide = mac_word(ideTab, val, IDE_NONE, id);
			else if (nam == "drives") mac.drives = toLimits(arg.i, 1, 4);
			else if (nam == "drive.sound") {
				xDriveSnd d[4];
				ds_kinds_read(val, d);
				mac.drvSound = ds_kinds_text(d);
			}
			else if (nam == "divmmc") mac.divmmc = mac_word(divTab, val, DIV_NONE, id);
			else if (nam == "divmmc.ram") mac.divmmcRam = (arg.i > 128) ? 512 : 128;
			else if (nam == "divmmc.eeprom") mac.divmmcWr = (val == "writable") ? 1 : 0;
			else if (nam == "zcontroller") mac.zc = arg.b;
			else mac_lack(val, NULL);
		} else if (ln.sect == "input") {
			if (nam == "mouse") mac.mouse = arg.b;
			else if (nam == "mouse.wheel") mac.mouseWheel = arg.b;
			else if (nam == "joy") mac_joy_read(val, &mac.joy, &mac.joy2, id);
			else if (nam == "joy2") {	// a signature's, after its joy
				mac.joy2 = mac_word(joy2Tab, val, MAC_JOY2_NONE, id);
				mac_joy_pair(mac.joy, &mac.joy2);
			}
			// the key before joy was; it only ever meant the buttons
			else if (nam == "joy.buttons") {
				if (mac.joy != MAC_JOY_NONE) mac.joy = arg.b ? MAC_JOY_KEMPSTON8 : MAC_JOY_KEMPSTON;
			}
			else if (nam == "kbd.scantab") mac.scantab = mac_word(scanTab, val, 0, id);
			else if (nam == "kbd.ghost") mac.kbdWiring = mac_word(ghostTab, val, KBD_GW_NONE, id);
			else if (nam == "joy.sinclair") mac.joyMatrix = mac_word(joySinTab, val, 0, id);
			else mac_lack(val, NULL);
		} else if (ln.sect == "rom") {
			if (nam == "banks") mac.romBanks = toLimits(arg.i, 1, ROM_ROLE_BANKS);
			else if (nam == "gs") mac.roms.gsFile = val;
			else if (nam == "font") mac.roms.fntFile = val;
			else if ((nam.compare(0, 3, "rom") == 0) && isdigit(nam[3]))
				mac_rom_add(mac.roms.roms, val, atoi(nam.c_str() + 3));
			else
				xlog(XLG_CONF, XLL_WARN, "machine %s: unknown ROM key '%s'", id, nam.c_str());
		}
	}
}

static bool mac_known(const QString& id) {
	return macSrc.contains(id) || macUsr.contains(id);
}

// A machine is what it inherits, then what ships under its id, then the user's
// patch on top. With `withUser` off the last step is left out, and that is the
// machine a patch is written against - for a machine of the user's own, whose
// id ships nothing, simply the machine it inherits.
//
// What is inherited is always the parent *as it ships*. Inheritance is how the
// definitions are written - a +2 is a 128K with a couple of lines changed - and
// it is not something the user asked for, so changing the 128K must not move
// the +2 with it. For the same reason a machine of the user's own is a snapshot:
// it is written out against the stock parent, carrying what the parent was
// patched with as its own, and stays put when that patch changes later.

// What the Next sets itself, or has no such device: not in a user's file, an old one's dropped
static const char* const nextOwnKeys[] = {
	"cpu.frq", "cpu.turbo", "contio", "contmem", "issue", "scrp.wait",
	"geometry", "contPattern", "earlyTiming", "4t-border", "snow", "snow.crash", "floatbus", "ULAplus", "DDpal",
	"psg.count", "psg.type", "psg.frq", "psg.stereo", "gs", "saa", "soundrive", "beeper", "beeper.mic",
	"psg.layout", "board.filter",		// it follows Global: its stereo is its software's
	"disk", "drives", "drive.sound", "ide", "mouse.wheel", "joy", "joy.buttons", NULL
};

static bool mac_next_owns_key(const std::string& name) {
	for (int i = 0; nextOwnKeys[i]; i++)
		if (name == nextOwnKeys[i]) return true;
	return false;
}

static bool mac_next_owns(const xMacLine& ln) {
	return (ln.sect != "rom") && mac_next_owns_key(ln.name);	// "gs" in [rom] is the GS ROM's file
}

static QList<xMacLine> mac_next_drop(const QList<xMacLine>& lines) {
	QList<xMacLine> res;
	foreach(const xMacLine& ln, lines)
		if (!mac_next_owns(ln)) res << ln;
	return res;
}

// what a machine inherits: its shipped file's word, the user's file's over it
static QString mac_parent(const QString& id) {
	QString parent;
	foreach(const xMacLine& ln, macSrc.value(id).lines + macUsr.value(id).lines)
		if ((ln.sect == "machine") && (ln.name == "inherit")) parent = QString::fromLocal8Bit(ln.val.c_str());
	return parent;
}

// an own pick that names the spec's value is the spec; a machine with no name has its id
static void mac_finish(xMachine& mac) {
	if (mac.snd.lay == mac.psgStereo) mac.snd.lay = LAY_MACHINE;
	if (mac.snd.board == mac.beepType) mac.snd.board = BOARD_MACHINE;
	if (mac.name.empty()) mac.name = mac.id;
}

static xMachine mac_build(const QString& id, int depth, bool withUser) {
	xMachine mac;
	const QList<xMacLine>& lines = macSrc.value(id).lines;
	const QList<xMacLine>& mine = macUsr.value(id).lines;
	const QString parent = mac_parent(id);
	if (parent.isEmpty()) {
		mac_defaults(mac);
	} else if (!mac_known(parent) || (depth > 8)) {
		xlog(XLG_CONF, XLL_ERROR, "machine %s: can't inherit %s",
			id.toLocal8Bit().data(), parent.toLocal8Bit().data());
		mac_defaults(mac);
	} else {
		mac = mac_build(parent, depth + 1, false);	// roms and all
	}
	mac.id = id.toLocal8Bit().data();
	mac.parent = parent.toLocal8Bit().data();
	mac_apply(mac, lines);
	if (withUser) {
		std::string hw = mac.hw;
		foreach(const xMacLine& ln, mine)
			if ((ln.sect == "machine") && (ln.name == "hw")) hw = ln.val;
		HardWare* core = findHardware(hw.c_str());
		mac_apply(mac, (core && (core->id == HW_ZXNEXT)) ? mac_next_drop(mine) : mine);
	}
	mac_finish(mac);
	return mac;
}

// the lines mac_build applies over mac_defaults, in order; next: a Next's user lines dropped
static QList<xMacLine> mac_def_lines(const QString& id, int depth, bool withUser, bool next) {
	const QString parent = mac_parent(id);
	QList<xMacLine> res;
	if (!parent.isEmpty() && mac_known(parent) && (depth <= 8))
		res = mac_def_lines(parent, depth + 1, false, next);
	QList<xMacLine> own = macSrc.value(id).lines;
	if (withUser) own += next ? mac_next_drop(macUsr.value(id).lines) : macUsr.value(id).lines;
	foreach(const xMacLine& ln, own)
		if (!((ln.sect == "machine") && (ln.name == "inherit"))) res << ln;
	return res;
}

// a machine of lines alone, as mac_build makes one with no parent (netplay: the host's)
static xMachine mac_of_lines(const std::string& id, const QList<xMacLine>& lines) {
	xMachine mac;
	mac_defaults(mac);
	mac.id = id;
	mac_apply(mac, lines);
	mac_finish(mac);
	return mac;
}

// load

static void mac_scan_dir(const QString& dir, QMap<QString, xMacFile>& dst) {
	xMacFile mf;
	foreach(QString name, QDir(dir).entryList(
			QStringList() << ("*" MAC_SUFFIX), QDir::Files, QDir::Name)) {
		mf.lines = mac_read(dir + "/" + name);
		dst[QFileInfo(name).completeBaseName()] = mf;
	}
}

static void mac_scan() {
	mac_scan_dir(xres_root(MAC_DIR), macSrc);
	mac_scan_dir(xres_dir(MAC_DIR), macUsr);
}

// the machine list reads in the order the cores are in, which phase 1 put in
// lineage order - the Sinclair machines, then the clones that came from them

extern "C" tabHwItem tabHwPtr[];

static int mac_core_order(const std::string& hw) {
	for (int i = 0; tabHwPtr[i].id != HW_NULL; i++) {
		if (tabHwPtr[i].core && (hw == tabHwPtr[i].core->name)) return i;
	}
	return 9999;
}

static bool mac_before(const xMachine& a, const xMachine& b) {
	int oa = mac_core_order(a.hw);
	int ob = mac_core_order(b.hw);
	return (oa != ob) ? (oa < ob) : (a.id < b.id);
}

void xm_load_all() {
	macList.clear();
	macStock.clear();
	macSrc.clear();
	macUsr.clear();
	mac_scan();
	QStringList ids = macSrc.keys();
	foreach(QString id, macUsr.keys()) {
		if (!ids.contains(id)) ids << id;
	}
	foreach(QString id, ids) {
		macList << mac_build(id, 0, true);
	}
	std::sort(macList.begin(), macList.end(), mac_before);
	xlog(XLG_CONF, XLL_INFO, "%i machines, %i of them the user's",
		(int)macList.size(), (int)macUsr.size());
}

// The machine as it ships, which is what a patch of the user's is written
// against; for a machine of their own it is the one it inherits. Built when
// asked and kept, since the answer only changes when the list is read again.

const xMachine* xm_stock(std::string id) {
	QString qid = QString::fromLocal8Bit(id.c_str());
	if (!mac_known(qid)) return NULL;
	if (!macStock.contains(qid)) macStock[qid] = mac_build(qid, 0, false);
	return &macStock[qid];
}

bool xm_ships(const std::string& id) {
	return macSrc.contains(QString::fromLocal8Bit(id.c_str()));
}

const QList<xMachine>& xm_list() {
	return macList;
}

// netplay: the host's machine on a guest, out of the list and never written (xm_borrow)
static xMachine macBorrowed;
static QList<xMacLine> macBorrowLines;	// the host's lines it was made of, its ROMs left out
static bool macBorrow = false;

bool xm_borrowed() {
	return macBorrow;
}

const xMachine* xm_find(std::string id) {
	if (macBorrow && (id == conf.macId)) return &macBorrowed;
	for (int i = 0; i < macList.size(); i++) {
		if (macList[i].id == id) return &macList[i];
	}
	return NULL;
}

// the first machine built on that core. More than one machine can share a
// core - a 48K with a Beta Disk is still a ZX48 - so this answers "what does
// this core usually come as", not "which machine is running".

const xMachine* xm_find_by_core(std::string hw) {
	for (int i = 0; i < macList.size(); i++) {
		if (macList[i].hw == hw) return &macList[i];
	}
	return NULL;
}


#define	PS_NONE		0
#define	PS_MACHINE	1
#define	PS_ROMSET	2
#define	PS_VIDEO	3
#define	PS_SOUND	4
#define	PS_INPUT	5
#define	PS_TAPE		6
#define	PS_DISK		7
#define	PS_IDE		8
#define	PS_SDC		9
#define	PS_SLOT		10
#define	PS_DEBUGA	11

// ------------------------------------------------------------- the machine

// One machine per process, built from its definition with the user's patch
// already in it - so a fix shipped in an update reaches a machine the user has
// been tweaking.
//
// A config written before the patch files kept the same settings in
// [MACHINE.<id>] blocks of config.conf. They are read into this map and written
// out as machine files once, by xm_over_migrate().

typedef QList<QPair<std::string, std::string> > xMacOver;
static QMap<QString, xMacOver> macOver;

// A machine is only worth writing back once it has been built. Until then
// conf.macId is no more than what the config file asked for, while the Computer
// still carries the dummy hardware - and writing that out as "what the user
// changed" would wreck the machine's file. Reading the configuration again
// (import, reset to defaults) puts it back to that state on purpose.

static bool macLive = false;
static bool padWanted = false;		// xm_pad_joy(): a player drives the Kempston already

void xm_drop_running() {
	macLive = false;
}

void xm_over_add(const std::string& id, const std::string& nam, const std::string& val) {
	macOver[QString::fromLocal8Bit(id.c_str())] << qMakePair(nam, val);
}

// what a machine keeps for itself, in nvram/<id>.*

static std::string mac_nv_path(const char* ext) {
	return conf.path.nvDir + SLASH + conf.macId + ext;
}

static std::string div_nv_path() {
	return conf.path.nvDir + SLASH + "divmmc.eeprom";
}

// true: there was a file to read
static bool mac_nv_read(const std::string& path, unsigned char* dst, int size, const char* seed) {
	FILE* file = fopen(path.c_str(), "rb");
	if (!file && seed) {			// first run of this machine: give it its own
		copyFile(seed, path.c_str());
		file = fopen(path.c_str(), "rb");
	}
	if (!file) return false;
	if (fread(dst, size, 1, file) != 1)
		xlog(XLG_CONF, XLL_WARN, "short read from %s", path.c_str());
	fclose(file);
	return true;
}

// THE BUNDLED esxDOS
//
// Every release from 0.8.5 is there, unmodified, in a folder of its own, in the
// 0.8.x shape (0.9.0's files renamed to it). Which one an EEPROM or a card holds is
// told by the bytes: the firmware's banner says the version, ESXDOS.SYS does not
// (0.9.0's starts with its version byte, 0.8.x's do not).

const char* const div_esx_releases[] = {"0.9.0", "0.8.9", "0.8.8", "0.8.7", "0.8.6", "0.8.5", NULL};

// From 0.9.0 the firmware checks the system files' version and loads them from the
// first drive that has its own; 0.8.x takes whatever the first drive has.
bool div_esx_checks_sys(const std::string& ver) {
	return QVersionNumber::fromString(QString::fromStdString(ver)) >= QVersionNumber(0, 9, 0);
}

std::string div_esx_dir(const std::string& ver) {
	return conf.path.esxDir + SLASH + ver;
}

std::string div_esx_rom(const std::string& ver) {
	std::string bin = div_esx_dir(ver) + SLASH + "ESXMMC.BIN";
	if (QFile::exists(QString::fromLocal8Bit(bin.c_str()))) return bin;
	return div_esx_dir(ver) + SLASH + "ESXMMC.ROM";		// 0.8.6 names it so
}

static QByteArray esx_file(const QString& path, int max) {
	QFile file(path);
	if (!file.open(QFile::ReadOnly)) return QByteArray();
	return file.read(max);
}

static QByteArray esx_file(const std::string& path, int max) {
	return esx_file(QString::fromLocal8Bit(path.c_str()), max);
}

std::string div_esx_release_of(const unsigned char* img) {
	QByteArray chip((const char*)img, DIV_EE_SIZE);
	for (int i = 0; div_esx_releases[i]; i++) {
		QByteArray rom = esx_file(div_esx_rom(div_esx_releases[i]), DIV_EE_SIZE);
		if (rom.size() == DIV_EE_SIZE && rom == chip) return div_esx_releases[i];
	}
	return std::string();
}

// a name in a folder, matched without regard to case when the exact one is not
// there: a card copied from a release's zip has sys/esxdos.sys, which a
// case-sensitive file system does not find as SYS/ESXDOS.SYS. Empty when there is none
static QString esx_entry(PathWays* ways, const QString& dir, const QString& name) {
	QString path = dir + "/" + name;
	if (!path_taken(path)) {
		path.clear();
		for (const QString& ent : path_names(dir)) {
			if (ent.compare(name, Qt::CaseInsensitive)) continue;
			path = dir + "/" + ent;
			break;
		}
		if (path.isEmpty()) return path;
	}
	return ways->leftOut(path) ? QString() : path;
}

std::string div_esx_card_release(const std::string& folder) {
	QString top = QString::fromLocal8Bit(folder.c_str());
	PathWays ways(top);
	QString path = esx_entry(&ways, top, "SYS");
	if (!path.isEmpty()) path = esx_entry(&ways, path, "ESXDOS.SYS");
	if (path.isEmpty()) return std::string();
	QByteArray sys = esx_file(path, 0x10000);
	if (sys.isEmpty()) return std::string();
	for (int i = 0; div_esx_releases[i]; i++) {
		std::string own = div_esx_dir(div_esx_releases[i]) + SLASH + "SYS" + SLASH + "ESXDOS.SYS";
		if (esx_file(own, 0x10000) == sys) return div_esx_releases[i];
	}
	return std::string();
}

// TS-BIOS (2024) keeps its setup in cells B0..E7: CRC16 (poly 1021, start FFFF) of B1..E5
// in E6 (low) and E7. Without it the BIOS loads its defaults and opens the setup.
#define TS_NV_FIRST	0xb0
#define TS_NV_CRC	0xe6
#define TS_NV_SIZE	(TS_NV_CRC + 2 - TS_NV_FIRST)

static bool ts_nv_crc_ok(const unsigned char* nv) {
	unsigned int crc = 0xffff;
	for (int i = TS_NV_FIRST + 1; i < TS_NV_CRC; i++) {		// FDDVirt (B0) is not in it
		crc ^= nv[i] << 8;
		for (int b = 0; b < 8; b++)
			crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
		crc &= 0xffff;
	}
	return (nv[TS_NV_CRC] == (crc & 0xff)) && (nv[TS_NV_CRC + 1] == (crc >> 8));
}

// the setup cells of the 2012 TS-BIOS (B0..BA) as the bundled seed had them: 128 menu
static bool ts_nv_old_seed(const unsigned char* nv) {
	for (int i = TS_NV_FIRST; i <= 0xba; i++) {
		int def = ((i == 0xb5) || (i == 0xb7)) ? 2 : 0;
		if (nv[i] != def) return false;
	}
	return true;
}

// the BIOS in ROM bank 0 keeps that layout: its setup has the CPU cache item (the 2012 one
// had the AY clock there and no CRC)
static bool ts_bios_has_crc(const unsigned char* rom) {
	return QByteArray::fromRawData((const char*)rom, MEM_16K).contains("CPU Cache:");
}

static void xm_load_nvram() {
	std::string seed = std::string(":/res/nvram/") + conf.macId + ".cmos";
	QByteArray seedImg = esx_file(seed, 256);
	bool have = !seedImg.isEmpty();
	cmos_clear(&conf.zx->cmos);		// not the last machine's cells
	bool file = mac_nv_read(mac_nv_path(".cmos"), conf.zx->cmos.data, 256, NULL);
	if (!file && have) memcpy(conf.zx->cmos.data, seedImg.constData(), seedImg.size());
	// the ZX Evo's clock took 7 address bits until 2026.6, so a file from then keeps
	// cells 80..EF in 00..6F and nothing above
	int id = conf.zx->hw->id;
	if (file && ((id == HW_PENTEVO) || (id == HW_TSLAB))) {
		unsigned char* nv = conf.zx->cmos.data;
		int i = 0x80;
		while ((i < 0x100) && !nv[i]) i++;
		if (i == 0x100) memcpy(nv + 0x80, nv, 0x80);
	}
	// a file the 2012 TS-BIOS left with its setup untouched takes the 2024 seed's setup
	// cells, so the machine boots as before instead of opening the new setup once; not
	// under a BIOS of the old layout (the user's own ROM), which reads them otherwise
	unsigned char* nv = conf.zx->cmos.data;
	if ((id == HW_TSLAB) && have && ts_bios_has_crc(conf.zx->mem->romData) && !ts_nv_crc_ok(nv) && ts_nv_old_seed(nv)) {
		if ((seedImg.size() == 256) && ts_nv_crc_ok((const unsigned char*)seedImg.constData()))
			memcpy(nv + TS_NV_FIRST, seedImg.constData() + TS_NV_FIRST, TS_NV_SIZE);
	}
	memset(conf.zx->ide->smuc.nv->mem, 0x00, NV_SIZE);	// nor the last machine's SMUC
	mac_nv_read(mac_nv_path(".nvram"), conf.zx->ide->smuc.nv->mem, NV_SIZE, NULL);
	// the Next's clock: what it was set to and its RAM; without a file it keeps the host's time
	ds_init(conf.zx->rtc);
	if (id == HW_ZXNEXT) {
		unsigned char nv[DS_NV_SIZE];
		memset(nv, 0x00, DS_NV_SIZE);
		mac_nv_read(mac_nv_path(".rtc"), nv, DS_NV_SIZE, NULL);
		ds_nv_set(conf.zx->rtc, nv);
	}
	// a divMMC's EEPROM keeps what was written to it. One board goes from machine to
	// machine, so its file is not any one machine's. It comes with the bundled
	// esxDOS in it, copied once: a later bundle must not change the firmware under
	// a card whose system files are this one's.
	memset(conf.zx->div->data, 0xff, DIV_EE_SIZE);
	std::string esx = div_esx_rom(div_esx_releases[0]);
	mac_nv_read(div_nv_path(), conf.zx->div->data, DIV_EE_SIZE, esx.c_str());
	conf.zx->div->eeDirty = 0;
	div_map(conf.zx->div);
}

// netplay: the running machine's NVRAM came from a host (its CMOS in the STATE's snapshot, the
// RTC and EEPROM its game wrote) - none of it goes into this side's files, until a switch
static bool macNvHost = false;

void xm_nv_hold() {
	macNvHost = true;
}

void xm_save_cmos() {
	if (conf.macId.empty() || macNvHost) return;
	conf_put(mac_nv_path(".cmos"), conf.zx->cmos.data, 256);
}

void xm_save_smuc() {
	if (conf.macId.empty() || macNvHost) return;
	conf_put(mac_nv_path(".nvram"), conf.zx->ide->smuc.nv->mem, NV_SIZE);
}

void xm_save_nvram() {
	if (conf.macId.empty() || macNvHost) return;
	if (comp_has_cmos(conf.zx)) xm_save_cmos();		// with the clock out its file stays
	if (ide_is_smuc(conf.zx->ide->cfg)) xm_save_smuc();	// kept while the board has it out
	if (conf.zx->hw && (conf.zx->hw->id == HW_ZXNEXT)) {
		unsigned char nv[DS_NV_SIZE];
		ds_nv_get(conf.zx->rtc, nv);
		conf_put(mac_nv_path(".rtc"), nv, DS_NV_SIZE);
	}
	if (conf.zx->div->eeDirty) {		// loaded in Options with the board off, too
		if (conf_put(div_nv_path(), conf.zx->div->data, DIV_EE_SIZE)) conf.zx->div->eeDirty = 0;
	}
}

// romset

// a rom the user picked can be anywhere; the ones a machine names are
// relative to the rom directory. Names and the path are UTF-8.

std::string xm_rom_path(const std::string& name) {
	if (name.empty()) return name;
	if (QDir::isAbsolutePath(QString::fromUtf8(name.c_str()))) return name;
	return std::string(QString::fromLocal8Bit(conf.path.romDir.c_str()).toUtf8().data()) + SLASH + name;
}

static FILE* rom_open(const std::string& path) {
#ifdef _WIN32
	return _wfopen(QString::fromUtf8(path.c_str()).toStdWString().c_str(), L"rb");
#else
	return fopen(QFile::encodeName(QString::fromUtf8(path.c_str())).constData(), "rb");
#endif
}

// the files the last load could not open, as "ROM 0: path" - said to the user
// once the event loop has them, so never under the emulation lock

static QStringList romMissing;

static void mac_rom_missing(const QString& slot, const std::string& path) {
	romMissing << QString("%0: %1").arg(slot, QDir::toNativeSeparators(QString::fromUtf8(path.c_str())));
}

static void mac_rom_warn() {
	if (romMissing.isEmpty()) return;
	QString msg = "These ROM files could not be read. The machine runs without them:";
	foreach(QString ln, romMissing) msg += "\n" + ln;
	romMissing.clear();
	shitHappens(msg.toUtf8().constData());
}

// A card's ROM image into buf, #FF where the file does not reach; the path of a
// file that is not there, empty when it was read or none was named. got: the bytes read
static std::string mac_read_card_rom(const std::string& name, unsigned char* buf, size_t size, size_t* got = NULL) {
	memset(buf, 0xff, size);
	if (got) *got = 0;
	if (name.empty()) return std::string();
	std::string fpath = xm_rom_path(name);
	FILE* file = rom_open(fpath);
	if (!file) {
		xlog(XLG_CONF, XLL_ERROR, "can't load ROM file '%s'", fpath.c_str());
		return fpath;
	}
	size_t n = fread(buf, 1, size, file);
	if (n < size)
		xlog(XLG_CONF, XLL_WARN, "short read from '%s'", fpath.c_str());
	if (got) *got = n;
	fclose(file);
	return std::string();
}

// the ROM files the machine was loaded from, by slot ("rom0", "gs", "font"): netplay hashes them
typedef struct {
	std::string name;
	int foff;		// bytes
	int len;
	unsigned long long hash;
} macRomPiece;

static QMap<QString, macRomPiece> romPieces;
static macRomPiece romImage;		// the whole ROM space the pieces made, as loaded

static unsigned long long rom_hash(const void* data, size_t n) {
	return x_mix64(0xcbf29ce484222325ULL, data, n);
}

// a ROM piece's slot by where it sits, in KB: "rom<bank>", or "rom<bank>.<KB into it>"
// for one that starts inside a bank (a set of 8K pieces)
static QString rom_slot_key(int roffset) {
	return (roffset % 16) ? QString("rom%1.%2").arg(roffset / 16).arg(roffset % 16) : QString("rom%1").arg(roffset / 16);
}

// the offset in KB of a "rom..." slot, -1 if it names none
static int rom_slot_offset(const QString& slot) {
	static const QRegularExpression re("^rom(\\d{1,2})(?:\\.(\\d{1,2}))?$");
	const QRegularExpressionMatch m = re.match(slot);
	if (!m.hasMatch()) return -1;
	const int bank = m.captured(1).toInt(), sub = m.captured(2).isEmpty() ? 0 : m.captured(2).toInt();
	if ((bank >= MEM_512K / MEM_16K) || (sub >= 16)) return -1;
	return bank * 16 + sub;
}

static void rom_piece(const QString& slot, const std::string& name, int foff, const void* data, int len) {
	macRomPiece pc;
	pc.name = name;
	pc.foff = foff;
	pc.len = len;
	pc.hash = rom_hash(data, len);
	romPieces.insert(slot, pc);
}

// the NeoGS flash that could not be read: told while the card is a NeoGS, as
// nothing else reads it - and by every ROM load too, which starts the list afresh
static std::string ngsMissing;

static void mac_tell_ngs(Computer* comp) {
	if (!ngsMissing.empty() && comp->gs->enable && (comp->gs->model == GS_NEOGS))
		mac_rom_missing("NeoGS", ngsMissing);
}

// the file the NeoGS image was read from: it is read when a NeoGS needs it
static std::string ngsLoaded;
static bool ngsRead = false;

void xm_set_ngs_rom(const std::string& name) {
	if (!conf.zx) return;
	emu_lock();
	conf.ngsFile = name;
	ngsLoaded = name;
	ngsRead = true;
	ngsMissing = mac_read_card_rom(name, conf.zx->gs->romNGS, NGS_ROM_SIZE);
	// a NeoGS starts on the new flash as it would after the power, else its CPU
	// goes on in RAM with the firmware the old one put there
	if (conf.zx->gs->model == GS_NEOGS) gs_set_model(conf.zx->gs, GS_NEOGS);
	else gs_rom_refresh(conf.zx->gs);
	mac_tell_ngs(conf.zx);
	emu_unlock();
	if (!romMissing.isEmpty())
		QTimer::singleShot(0, QCoreApplication::instance(), mac_rom_warn);
}

void xm_set_gs(Computer* comp, int card) {
	GSound* gs = comp->gs;
	gs->enable = (card != MAC_GS_NONE) ? 1 : 0;
	if (card == MAC_GS_NONE) return;		// the model stays for when it is back
	int model = (card == MAC_GS_NEOGS) ? GS_NEOGS : GS_ORIGINAL;
	if (model != gs->model) gs_set_model(gs, model);
	if ((model == GS_NEOGS) && (!ngsRead || (ngsLoaded != conf.ngsFile)))
		xm_set_ngs_rom(conf.ngsFile);
}

int xm_gs_of(Computer* comp) {
	if (!comp->gs->enable) return MAC_GS_NONE;
	return (comp->gs->model == GS_NEOGS) ? MAC_GS_NEOGS : MAC_GS_ORIGINAL;
}

// the text mode font as the power leaves it (see xm_set_roms); a missing file is
// told to the user at the machine's setup, not again at every Hard Reset
static void mac_load_font(Computer* comp, const std::string& fntf, bool tell) {
	romPieces.remove("font");
	if (fntf.empty()) {
		vid_fnt_del(comp->vid);
		return;
	}
	std::string fpath = xm_rom_path(fntf);
	FILE* file = rom_open(fpath);
	if (file) {			// vid_fnt_load, by the UTF-8 name
		fseek(file, 0, SEEK_END);
		long size = ftell(file);
		fseek(file, 0, SEEK_SET);
		unsigned char* data = (size > 0) ? (unsigned char*)realloc(comp->vid->font.data, size) : NULL;
		if (data) {		// else the font stays as it was
			comp->vid->font.data = data;
			comp->vid->font.size = (int)fread(data, 1, size, file);
			rom_piece("font", fntf, 0, data, comp->vid->font.size);
		}
		fclose(file);
	} else {
		xlog(XLG_CONF, XLL_ERROR, "can't load font '%s'", fpath.c_str());
		if (tell) mac_rom_missing("Font", fpath);
	}
}

static void mac_load_rom(Computer* comp, const QList<xRomFile>& roms, const std::string& gsf, const std::string& fntf, bool withfnt) {
	std::string fpath;
	int romsz = MEM_256;
	int fsze;
	FILE* file;
	memset(comp->mem->romData, 0xff, MEM_512K);
	comp->romCustom = 0;
	romMissing.clear();
	for (QMutableMapIterator<QString, macRomPiece> it(romPieces); it.hasNext();)
		if (it.next().key() != "font") it.remove();		// the font is loaded apart
	foreach(xRomFile xrf, roms) {
		int foff = xrf.foffset * 1024;
		int roff = xrf.roffset * 1024;
		fpath = xm_rom_path(xrf.name);
		file = rom_open(fpath);
		if (!file) {
			xlog(XLG_CONF, XLL_ERROR, "can't load ROM file '%s'", fpath.c_str());
			mac_rom_missing(QString("ROM %0").arg(xrf.roffset / 16), fpath);
			continue;
		}
		if (xrf.fsize <= 0) {			// no size given: as far as the file reaches
			fseek(file, 0, SEEK_END);
			fsze = ftell(file);
			rewind(file);
		} else {
			fsze = xrf.fsize * 1024;
		}
		if (roff + fsze > romsz) {
			romsz = toPower(toLimits(roff + fsze, MEM_256, MEM_512K));
		}
		if (roff + fsze > romsz)
			fsze = romsz - roff;
		if ((foff >= 0) && (roff >= 0) && (roff < MEM_512K) && (fsze > 0)) {
			fseek(file, foff, SEEK_SET);
			if (fread(comp->mem->romData + roff, fsze, 1, file) != 1)
				xlog(XLG_CONF, XLL_WARN, "short read from '%s'", fpath.c_str());
			else
				rom_piece(rom_slot_key(xrf.roffset), xrf.name, foff, comp->mem->romData + roff, fsze);
		}
		fclose(file);
	}
	// a machine whose roms are all missing still needs a rom space to page
	if (romsz < MEM_16K) romsz = MEM_16K;
	memSetSize(comp->mem, -1, romsz);
	romImage.len = romsz;
	romImage.hash = rom_hash(comp->mem->romData, romsz);
	comp_heat_sync(comp);
	size_t gsGot = 0;
	fpath = mac_read_card_rom(gsf, comp->gs->romGS, GS_ROM_SIZE, &gsGot);
	if (!fpath.empty()) mac_rom_missing("General Sound", fpath);
	if (gsGot) rom_piece("gs", gsf, 0, comp->gs->romGS, (int)gsGot);
	gs_rom_refresh(comp->gs);		// the NeoGS image stays as xm_set_ngs_rom read it
	mac_tell_ngs(comp);
	if (withfnt)				// else leave the font the machine put there
		mac_load_font(comp, fntf, true);
}

// one bank of a set, by the same rule the definitions use: no name empties it

void xm_rom_set_file(xRomset& rs, int bank, const std::string& name) {
	mac_rom_put(rs.roms, name, 0, 0, bank);		// a file name, not file:offset:size
}

// how far a rom file reaches, in 16K banks

static int rom_file_banks(const xRomFile& rf) {
	int size = rf.fsize * 1024;
	if (size <= 0) {
		QFileInfo inf(QString::fromUtf8(xm_rom_path(rf.name).c_str()));
		size = inf.size() - rf.foffset * 1024;
	}
	return (size + MEM_16K - 1) / MEM_16K;
}

// a bank with no file of its own may still be covered by a big one in a bank
// before it: for each bank, the slot it comes from, or -1

QVector<int> xm_rom_cover(const xRomset& rs, int banks) {
	QVector<int> res(banks, -1);
	foreach(xRomFile rf, rs.roms) {
		int first = rf.roffset / 16;
		int last = first + rom_file_banks(rf);
		for (int i = first + 1; (i < last) && (i < banks); i++) {
			if (res[i] < 0) res[i] = first;
		}
	}
	return res;
}

// Where a reset can take the running machine: the core says which bank each
// target lands in, and the target is there when that bank holds something.
// TR-DOS is no target without the Beta Disk that pages it in.

QList<int> xm_reset_targets() {
	QList<int> res;
	const xMachine* mac = xm_find(conf.macId);
	if (!mac || !conf.zx) return res;
	int hw = conf.zx->hw->id;
	QVector<int> cover = xm_rom_cover(conf.roms, mac->romBanks);
	for (int i = 0; i < mac->romBanks; i++) {
		xRomRole role = hw_rom_role_ram(hw, conf.zx->mem->ramSize, i);
		if (role.res < 0) continue;
		bool own = false;
		foreach(xRomFile rf, conf.roms.roms) {
			if (rf.roffset / 16 == i) own = true;
		}
		if (!own && (cover[i] < 0)) continue;
		if ((role.res == RES_DOS) && (conf.zx->dif->type != DIF_BDI)) continue;
		res.append(role.res);
	}
	return res;
}

QString xm_reset_name(int res) {
	int bank = conf.zx ? hw_reset_bank_ram(conf.zx->hw->id, conf.zx->mem->ramSize, res) : -1;
	const char* nam = (bank < 0) ? NULL : hw_rom_role(conf.zx->hw->id, bank).name;
	return nam ? QString(nam) : QString();
}

// what conf.roms says, into the machine
//
// The text mode font is not rom: it is ram the machine fills itself - ZX Evo
// through b2 of #BF, and its service rom does so at every reset - and the file
// is only what that ram holds at power on. So it is loaded when the machine is
// set up, and when the user picks a different file, but not on an Apply that
// left it alone, which would otherwise wipe the font under a running program.

void xm_set_roms(const xRomset& rs, bool poweron) {
	if (!conf.zx) return;
	emu_lock();				// rom data is rewritten under the running machine
	bool withfnt = poweron || (rs.fntFile != conf.roms.fntFile);
	conf.roms = rs;
	Computer* comp = conf.zx;
	mac_load_rom(comp, rs.roms, rs.gsFile, rs.fntFile, withfnt);
	labels_rom_scan(comp);
	emu_unlock();
	if (!romMissing.isEmpty())
		QTimer::singleShot(0, QCoreApplication::instance(), mac_rom_warn);
}

// What differs from the machine as it ships, as the lines of its file. The key
// is the flat name the vocabulary tables use; mac_line_of_key puts it in its
// section.

static void mac_put(QList<xMacLine>& out, const char* nam, const std::string& val, const std::string& def) {
	if (val != def) out << mac_line_of_key(nam, val);
}

static void mac_put(QList<xMacLine>& out, const char* nam, int val, int def) {
	if (val != def) out << mac_line_of_key(nam, std::string(QString::number(val).toLatin1().data()));
}

static void mac_put(QList<xMacLine>& out, const char* nam, double val, double def) {
	if (fabs(val - def) > 1e-6)
		out << mac_line_of_key(nam, std::string(QString::number(val, 'g', 8).toLatin1().data()));
}

static void mac_put_yn(QList<xMacLine>& out, const char* nam, int val, int def) {
	if (!val != !def) out << mac_line_of_key(nam, std::string(YESNO(val)));
}

// the files that are the user's own, as keys of the machine's block

static void mac_put_roms(QList<xMacLine>& out, const xMachine* base) {
	xRomset def = base->roms;
	foreach(xRomFile rf, conf.roms.roms) {
		int i = 0;
		while ((i < def.roms.size()) && (def.roms[i].roffset != rf.roffset)) i++;
		bool same = (i < def.roms.size()) && (def.roms[i].name == rf.name)
			&& (def.roms[i].foffset == rf.foffset) && (def.roms[i].fsize == rf.fsize);
		if (same) continue;
		QString val = QString::fromUtf8(rf.name.c_str());
		// a name with a colon of its own gets both numbers, so that one ending in
		// :digits is never read back as an offset
		if (rf.foffset || rf.fsize || val.contains(':'))
			val += QString(":%1:%2").arg(rf.foffset).arg(rf.fsize);
		out << mac_line_of_key(QString("rom%1").arg(rf.roffset / 16),
			std::string(val.toUtf8().data()));
	}
	foreach(xRomFile rf, def.roms) {		// a bank the user emptied
		int i = 0;
		while ((i < conf.roms.roms.size()) && (conf.roms.roms[i].roffset != rf.roffset)) i++;
		if (i >= conf.roms.roms.size())
			out << mac_line_of_key(QString("rom%1").arg(rf.roffset / 16), std::string());
	}
	// "rom." tells these from the sound chip's own gs key
	mac_put(out, "rom.gs", conf.roms.gsFile, def.gsFile);
	mac_put(out, "rom.font", conf.roms.fntFile, def.fntFile);
}

// layout

bool xm_set_layout(std::string nm) {
	xLayout* lay = findLayout(nm);
	if (lay == NULL) return false;
	conf.layName = nm;
	conf.layGeom = lay->lay;
	comp_set_layout(conf.zx, &lay->lay);
	vid_set_border(conf.zx->vid, conf.vid.border);
	if ((conf.zx->vid->res.x > 0) && (conf.zx->vid->res.y > 0))
		vid_set_resolution(conf.zx->vid, conf.zx->vid->res.x, conf.zx->vid->res.y);
	return true;
}

// core

// Core names as they were spelled before the machine list was cleaned up. Only
// a config written by an older build carries one; a definition names the new
// name. The other half of the compatibility story, old profile name -> machine
// id, is the migration in config.cpp.

static const struct {
	const char* oldName;
	const char* newName;
} hwAliasTab[] = {
	{"ZX48K",	"ZX48"},
	{"Spectrum +2",	"Plus2A"},	// that core has always been a +2A
	{"Spectrum +3",	"Plus3"},
	{"PentEvo",	"Baseconf"},
	{"TSLab",	"TSConf"},	// TS-Labs is the group, not the machine
	{NULL, NULL}
};

// The RAM the machine file gives, which xm_save_over writes: a snapshot may run the
// machine on another size for the session (a Next's SZX of 1 MB on a 2 MB Next), and
// the boot target with it (a Robik's of the other size). -1: none set, the machine's
static int macRam = 0;
static int macRes = -1;

int xm_set_hardware(std::string nm) {
	for (int i = 0; hwAliasTab[i].oldName; i++) {
		if (nm == hwAliasTab[i].oldName) {
			nm = hwAliasTab[i].newName;
			break;
		}
	}
	int res = compSetHardware(conf.zx, nm.empty() ? NULL : nm.c_str());
	macRam = conf.zx->mem->ramSize;		// the board as it comes, until a size is set
	macRes = -1;
	return res;
}

// the machine's own settings: first its definition, then the user's own block.
// Both go through here, so what a key means is written once.

int xm_own_ram() {
	return macRam ? macRam : conf.zx->mem->ramSize;
}

int xm_own_reset() {
	return (macRes >= 0) ? macRes : conf.zx->resbank;
}

void xm_set_reset(int res) {
	conf.zx->resbank = res;
	macRes = res;
}

void xm_set_ram(int size) {
	Computer* comp = conf.zx;
	if (comp->hw && (comp->hw->id == HW_ZXNEXT))
		next_ram_size(comp, size);
	else
		memSetSize(comp->mem, size, -1);
	macRam = comp->mem->ramSize;
}

static int mac_ram_size(int kb, int mask) {
	if ((kb == 768) && (mask & MEM_768K)) return MEM_512K + MEM_256K;
	int sz = kb ? kb : 64;
	sz = toLimits(toPower(sz << 10), MEM_256, MEM_4M);
	if ((mask != 0) && (~mask & sz)) {	// the core has no such size
		sz = MEM_4M;
		while (!(mask & sz) && sz)
			sz >>= 1;
	}
	return sz;
}

// what a machine file says for a size: 48 is the 64K of a core with MEM_48K
// (64 there reads the same, rounded up like any other size)
static int mac_ram_kb(int size, int mask) {
	return ((size == MEM_64K) && (mask & MEM_48K)) ? 48 : (size >> 10);
}

static int mac_psg_count(Computer* comp) {
	if (comp->ts->chipA->type == SND_NONE) return 0;
	return (comp->ts->type == TS_ZXNEXT) ? 3 : (comp->ts->type == TS_NEDOPC) ? 2 : 1;
}

static int mac_psg_type(Computer* comp) {
	return (comp->ts->type == TS_FULLER) ? int(MAC_PSG_FULLER) : comp->ts->chipA->type;
}

// The clock is an AY's; an older file gave a YM2203 its own. No YM2203 runs
// past 4.2 MHz, so a figure that would take it there is one of those.
static double mac_psg_frq(int type, double frq) {
	int mul = chip_frq_mul(type);
	return ((mul > 1) && (frq * mul > 4.2)) ? frq / mul : frq;
}

// The Sound page's stereo separation, one for every device that has sides: the PSGs (the
// Next's too, which reads chipA's) and the General Sound
void xm_set_sep(Computer* comp) {
	int sep = toLimits(conf.snd.sep, 0, 100);
	for (int i = 0; i < 4; i++) {
		aymChip* chip = ts_chip(comp->ts, i);
		if (chip->sep == sep) continue;
		chip->sep = sep;
		comp->sndSeed = 1;		// the chips the sound thread mixes take it too
	}
	comp->gs->sep = sep;
}

// What is heard: the running machine's own picks, Global where it has none (the Next always)
void xm_snd_apply() {
	EmuLock lock;
	Computer* comp = conf.zx;
	if (!comp) return;
	xSndPicks own = conf.snd.own;
	if (comp->hw->id == HW_ZXNEXT) own.lay = own.board = SND_GLOBAL;
	conf.snd.vol.psgLay = (own.lay != SND_GLOBAL) ? own.lay : conf.snd.all.lay;
	conf.snd.vol.board = (own.board != SND_GLOBAL) ? own.board : conf.snd.all.board;
	xm_set_sep(comp);
}

static void mac_set_psg(Computer* comp, int count, int type, double frq, int stereo) {
	aymChip* psg[3] = {comp->ts->chipA, comp->ts->chipB, comp->ts->chipC};
	bool box = false;
	if (type == MAC_PSG_FULLER) {		// a machine that cannot take it has a plain AY
		type = SND_AY;
		box = (count > 0) && hw_takes_fuller_box(comp->hw);
		if (box) count = 1;
	}
	for (int i = 0; i < 3; i++) {
		psg[i]->stereo = stereo;
		chip_set_type(psg[i], (i < count) ? type : SND_NONE);
	}
	comp->ts->type = box ? TS_FULLER : (count > 2) ? TS_ZXNEXT : (count > 1) ? TS_NEDOPC : TS_NONE;
	ts_set_frq(comp->ts, mac_psg_frq(type, frq), comp->cpuFrq);	// 0: Auto
	comp->sndSeed = 1;		// the chips the sound thread mixes take it too
}

static void mac_set_cpu(Computer* comp, const std::string& val) {
	// NAME@LIBRARY from a file written while cores could come from a library: the name alone
	cpu_set_type(comp->cpu, splitline(val, '@').first.c_str());
}

// What the memory holds when the machine is switched on. Real ram comes up with
// a pattern in it and software sees it: on a ZX Evo the service rom's screen
// comes up striped, and switching video modes leaves specks of the old contents
// behind. `ram.cold` is that pattern, hex bytes repeated over the whole of ram;
// a machine with no key (no pattern measured yet) comes up zeroed. Either way
// nothing of what ran before is left. Written when the machine is set up and at
// a Hard Reset, not on reset - a reset does not clear the ram of real hardware
// either.
//
// Groups are separated by spaces and a group may carry `*N` to repeat it, since
// these patterns are runs of one byte - `ff*8 00*8` is eight ff then eight 00.
// `ram.noise` is how many bytes in a thousand come up wrong in that pattern:
// what a board shows depends on its own ram, so it is a number per machine.
static void mac_cold_ram(Computer* comp, const std::string& pat, int noise) {
	// no more than the RAM there is: past it nothing is read
	const int most = (int)sizeof(comp->mem->ramData);
	QByteArray bytes;
	foreach(QString grp, QString::fromLatin1(pat.c_str()).split(' ', X_SkipEmptyParts)) {
		int rep = 1;
		int pos = grp.indexOf('*');
		if (pos >= 0) {
			rep = grp.mid(pos + 1).toInt();
			grp = grp.left(pos);
		}
		QByteArray one = QByteArray::fromHex(grp.toLatin1());
		if (one.isEmpty() || (rep < 1)) continue;
		if (bytes.size() >= most) break;
		rep = qMin(rep, (most - bytes.size()) / one.size() + 1);
		bytes.append(one.repeated(rep));
	}
	mem_power_on(comp->mem, (const unsigned char*)bytes.constData(), bytes.size(), noise);
}

// A card into the slot: a folder is read only on a machine that has one
void xm_sd_mount(const QString& path) {
	Computer* comp = conf.zx;
	if (comp_has_sd(comp)) sdc_mount(comp->sdc, path);
	else sdc_mount_later(comp->sdc, path);
}

// A folder served as a card or a disk is read again: with the power off is when a
// card comes out, gets files copied onto it and goes back in. One named while the
// machine had no slot (a Z-Controller just put in) is read now, once.
static void mac_reread_folders(Computer* comp) {
	SDCard* cards[3] = {comp->sdc, comp->div->card[0], comp->div->card[1]};
	if ((cards[0]->vfat || sdc_unread(cards[0])) && comp_has_sd(comp)) sdc_remount(cards[0]);
	for (int i = 1; i < 3; i++) {		// a divMMC's: one kept unread is read with the board on
		if (cards[i]->vfat || (sdc_unread(cards[i]) && (comp->div->model != DIV_NONE))) sdc_remount(cards[i]);
	}
	if (comp->ide->master->vfat || ide_unread(comp->ide, IDE_MASTER))
		ide_mount_later(comp->ide, IDE_MASTER, QString::fromLocal8Bit(comp->ide->master->image));
	if (comp->ide->slave->vfat || ide_unread(comp->ide, IDE_SLAVE))
		ide_mount_later(comp->ide, IDE_SLAVE, QString::fromLocal8Bit(comp->ide->slave->image));
}

// A divMMC card from the config: a folder is read only on a machine with the board on
static void mac_div_card(Computer* comp, int i, const QString& path) {
	if (comp->div->model != DIV_NONE) sdc_mount(comp->div->card[i], path);
	else sdc_mount_later(comp->div->card[i], path);
}

// Off and on again. What a reset leaves, this clears: the RAM comes up as the
// machine's does, a divMMC's register, automapper and cards as theirs do, the
// sound card, the palettes and the rest the supply holds (comp_power_on), the
// text mode font as its file has it. What
// keeps without power - the CMOS, an EEPROM, the media - keeps; a folder is read
// again.
static int powerCount = 0;

int xm_power_count() {
	return powerCount;
}

void xm_power_cycle(bool reread) {
	const xMachine* mac = xm_find(conf.macId);
	Computer* comp = conf.zx;
	if (!mac || !comp) return;
	powerCount++;
	if (reread) mac_reread_folders(comp);
	mac_cold_ram(comp, mac->ramCold, mac->ramNoise);
	mac_load_font(comp, conf.roms.fntFile, false);
	div_power_on(comp->div);
	comp_power_on(comp);
	x_user_reset(comp, RES_DEFAULT);
	comp_power_phase(comp);
}

// a session on, held too: a hold (a pause, Options open) clears np_active() alone
static int xm_np_session() {
	return (np_active() || np_sync_on()) ? 1 : 0;
}

// The machine snows as the user set it unless the snow notice switched it off
// for the image in use. Only the user's setting is written back (mac_put_all),
// and Options shows it. In a netplay session the machine is the same on every
// side, so a switch-off leaves the snow out of this side's picture only.
static int snowUser = 0;
static int snowHeld = 0;

static int snow_wanted() {
	return snowUser && (!snowHeld || xm_np_session());
}

void xm_snow_set(Computer* comp, int on) {
	snowUser = on ? 1 : 0;
	comp_set_snow(comp, snow_wanted());
}

int xm_snow_user() {return snowUser;}
int xm_snow_held() {return snowHeld;}

void xm_snow_hold(Computer* comp, int off) {
	snowHeld = off ? 1 : 0;
	vid_snow_hide = snowHeld;
	comp_set_snow(comp, snow_wanted());
}

void xm_snow_keep(Computer* comp) {
	int on = snow_wanted();
	if (comp->flgSNOW != on) comp_set_snow(comp, on);
}

// a guest takes the host's setting with the held input (io_kbd)
void xm_ghost_set(Computer* comp, int session) {
	kbd_set_ghost(comp->keyb, (conf.kbdGhost == KBG_MACHINE) || ((conf.kbdGhost == KBG_SOLO) && !session));
}

// A guest's is the host's while it plays; the pick takes over at the session's end
void xm_ghost_pick(int v) {
	if (v == conf.kbdGhost) return;
	conf.kbdGhost = v;
	if (np_sync_guest()) return;
	np_change(NPV_MEDIA, []() {xm_ghost_set(conf.zx, xm_np_session());});
}

int xm_ghost_wiring(const std::string& id) {
	const xMachine* mac = xm_find(id);
	return mac ? mac->kbdWiring : KBD_GW_NONE;
}

// The least border the machine's own screen modes fill, and whether it holds: with
// smaller sizes allowed (View > Border) any can be picked, the user's own choice to cut them.
static int brdMinOwn = VID_BRD_NONE;
static int brdAnyUser = 0;

void xm_border_any_set(Computer* comp, int on) {
	brdAnyUser = on ? 1 : 0;
	comp->vid->brdmin = brdAnyUser ? VID_BRD_NONE : brdMinOwn;
}

int xm_border_any() {return brdAnyUser;}
int xm_border_min() {return brdMinOwn;}

static void mac_from_def(const xMachine* mac) {
	Computer* comp = conf.zx;
	xm_set_hardware(mac->hw);
	mac_set_cpu(comp, mac->cpu);
	compSetBaseFrq(comp, mac->cpufrq / 1e6);
	comp->turboCount = mac_turbo_tab(mac->turboSteps, comp->turboTab);
	comp->turboStep = 1;		// a machine comes up on its base clock...
	xspeed_set(XSPD_NORMAL);	// ...and at normal speed: neither is a setting
	xspeed_modes_off();
	xm_set_ram(mac_ram_size(mac->memory, comp->hw->mask));
	mac_cold_ram(comp, mac->ramCold, mac->ramNoise);
	xm_set_reset(mac->resbank);
	comp->flgGLUK = xm_gluk_fitted(comp, mac, mac->clock);
	comp->snapModel = mac->snapModel;
	comp->earback = mac->earback;
	comp->earRC = mac->earrc;
	comp->fbus = mac->floatbus;
	comp->flgCNTI = mac->contio;
	comp_set_cont(comp, mac->contmem);
	comp->flgEM1 = mac->scrpwait;
	comp->flgDDP = mac->ddpal;
	comp_set_cont_pattern(comp, mac->contPattern);
	comp->vid->ula->early = mac->early;
	comp->vid->ula->enabled = mac->ulaplus;
	comp->vid->brdstep = mac->brd4t ? 7 : 1;
	brdMinOwn = mac->brdmin;
	xm_border_any_set(comp, mac->brdany);
	xm_snow_set(comp, mac->snow);
	comp->flgSNOWX = mac->snowcrash;
	comp->flgSHDW = (mac->shadow == MAC_SHADOW_ROBIK);
	comp->vid->allBright = !mac->bright;
	comp->vid->cellEdge = mac->edges;
	mac_set_psg(comp, mac->psgCount, mac->psgType, mac->psgFrq, mac->psgStereo);
	xm_set_gs(comp, mac->gs);
	comp->saa->enabled = mac->saa;
	comp->beep->mic = mac->beepmic;
	comp->beepType = mac->beepType;
	bc_out(comp->beep, comp->beep->lev, comp->tape->levRec);
	comp->sdrv->type = mac->soundrive;
	difSetHW(comp->dif, mac->disk);
	difSetDrives(comp->dif, mac->drives);
	ide_set_type(comp->ide, mac->ide);
	div_set_model(comp->div, hw_takes_divmmc(comp->hw) ? mac->divmmc : DIV_NONE, mac->divmmcRam >> 3);
	comp->zc->on = (hw_takes_zc(comp->hw) && mac->zc) ? 1 : 0;
	xm_zifi_set(comp, mac->zifi);
	comp_board_storage(comp);		// a file that names both boards has the divMMC
	comp->div->eeWrite = mac->divmmcWr;
	comp->mouse->enable = mac->mouse;
	comp->mouse->hasWheel = mac->mouseWheel;
	xm_joy_set(comp, mac->joy, mac->joy2);
	comp->keyb->pcmode = mac->scantab;
	kbd_set_wiring(comp->keyb, mac->kbdWiring, mac->joyMatrix);
	xm_ghost_set(comp, xm_np_session());
	conf.layName = mac->geometry;
	conf.snd.own = mac->snd;
	ds_kinds_read(mac->drvSound, conf.snd.drive.drv);
	xm_snd_apply();
}

// the RAM size a machine comes up with, before it is loaded: the value it has
// with the user's patch in it, fitted to what the core can page. mask, when
// asked for, takes every size that core has - the sizes that one is picked
// from, so both come off the same lookup

int xm_ram_size(std::string id, int* mask) {
	if (mask) *mask = 0;
	const xMachine* mac = xm_find(id);
	if (!mac) return 0;
	HardWare* hw = findHardware(mac->hw.c_str());
	if (!hw) return 0;
	if (mask) *mask = hw->mask;
	return mac_ram_size(mac->memory, hw->mask);
}

// The ZX Spectrum Next's firmware loads its ROMs and NextZXOS boots from the SD
// card, so the Next starts only from a card with System/Next on it. One in the slot
// is used as it is. With none there, or one without it (an esxDOS card another
// machine uses), the Next's own card goes in for as long as the Next runs - the one
// made or picked in the Next SD Card window (conf.next), else a System/Next folder
// beside the program - and the user's card is kept aside, put back for the next
// machine and written to the config in its place. With neither, the window asks.
// The firmware runs before the first instruction, after this.
static std::string nextAside;		// the card the Next's own stands in for ("" none)
static int nextLock = 0;		// ...and its lock switch, which a folder card clears
static std::string nextIn;		// the Next's own card, while it is in the slot
static bool nextWants = false;		// nothing to start from: the window asks for a card

bool xm_next_own_in() {
	Computer* comp = conf.zx;
	return !nextIn.empty() && comp->sdc->image && (nextIn == comp->sdc->image);
}

// A program from elsewhere starts on a card made for it (filer.cpp load_next), whatever the
// user has in: their card is set aside as for the Next's own, and put back the same way.
static std::string launchAside;		// the card a program's card stands in for ("" none)
static int launchLock = 0;		// ...and its lock switch, which a folder card clears
static QString launchWhat;		// the program's file name

bool xm_next_launch_in() {
	return sdc_launch_in(conf.zx->sdc);
}

// A netplay guest's Next with no card, as the host's, or with the host's card held in memory:
// the user's card set aside the same way
static const char* const hostCard = "The host's SD card";	// the card in memory's label
static std::string noneAside;		// the card taken out ("" none)
static int noneLock = 0;		// ...its lock switch
static bool nextNone = false;		// ...while the slot stays empty or holds the host's card

// the slot as a session left it: empty, or the host's card in memory
static bool xm_next_none_in() {
	SDCard* sdc = conf.zx->sdc;
	return nextNone && (!sdc->image || sdc->mem);
}

// the card the user put in: the one in the slot unless a card of the Next's stands in for it
static std::string xm_next_user_card() {
	Computer* comp = conf.zx;
	if (xm_next_none_in()) return noneAside;
	if (xm_next_launch_in()) return launchAside;
	if (xm_next_own_in()) return nextAside;
	return comp->sdc->image ? comp->sdc->image : "";
}

// ...and its lock switch
int xm_next_user_lock() {
	Computer* comp = conf.zx;
	if (xm_next_none_in()) return noneLock;
	if (xm_next_launch_in()) return launchLock;
	// one switch in the config for the two: on for either is on
	if (xm_next_own_in() && !nextAside.empty()) return nextLock || comp->sdc->lock;
	npOwnConf own;		// a guest's, not the host's it has for the session
	return np_sync_own(&own) ? own.lock[0] : comp->sdc->lock;
}

void xm_next_user_lock_set(int lock) {
	SDCard* sdc = conf.zx->sdc;
	if (xm_next_none_in()) noneLock = lock;
	if (xm_next_launch_in()) launchLock = lock;
	else if (xm_next_own_in() && !nextAside.empty()) nextLock = lock;
	else if (!sdc->mem) sdcSetLock(sdc, lock);	// an empty slot too: a card put in takes it
}

bool xm_next_launch(const QString& what, const QString& base, const QString& sub, const QString& subName, const QString* only, int* entries,
		std::function<bool(vFat*)> ok, bool baseFirst) {
	Computer* comp = conf.zx;
	std::string user = xm_next_user_card();
	int lock = xm_next_user_lock();
	if (!sdc_mount_launch(comp->sdc, base, sub, subName, only, entries, ok, baseFirst)) return false;
	launchAside = user;
	launchLock = lock;
	launchWhat = what;
	nextNone = false;
	nextAside.clear();
	nextIn.clear();
	nextWants = false;		// it has a card to start from: nobody is asked for one
	return true;
}

std::string xm_next_card_kept() {
	return xm_next_user_card();
}

QString xm_next_launch_what() {
	return xm_next_launch_in() ? launchWhat : QString();
}

// the card the Next takes when the slot has none it can start from, empty if none;
// the configured one only if System/Next is still on it
static QString xm_next_own() {
	QString own = QString::fromLocal8Bit(conf.next.card.c_str());
	if (!own.isEmpty() && sn_card_ok(own)) return own;
	QString dir = QString::fromLocal8Bit(conf.path.sysnextDir.c_str());
	return QFileInfo(dir + "/machines/next").isDir() ? dir : QString();
}

// the card the user put in, the Next's own taken out again; not read: every caller puts
// another in or leaves the machine next (a big folder takes seconds)
static void xm_next_card_back() {
	if (nextNone) {
		const bool in = xm_next_none_in();
		nextNone = false;
		if (in) {
			sdc_mount_later(conf.zx->sdc, QString::fromLocal8Bit(noneAside.c_str()));
			sdcSetLock(conf.zx->sdc, noneLock);
			noneAside.clear();
			return;
		}
	}
	if (xm_next_launch_in()) {
		sdc_mount_later(conf.zx->sdc, QString::fromLocal8Bit(launchAside.c_str()));
		sdcSetLock(conf.zx->sdc, launchLock);
		launchAside.clear();
		return;
	}
	if (!xm_next_own_in()) return;
	const bool user = !nextAside.empty();
	sdc_mount_later(conf.zx->sdc, QString::fromLocal8Bit(nextAside.c_str()));
	if (user) sdcSetLock(conf.zx->sdc, nextLock);
	nextAside.clear();
	nextIn.clear();
}

// force: the Next's own card goes in whatever the slot has, as when the user has just
// made or picked it
void xm_next_card(bool force) {
	Computer* comp = conf.zx;
	nextWants = false;
	if (!comp->hw || (comp->hw->id != HW_ZXNEXT)) return;
	// a netplay guest's card is the host's, which its STATE decides: nothing to ask
	if (np_status().role == NP_ROLE_GUEST) return;
	if (force) xm_next_card_back();
	if (xm_next_own_in() || xm_next_launch_in()) return;
	if (!force && comp->sdc->image && sdc_has_file(comp->sdc, "machines/next/enNextZX.rom")) return;
	QString own = xm_next_own();
	if (own.isEmpty()) {
		// the user's card, set back above unread, stays in: read it after all
		if (sdc_unread(comp->sdc)) sdc_remount(comp->sdc);
		nextWants = true;
		return;
	}
	nextAside = comp->sdc->image ? comp->sdc->image : "";
	nextLock = comp->sdc->lock;
	if (!nextAside.empty() && !force)
		comp->msg = (char*)" no System/Next, ZX Next card put in ";
	sdc_mount(comp->sdc, own);
	nextIn = own.toLocal8Bit().constData();
}

// A card a snapshot of the Next names goes in as opening it would: the Next's own card as
// its own (the user's set aside), any other into the slot. Nothing is restarted: the
// snapshot is the machine's state, read from that card.
void xm_next_put_card(const QString& path) {
	Computer* comp = conf.zx;
	if (!comp->hw || (comp->hw->id != HW_ZXNEXT)) return;
	QString own = xm_next_own();
	if (!own.isEmpty() && (QFileInfo(own).canonicalFilePath() == QFileInfo(path).canonicalFilePath())) {
		xm_next_card(true);
		return;
	}
	xm_next_card_back();
	sdc_mount(comp->sdc, path);
}

// the program's card taken out: the user's card in again, read now, and the Next's own in
// its place if the Next cannot start from it
void xm_next_launch_end() {
	if (!xm_next_launch_in()) return;
	xlog(XLG_FILE, XLL_INFO, "next: the card for %s out, %s in again", launchWhat.toUtf8().constData(),
		launchAside.empty() ? "no card" : launchAside.c_str());
	xm_next_card_back();
	if (sdc_unread(conf.zx->sdc)) sdc_remount(conf.zx->sdc);
	xm_next_card();
}

void xm_next_card_none() {
	Computer* comp = conf.zx;
	if (!comp->hw || (comp->hw->id != HW_ZXNEXT) || !comp->sdc->image) return;
	std::string user = xm_next_user_card();
	int lock = xm_next_user_lock();
	sdc_mount(comp->sdc, QString());
	noneLock = lock;
	launchAside.clear();
	nextAside.clear();
	nextIn.clear();
	noneAside = user;
	nextNone = true;
}

void xm_next_card_session(sdcMem* mem, unsigned int sectors) {
	Computer* comp = conf.zx;
	if (!comp->hw || (comp->hw->id != HW_ZXNEXT)) {
		sdc_mem_free(mem);
		return;
	}
	if (!xm_next_none_in()) {
		std::string user = xm_next_user_card();
		int lock = xm_next_user_lock();
		sdc_mount(comp->sdc, QString());
		noneLock = lock;
		launchAside.clear();
		nextAside.clear();
		nextIn.clear();
		noneAside = user;
		nextNone = true;
	}
	sdcSetMemory(comp->sdc, hostCard, mem, sectors);
}

bool xm_next_wants_card() {
	bool want = nextWants;
	nextWants = false;
	return want;
}

static void mac_switch(const std::string& id, const xMachine* mac);

bool xm_set(std::string id) {
	// before anything: what the user has done to the machine that is running
	// goes into its own file, so coming back finds it there
	xm_save_over();
	const bool was = macBorrow;
	macBorrow = false;			// any switch ends a borrowed machine, to the same id too
	const xMachine* mac = xm_find(id);
	if (!mac) {
		macBorrow = was;
		xlog(XLG_CONF, XLL_ERROR, "no such machine: %s", id.c_str());
		return false;
	}
	mac_switch(id, mac);
	return true;
}

// NETPLAY: THE MACHINE AS TEXT (docs/netplay-protocol.md, "The machine")

#define SIG_CUSTOM	"\nrom.custom="		// a ROM a snapshot put in: the host's STATE brings it
#define SIG_LINES	1024			// a signature's lines at most, its ROMs' aside
#define SIG_ROMS	(MEM_512K / MEM_8K + 2)	// the banks of 512K in 8K pieces and the two cards

static bool mac_sig_line(const xMacLine& ln) {
	if (ln.sect == "rom") return ln.name == "banks";		// the files go by their hashes
	if ((ln.sect == "sound") && ((ln.name == "psg.layout") || (ln.name == "board.filter"))) return false;
	if ((ln.sect == "video") && (ln.name == "border.any")) return false;
	if ((ln.sect == "storage") && (ln.name == "drive.sound")) return false;
	return true;
}

static std::string rom_hex(unsigned long long v) {
	char s[24];
	snprintf(s, sizeof(s), "%016llx", v);
	return s;
}

// a file's name and no more (no folder, device or control character): a peer's id and name
bool xm_plain_name(const std::string& name) {
	if (name.empty() || (name.size() > 64) || (name == ".") || (name == "..")) return false;
	for (char c : name)
		if (((unsigned char)c < 32) || strchr("/\\:<>\"|?*", c)) return false;
	return !arc_device_name(QString::fromLocal8Bit(name.c_str()));
}

// where a guest looks for the host's ROMs first: each slot's offset in bytes and the file's
// own name, not its path (the host's folders are none of the guest's business)
std::string xm_rom_hints() {
	emu_lock();		// a Hard Reset reads the font again on the emulation's thread
	std::string res;
	for (auto it = romPieces.constBegin(); it != romPieces.constEnd(); ++it) {
		std::string name = it.value().name;
		const size_t cut = name.find_last_of("/\\:");
		if (cut != std::string::npos) name = name.substr(cut + 1);
		res += it.key().toStdString() + "=" + std::to_string(it.value().foff) + ":" + name + "\n";
	}
	emu_unlock();
	return res;
}

// a signature's id and its lines by key; false past the bounds
typedef std::map<std::string, std::string> sigKeys;

static bool sig_read(const std::string& sig, std::string* id, sigKeys* keys) {
	if (sig.size() > XM_SIG_MAX) return false;
	size_t at = sig.find('\n');
	*id = sig.substr(0, at);
	while (at != std::string::npos) {
		const size_t next = sig.find('\n', at + 1);
		const std::string ln = sig.substr(at + 1, (next == std::string::npos) ? std::string::npos : next - at - 1);
		at = next;
		const size_t eq = ln.find('=');
		if (eq != std::string::npos) (*keys)[ln.substr(0, eq)] = ln.substr(eq + 1);
		if (keys->size() > SIG_LINES + SIG_ROMS) return false;
	}
	return true;
}

// a signature without its custom ROM's line
static std::string sig_no_custom(const std::string& sig) {
	const size_t at = sig.find(SIG_CUSTOM);
	if (at == std::string::npos) return sig;
	const size_t end = sig.find('\n', at + 1);
	return sig.substr(0, at) + ((end == std::string::npos) ? std::string() : sig.substr(end));
}

// the host's snapshot ROM comes with its STATE: left out of both (one of the guest's alone is not)
static void sig_cut_custom(std::string& host, std::string& guest) {
	if (host.find(SIG_CUSTOM) == std::string::npos) return;
	host = sig_no_custom(host);
	guest = sig_no_custom(guest);
}

bool xm_sig_same(std::string host, std::string guest) {
	sig_cut_custom(host, guest);
	return host == guest;
}

static std::string rom_slot_words(const std::string& slot) {
	if (slot == "gs") return "the General Sound ROM";
	if (slot == "font") return "the font";
	if (slot == "custom") return "the ROM from a snapshot";
	if (slot == "image") return "the whole ROM";
	const int at = rom_slot_offset(QString::fromStdString(slot));
	if (at < 0) return slot;
	return "ROM " + std::to_string(at / 16) + ((at % 16) ? " +" + std::to_string(at % 16) + "K" : std::string());
}

// a peer's value in words: cut short
static std::string sig_val_words(const std::string& v) {
	return (v.size() > 40) ? v.substr(0, 40) + "..." : v;
}

// what differs between the host's machine and a guest's, in words for the guest: the
// first three things, the host's value and the guest's
std::string xm_sig_differs(std::string host, std::string guest) {
	sig_cut_custom(host, guest);
	std::string ida, idb;
	sigKeys a, b;
	if (!sig_read(host, &ida, &a) || !sig_read(guest, &idb, &b)) return "a machine too big to compare";
	if (ida != idb)		// another machine: its lines all differ
		return "the machine is " + sig_val_words(ida) + " (yours " + sig_val_words(idb) + ")";
	std::vector<std::string> said;
	for (auto ia = a.cbegin(), ib = b.cbegin(); (ia != a.cend()) || (ib != b.cend());) {
		// the keys of both, in order: one side's alone has none on the other
		const bool ha = (ia != a.cend()) && ((ib == b.cend()) || (ia->first <= ib->first));
		const bool hb = (ib != b.cend()) && ((ia == a.cend()) || (ib->first <= ia->first));
		const std::string& k = ha ? ia->first : ib->first;
		const std::string va = ha ? ia->second : std::string(), vb = hb ? ib->second : std::string();
		if (ha) ++ia;
		if (hb) ++ib;
		if (ha && hb && (va == vb)) continue;
		if ((k.compare(0, 4, "rom.") == 0) && (k != "rom.banks"))
			said.push_back(rom_slot_words(k.substr(4)) + (ha ? (hb ? " has other bytes" : " is missing here") : " is not on the host"));
		else
			said.push_back(sig_val_words(k.substr(k.find('.') + 1)) + " " + (ha ? sig_val_words(va) : "unset")
				+ " (yours " + (hb ? sig_val_words(vb) : "unset") + ")");
	}
	std::string res;
	for (size_t i = 0; (i < said.size()) && (i < 3); i++) res += (i ? ", " : "") + said[i];
	if (said.size() > 3) res += " and " + std::to_string(said.size() - 3) + " more";
	return res;
}

// a borrow's search of the ROM folder: only files its own listing gives are opened
#define ROM_FIND_FILES	4096
#define ROM_FIND_SIZE	(4 << 20)		// a file larger is no ROM
#define ROM_FIND_TOTAL	(64 << 20)		// read in all, at most: a folder of anything is not read whole

// a piece in a file: at its start (a card's), the whole file (the font, no whole KB), any 16K step
enum {ROM_AT_START = 0, ROM_WHOLE, ROM_ANY};

struct romWant {
	QString slot;
	macRomPiece pc;		// its hash and length
	int mode;
	QString hintName;	// the host's file's name
	qint64 hintOff;		// ...and where in it, bytes
	QString rel;		// found: the file, under the ROM folder
	qint64 off;		// ...and where in it, -1 not found
};

// each piece's file, the host's names first, every file read once; false if a piece is in none
static bool rom_find(const QString& dir, std::vector<romWant>& want) {
	struct romFile {QString path, name; qint64 size;};
	std::vector<romFile> files;
	QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext() && (files.size() < ROM_FIND_FILES)) {
		it.next();
		const QFileInfo fi = it.fileInfo();
		if ((fi.size() > 0) && (fi.size() <= ROM_FIND_SIZE)) files.push_back({fi.filePath(), fi.fileName(), fi.size()});
	}
	auto hinted = [&want](const romFile& f) {
		for (const romWant& w : want) if (f.name.compare(w.hintName, Qt::CaseInsensitive) == 0) return true;
		return false;
	};
	std::stable_partition(files.begin(), files.end(), hinted);
	auto fits = [](const romWant& w, qint64 size) {
		return (w.off < 0) && (size >= w.pc.len) && ((w.mode != ROM_WHOLE) || (size == w.pc.len));
	};
	size_t left = want.size();
	qint64 read = 0;
	for (const romFile& f : files) {
		if (!left) break;
		bool any = false;
		for (const romWant& w : want) any = any || fits(w, f.size);
		if (!any || (read + f.size > ROM_FIND_TOTAL)) continue;
		read += f.size;
		QFile file(f.path);
		if (!file.open(QFile::ReadOnly)) continue;
		const QByteArray d = file.readAll();
		// each length once: its hashes at the start and every 16K step, the first offset kept
		QHash<int, QHash<unsigned long long, qint64>> at;
		for (romWant& w : want) {
			if (!fits(w, d.size())) continue;
			const qint64 len = w.pc.len;
			if ((w.mode == ROM_ANY) && (w.hintOff > 0) && !(w.hintOff & 0x3ff) && (w.hintOff + len <= d.size())
					&& (f.name.compare(w.hintName, Qt::CaseInsensitive) == 0)
					&& (rom_hash(d.constData() + w.hintOff, len) == w.pc.hash)) {
				w.off = w.hintOff;
			} else {
				if (!at.contains(w.pc.len)) {
					QHash<unsigned long long, qint64>& h = at[w.pc.len];
					for (qint64 o = 0; o + len <= d.size(); o += MEM_16K) {
						const unsigned long long sum = rom_hash(d.constData() + o, len);
						if (!h.contains(sum)) h.insert(sum, o);
					}
				}
				const qint64 o = at[w.pc.len].value(w.pc.hash, -1);
				if ((o == 0) || ((o > 0) && (w.mode == ROM_ANY))) w.off = o;
			}
			if (w.off < 0) continue;
			w.rel = QDir(dir).relativeFilePath(f.path);
			left--;
		}
	}
	return !left;
}

// the host's machine from its signature: its lines over the defaults, its ROMs by their bytes
static xMachine macBorrowNext;
static QList<xMacLine> macBorrowNextLines;
static bool macBorrowReady = false;

bool xm_borrow_find(const std::string& sig, const std::string& hints, std::string* why) {
	macBorrowReady = false;
	auto broken = [why]() {
		if (why) *why = "the host sent a broken machine";
		return false;
	};
	if (sig.size() > XM_SIG_MAX) return broken();
	const size_t eol = sig.find('\n');
	const std::string id = sig.substr(0, eol);
	if (!xm_plain_name(id)) {
		if (why) *why = "the host's machine has no valid name";
		return false;
	}
	QList<xMacLine> lines;
	std::vector<romWant> want;
	// split as bytes: a value is the host's file's, in whatever encoding it has
	for (size_t at = eol; at != std::string::npos;) {
		const size_t next = sig.find('\n', at + 1);
		const std::string ln = sig.substr(at + 1, (next == std::string::npos) ? std::string::npos : next - at - 1);
		at = next;
		const size_t dot = ln.find('.');
		const size_t eq = ln.find('=');
		if ((dot == std::string::npos) || (dot < 1) || (eq == std::string::npos) || (eq < dot) || (lines.size() > SIG_LINES)) return broken();
		const std::string sect = ln.substr(0, dot), key = ln.substr(dot + 1, eq - dot - 1), val = ln.substr(eq + 1);
		if ((sect != "rom") || (key == "banks")) {
			lines << mac_line(sect.c_str(), key.c_str(), val);
			continue;
		}
		// the snapshot's ROM comes with the STATE; the whole is compared, not looked for
		if ((key == "custom") || (key == "image")) continue;
		// a ROM of a bank (or inside one), the General Sound's or the font: none other
		const QString slot = QString::fromStdString(key);
		if (((slot != "gs") && (slot != "font") && (rom_slot_offset(slot) < 0)) || (want.size() >= SIG_ROMS)) return broken();
		char* end = nullptr;
		const unsigned long long hash = strtoull(val.c_str(), &end, 16);
		if ((end == val.c_str()) || (*end != ':')) return broken();
		const char* lenAt = end + 1;
		const long len = strtol(lenAt, &end, 10);
		if ((end == lenAt) || *end || (len <= 0) || (len > MEM_512K)) return broken();
		romWant w;
		w.slot = slot;
		w.pc.hash = hash;
		w.pc.len = (int)len;
		w.pc.foff = 0;
		// a piece of no whole KB is a whole file, as is the font; the General Sound's ROM is
		// its file's first 32K at most
		const bool card = (slot == "gs") || (slot == "font");
		w.mode = ((slot == "font") || ((slot == "gs") && (len < GS_ROM_SIZE)) || (!card && (len & 0x3ff))) ? ROM_WHOLE
			: card ? ROM_AT_START : ROM_ANY;
		w.hintOff = -1;
		w.off = -1;
		want.push_back(w);
	}
	macLack lack;
	macLackTo = &lack;
	xMachine mac = mac_of_lines(id, lines);
	macLackTo = nullptr;
	if (!findHardware(mac.hw.c_str())) {
		if (why) *why = "this build has no " + mac.hw + " core";
		return false;
	}
	if (!lack.key.empty()) {
		if (why) *why = "your Xpeccy+ does not support its setting " + sig_val_words(lack.key) + " = " + sig_val_words(lack.val);
		return false;
	}
	// the drives as this player hears them (no part of the signature): its own machine of that
	// name, else the first of that core
	const xMachine* own = xm_find(id);
	if (!own) own = xm_find_by_core(mac.hw);
	if (own) mac.drvSound = own->drvSound;
	// each ROM: the host's offset and file name to look by first; names only compared
	if (hints.size() <= XM_SIG_MAX) {
		for (const QString& h : QString::fromStdString(hints).split('\n', X_SkipEmptyParts)) {
			const int eq = h.indexOf('='), colon = h.indexOf(':', eq + 1);
			if ((eq <= 0) || (colon <= eq)) continue;
			for (romWant& w : want) {
				if (w.slot != h.left(eq)) continue;
				w.hintOff = h.mid(eq + 1, colon - eq - 1).toLongLong();
				w.hintName = h.mid(colon + 1);
			}
		}
	}
	// files read, hashed: the machine runs on meanwhile
	if (!rom_find(QString::fromLocal8Bit(conf.path.romDir.c_str()), want)) {
		for (const romWant& w : want) {
			if (w.off >= 0) continue;
			if (why) *why = rom_slot_words(w.slot.toStdString()) + (w.hintName.isEmpty() ? std::string() : " (" + w.hintName.toStdString() + ")")
				+ " is not in your ROM folder";
			break;
		}
		return false;
	}
	QMap<int, xRomFile> banks;		// in their banks' order, as mac_load_rom reads them
	for (const romWant& w : want) {
		const std::string name = w.rel.toUtf8().constData();
		if (w.slot == "gs") mac.roms.gsFile = name;
		else if (w.slot == "font") mac.roms.fntFile = name;
		else {
			xRomFile rf;
			rf.name = name;
			rf.foffset = (int)(w.off / 1024);
			rf.fsize = (w.pc.len & 0x3ff) ? 0 : w.pc.len / 1024;
			rf.roffset = rom_slot_offset(w.slot);
			banks.insert(rf.roffset, rf);
		}
	}
	mac.roms.roms = banks.values();
	macBorrowNext = mac;
	macBorrowNextLines = lines;
	macBorrowReady = true;
	return true;
}

void xm_borrow_take() {
	if (!macBorrowReady) return;
	macBorrowReady = false;
	emu_lock();
	xm_save_over();				// the machine left behind, as xm_set
	macBorrowed = macBorrowNext;
	macBorrowLines = macBorrowNextLines;
	macBorrow = true;
	mac_switch(macBorrowed.id, &macBorrowed);
	macNvHost = true;
	emu_unlock();
	xlog(XLG_CONF, XLL_INFO, "machine: the host's %s for the session", macBorrowed.id.c_str());
}

static void mac_switch(const std::string& id, const xMachine* mac) {
	emu_lock();
	pause_add(PR_EXTRA);
	rzxr_stop(conf.zx);		// a recording is of one machine
	rewind_clear();
	xreplay_arm(0);			// the debugger arms it again if it is shown on TSConf
	// the start and a machine put back to its defaults are not a change of machine
	bool another = !conf.macId.empty() && (conf.macId != id);
	if (another) dezog_end();		// DeZog's picture of the machine goes with it
	if (!conf.macId.empty()) {			// what the machine we leave keeps
		xm_next_card_back();
		xm_save_nvram();
		ideCloseFiles(conf.zx->ide);
		sdcCloseFile(conf.zx->sdc);
		sdcCloseFile(conf.zx->div->card[0]);
		sdcCloseFile(conf.zx->div->card[1]);
	}
	x_keys_gone();
	conf.macId = id;
	macNvHost = false;		// the new machine's own, read from its files below
	mac_from_def(mac);
	div_power_on(conf.zx->div);
	xm_set_roms(mac->roms, true);
	if (!xm_set_layout(conf.layName)) xm_set_layout(LAY_DEFAULT);
	loadPalette();
	xm_load_nvram();
	comp_kbd_release(conf.zx);
	loadKeys();		// a machine with no keyboard puts the joystick on the keys
	mouseReleaseAll(conf.zx->mouse);
	comp_power_on(conf.zx);
	compReset(conf.zx, RES_DEFAULT);
	comp_power_phase(conf.zx);
	tapStop(conf.zx->tape);		// the tape starts over with the machine
	tapRewind(conf.zx->tape, 0);
	// The images were closed above, when the machine we came from let go of
	// them. Open them again for this one: what is mounted is a property of the
	// emulator, not of the machine, and it stays mounted across a switch. A
	// folder served as a disk is re-read here, which is the other half of it.
	// One with no IDE or no divMMC keeps the path and reads the folder when it gets one.
	ide_remount(conf.zx->ide);
	if (comp_has_sd(conf.zx)) sdc_remount(conf.zx->sdc);	// the others leave it as it is
	if (conf.zx->div->model != DIV_NONE) {
		sdc_remount(conf.zx->div->card[0]);
		sdc_remount(conf.zx->div->card[1]);
	}
	xm_next_card();
	if (another) {		// says so in the window, whoever asked for it
		static std::string msg;
		msg = " " + mac->name + " ";
		conf.zx->msg = (char*)msg.c_str();
	}
	pause_del(PR_EXTRA);
	emu_unlock();
	macLive = true;
	padWanted = false;
	xlog(XLG_CONF, XLL_INFO, "machine: %s (%s)", conf.macId.c_str(), conf.zx->hw->name);
}

// A switch to a file's machine is for that file, so only a pick of the user's
// moves what the next start takes.
bool xm_choose(std::string id) {
	if (!xm_set(id)) return false;
	conf.macBase = id;
	return true;
}

// what to write back: only what differs from the definition, so a machine the
// user never touched carries nothing and takes every fix an update brings.

static const char* mac_word_name(xMacWord* tab, int val) {
	for (int i = 0; tab[i].name; i++) {
		if (tab[i].val == val) return tab[i].name;
	}
	return "none";
}

// the beeper types and the PSG layouts by their names in the files, for the Sound page's keys
const char* xm_beep_name(int type) {return mac_word_name(beepTab, type);}
int xm_beep_named(const std::string& name, int def) {return mac_word(beepTab, name, def, NULL);}
const char* xm_lay_name(int lay) {return mac_word_name(stereoTab, lay);}
int xm_lay_named(const std::string& name, int def) {return mac_word(stereoTab, name, def, NULL);}

// a machine file's psg.layout (stereoTab) or board.filter (beepTab): spec (machine too) the
// machine's own, global (never written) none, the board's "off" no filter
static const char* mac_snd_key(xMacWord* tab, int val) {
	if (val == SND_GLOBAL) return "global";
	if (val == LAY_MACHINE) return "spec";		// BOARD_MACHINE the same
	if ((tab == beepTab) && (val == BEEP_LINE)) return "off";
	return mac_word_name(tab, val);
}

static int mac_snd_of(xMacWord* tab, const std::string& key, const std::string& val) {
	if ((val == "spec") || (val == "machine")) return LAY_MACHINE;
	if ((tab == beepTab) && (val == "off")) return BEEP_LINE;
	int res = mac_word(tab, val, SND_GLOBAL, NULL);
	if ((res == SND_GLOBAL) && (val != "global"))
		xlog(XLG_CONF, XLL_WARN, "%s: no '%s', Global", key.c_str(), val.c_str());
	return res;
}

// is this named romset the machine's own set under another name?

static bool mac_same_roms(const xRomset* rs, const xRomset* set) {
	if (!rs || !set) return false;
	if ((rs->gsFile != set->gsFile) || (rs->fntFile != set->fntFile)) return false;
	if (rs->roms.size() != set->roms.size()) return false;
	for (int i = 0; i < rs->roms.size(); i++) {
		if ((rs->roms[i].name != set->roms[i].name)
			|| (rs->roms[i].roffset != set->roms[i].roffset)
			|| (rs->roms[i].foffset != set->roms[i].foffset)) return false;
	}
	return true;
}

// everything about the machine in use that differs from what it ships with

// withPicks: the user's sound and view picks too, which are no part of what the machine is
static void mac_put_all(QList<xMacLine>& out, const xMachine* mac, bool withPicks = true) {
	if (!mac || !conf.zx) return;
	Computer* comp = conf.zx;
	std::string cpu = comp->cpu->core->name;
	mac_put(out, "hw", comp->hw->name, mac->hw);
	mac_put(out, "cpu", cpu, mac->cpu);
	// rounded: x87 lands a hair below
	mac_put(out, "cpu.frq", (int)qRound64(comp->cpuFrq * 1e6), mac->cpufrq);
	mac_put(out, "cpu.turbo", mac_turbo_str(comp->turboTab, comp->turboCount), mac->turboSteps);
	mac_put(out, "memory", mac_ram_kb(macRam ? macRam : comp->mem->ramSize, comp->hw->mask), mac->memory);
	mac_put(out, "reset", mac_word_name(resetTab, xm_own_reset()), mac_word_name(resetTab, mac->resbank));
	if (hw_takes_gluk(comp->hw) && !(mac->builtin & MAC_BI_CLOCK))	// one on the board is no choice
		mac_put(out, "clock", mac_word_name(clockTab, comp->flgGLUK ? MAC_CLOCK_GLUK : MAC_CLOCK_NONE),
			mac_word_name(clockTab, mac->clock));
	if (hw_takes_zifi(comp->hw))
		mac_put(out, "zifi", mac_word_name(zifiTab, comp->zifi->on ? MAC_ZIFI_ESP : MAC_ZIFI_NONE),
			mac_word_name(zifiTab, mac->zifi));
	mac_put(out, "issue", mac_word_name(earTab, comp->earback), mac_word_name(earTab, mac->earback));
	mac_put_yn(out, "ear.rc", comp->earRC, mac->earrc);
	mac_put_yn(out, "contio", comp->flgCNTI, mac->contio);
	mac_put_yn(out, "contmem", comp->flgCNTM, mac->contmem);
	mac_put_yn(out, "scrp.wait", comp->flgEM1, mac->scrpwait);
	mac_put(out, "geometry", conf.layName, mac->geometry);
	mac_put(out, "contPattern", comp->vid->ula->conttype, mac->contPattern);
	mac_put_yn(out, "earlyTiming", comp->vid->ula->early, mac->early);
	mac_put_yn(out, "4t-border", comp->vid->brdstep & 0x06, mac->brd4t);
	mac_put_yn(out, "snow", snowUser, mac->snow);
	mac_put_yn(out, "snow.crash", comp->flgSNOWX, mac->snowcrash);
	if (withPicks && (brdMinOwn > VID_BRD_NONE))		// with no minimum there is nothing to lift
		mac_put_yn(out, "border.any", brdAnyUser, mac->brdany);
	if (comp->hw->id == HW_ROBIK) {		// the board's own: nothing else draws or pages by them
		mac_put(out, "shadow", mac_word_name(shadowTab, comp->flgSHDW ? MAC_SHADOW_ROBIK : MAC_SHADOW_NONE),
			mac_word_name(shadowTab, mac->shadow));
		mac_put_yn(out, "bright", !comp->vid->allBright, mac->bright);
		mac_put_yn(out, "cell.edges", comp->vid->cellEdge, mac->edges);
	}
	mac_put(out, "floatbus", mac_word_name(fbusTab, comp->fbus), mac_word_name(fbusTab, mac->floatbus));
	mac_put_yn(out, "ULAplus", comp->vid->ula->enabled, mac->ulaplus);
	mac_put_yn(out, "DDpal", comp->flgDDP, mac->ddpal);
	mac_put(out, "psg.count", mac_psg_count(comp), mac->psgCount);
	if (mac_psg_count(comp) > 0) {		// with no chips there is nothing to keep
		mac_put(out, "psg.type", mac_word_name(psgTypeTab, mac_psg_type(comp)), mac_word_name(psgTypeTab, mac->psgType));
		// 0 is Auto, in the definition and in the file
		mac_put(out, "psg.frq", comp->ts->frq, mac->psgFrq);
		mac_put(out, "psg.stereo", mac_word_name(stereoTab, comp->ts->chipA->stereo),
			mac_word_name(stereoTab, mac->psgStereo));
	}
	mac_put(out, "gs", std::string(mac_word_name(gsTab, xm_gs_of(comp))), std::string(mac_word_name(gsTab, mac->gs)));
	mac_put_yn(out, "saa", comp->saa->enabled, mac->saa);
	mac_put(out, "beeper", mac_word_name(beepTab, comp->beepType), mac_word_name(beepTab, mac->beepType));
	mac_put_yn(out, "beeper.mic", comp->beep->mic, mac->beepmic);
	// the user's own over Global: none ships, so any is written
	if (withPicks) {
		mac_put(out, "psg.layout", mac_snd_key(stereoTab, conf.snd.own.lay), mac_snd_key(stereoTab, mac->snd.lay));
		mac_put(out, "board.filter", mac_snd_key(beepTab, conf.snd.own.board), mac_snd_key(beepTab, mac->snd.board));
	}
	mac_put(out, "soundrive", mac_word_name(sdrvTab, comp->sdrv->type), mac_word_name(sdrvTab, mac->soundrive));
	mac_put(out, "disk", mac_word_name(diskTab, comp->dif->cfg), mac_word_name(diskTab, mac->disk));
	int drives = 0;
	while ((drives < 4) && comp->dif->flp[drives]->fitted) drives++;
	mac_put(out, "drives", drives, mac->drives);
	if (withPicks)		// how the drives sound is not what the machine does
		mac_put(out, "drive.sound", ds_kinds_text(conf.snd.drive.drv), mac->drvSound);
	mac_put(out, "ide", mac_word_name(ideTab, comp->ide->cfg), mac_word_name(ideTab, mac->ide));
	if (hw_takes_divmmc(comp->hw)) {	// elsewhere the board is off whatever the file says
		mac_put(out, "divmmc", mac_word_name(divTab, comp->div->model), mac_word_name(divTab, mac->divmmc));
		mac_put(out, "divmmc.ram", comp->div->pages << 3, mac->divmmcRam);
		mac_put(out, "divmmc.eeprom", std::string(comp->div->eeWrite ? "writable" : "protected"),
			std::string(mac->divmmcWr ? "writable" : "protected"));
	}
	if (hw_takes_zc(comp->hw))
		mac_put_yn(out, "zcontroller", comp->zc->on, mac->zc);
	mac_put_yn(out, "mouse", comp->mouse->enable, mac->mouse);
	mac_put_yn(out, "mouse.wheel", comp->mouse->hasWheel, mac->mouseWheel);
	mac_put(out, "joy", mac_joy_text(xm_joy_of(comp), xm_joy2_of(comp)), mac_joy_text(mac->joy, mac->joy2));
	mac_put(out, "kbd.scantab", mac_word_name(scanTab, comp->keyb->pcmode), mac_word_name(scanTab, mac->scantab));
	if (comp->hw->id == HW_ZXNEXT) out = mac_next_drop(out);
	mac_put_roms(out, mac);
}

// WHAT THE USER CHANGED
//
// It lives in the machine's own file under machines/ in the config directory -
// the keys that differ from the machine as it ships, and nothing else. The file
// is written when the settings are applied and when the machine is switched
// away from, so coming back finds them; a machine with nothing of the user's
// left in it has no file at all.

// What a write did. MACW_SAME is the common case - the settings were applied
// again with nothing changed - and it is worth telling apart, because only a
// file that really moved is worth rebuilding the machine list for.

#define	MACW_FAIL	0
#define	MACW_SAME	1
#define	MACW_WROTE	2

static int mac_write(const std::string& id, const QList<xMacLine>& lines) {
	QStringList out;
	out << (xm_ships(id) ? "# What you changed on a machine that ships. Delete this file to take it as it comes."
		: "# A machine of your own. Delete this file to drop it.");
	QMap<QString, QStringList> part;
	foreach(const xMacLine& ln, lines) {
		part[QString::fromLocal8Bit(ln.sect.c_str())] << QString("%1 = %2")
			.arg(QString::fromLocal8Bit(ln.name.c_str()))
			.arg((ln.sect == "rom") ? QString::fromUtf8(ln.val.c_str()) : QString::fromLocal8Bit(ln.val.c_str()));
	}
	const char* sect[] = {"machine", "video", "sound", "storage", "input", "rom", NULL};
	for (int i = 0; sect[i]; i++) {
		if (!part.contains(sect[i])) continue;
		out << "";
		out << QString("[%1]").arg(sect[i]);
		out << part.value(sect[i]);
	}
	out << "";
	QByteArray txt = out.join("\n").toUtf8();
	QFile file(xm_user_path(id));
	if (file.open(QFile::ReadOnly) && (file.readAll() == txt)) return MACW_SAME;
	file.close();
	QDir().mkpath(xres_dir(MAC_DIR));
	return conf_put(xm_user_path(id), txt) ? MACW_WROTE : MACW_FAIL;
}

void xm_joy_set(Computer* comp, int joy, int joy2) {
	comp->joy->type = (joy == MAC_JOY_NONE) ? XJ_NONE : XJ_KEMPSTON;
	comp->joy->extbuttons = ((joy == MAC_JOY_KEMPSTON8) && hw_kempston8(comp->hw)) ? 1 : 0;
	int type = XJ_NONE;
	if (joy2 == MAC_JOY2_FULLER) {
		if (hw_takes_fuller(comp->hw)) type = XJ_FULLER;
	} else if ((joy2 != MAC_JOY2_NONE) && hw_takes_joy2(comp->hw)) {
		type = XJ_KEMPSTON2;
	}
	// the player of one that goes comes to the first, which stays as Options has it
	if ((comp->joyb->type != XJ_NONE) && (comp->joyb->type != type)) padWanted = true;
	comp->joyb->type = type;
	comp->joyb->extbuttons = ((type == XJ_KEMPSTON2) && (joy2 == MAC_JOY2_KEMPSTON8)) ? 1 : 0;	// a card, not the board's own port: the Scorpion takes it too
}

int xm_joy_of(Computer* comp) {
	return (comp->joy->type != XJ_KEMPSTON) ? MAC_JOY_NONE : comp->joy->extbuttons ? MAC_JOY_KEMPSTON8 : MAC_JOY_KEMPSTON;
}

int xm_joy2_of(Computer* comp) {
	switch (comp->joyb->type) {
		case XJ_KEMPSTON2: return comp->joyb->extbuttons ? MAC_JOY2_KEMPSTON8 : MAC_JOY2_KEMPSTON;
		case XJ_FULLER: return MAC_JOY2_FULLER;
	}
	return MAC_JOY2_NONE;
}

// Switches on the first Kempston for a player; the second and the Fuller are switched on in
// Options alone. Only when the player starts driving it (picked, its device connected, a machine
// loaded), so one switched off in Options stays off. Saved as a change to the machine.
// In netplay only the host's player does it, for everyone.
bool xm_pad_joy() {
	if (!macLive || !conf.zx || !conf.gpctrl || np_sync_guest()) return false;
	Joystick* joy = conf.zx->joy;
	xGamepad* pad[2] = {conf.gpctrl->gpada, conf.gpctrl->gpadb};
	static int picked[2] = {-1, -1};
	bool want = false;
	bool fresh = false;
	for (int i = 0; i < 2; i++) {
		const int scm = pad[i]->schemePicked();
		if (pad[i]->drives(XJ_KEMPSTON)) {
			want = true;
			// newly picked by a player
			if ((scm == GPS_KEMPSTON) && (picked[i] != scm)) fresh = true;
		}
		picked[i] = scm;
	}
	if (want && !padWanted) fresh = true;
	padWanted = want;
	if (!fresh || (joy->type == XJ_KEMPSTON)) return false;
	if (np_status().role == NP_ROLE_GUEST) {	// joining, the host's machine taken already
		padWanted = false;
		return false;
	}
	np_change(NPV_MEDIA, [joy]() {
		x_input_bump();		// drop the frames run ahead
		joy->extbuttons = 0;
		joy->type = XJ_KEMPSTON;
	});
	xlog(XLG_INPUT, XLL_INFO, "Kempston switched on for '%s': a player drives it", conf.macId.c_str());
	return true;
}

// Keys that read another's (joy.buttons, a beeper not known) as the value they come to: any order.
// A key this build does not know, of the user's file, plays no part and is left out; a word it
// does not know is put as what the machine takes it for
static QList<xMacLine> mac_sig_resolve(const QList<xMacLine>& lines) {
	xMachine m;
	mac_defaults(m);
	const xMachine blank = m;
	xMachine one;
	QList<xMacLine> res;
	for (const xMacLine& ln : lines) {
		if ((ln.sect == "input") && (ln.name == "joy")) {
			mac_joy_read(ln.val, &m.joy, &m.joy2, NULL);
		} else if ((ln.sect == "input") && (ln.name == "joy2")) {
			m.joy2 = mac_word(joy2Tab, ln.val, MAC_JOY2_NONE, NULL);
			mac_joy_pair(m.joy, &m.joy2);
		} else if ((ln.sect == "input") && (ln.name == "joy.buttons")) {
			if (m.joy != MAC_JOY_NONE) m.joy = str2bool(ln.val) ? MAC_JOY_KEMPSTON8 : MAC_JOY_KEMPSTON;
		} else if ((ln.sect == "sound") && (ln.name == "beeper")) {
			m.beepType = mac_word(beepTab, ln.val, m.beepType, NULL);
			res << mac_line("sound", "beeper", mac_word_name(beepTab, m.beepType));
			continue;
		} else {
			macLack lack;
			one = blank;
			macLackTo = &lack;
			mac_apply(one, QList<xMacLine>() << ln);
			macLackTo = nullptr;
			if (lack.key.empty()) res << ln;
			else if (lack.word) res << mac_line(ln.sect.c_str(), ln.name.c_str(), lack.meant);
			continue;
		}
		res << mac_line("input", "joy", mac_word_name(joyTab, m.joy));
		res << mac_line("input", "joy2", mac_word_name(joy2Tab, m.joy2));
	}
	return res;
}

// netplay's signature: each key's last value of the definition and the running changes, the ROMs
std::string xm_signature() {
	emu_lock();		// a Hard Reset reads the font again on the emulation's thread
	const xMachine* mac = xm_find(conf.macId);
	std::string res;
	if (macLive && conf.zx && mac) {
		const bool next = conf.zx->hw && (conf.zx->hw->id == HW_ZXNEXT);
		QList<xMacLine> lines = macBorrow ? macBorrowLines : mac_def_lines(QString::fromLocal8Bit(conf.macId.c_str()), 0, true, next);
		QList<xMacLine> changed;
		mac_put_all(changed, mac, false);	// a sound or view pick neither ends a recording nor the rewind
		lines += changed;
		std::map<std::string, std::string> keys;
		for (const xMacLine& ln : mac_sig_resolve(lines))
			if (mac_sig_line(ln)) keys[ln.sect + "." + ln.name] = ln.val;
		res = conf.macId;
		for (const auto& kv : keys) res += "\n" + kv.first + "=" + kv.second;
		for (auto it = romPieces.constBegin(); it != romPieces.constEnd(); ++it)
			res += "\nrom." + it.key().toStdString() + "=" + rom_hex(it.value().hash) + ":" + std::to_string(it.value().len);
		// pieces that each match can still make another whole (one file over another's bank)
		res += "\nrom.image=" + rom_hex(romImage.hash) + ":" + std::to_string(romImage.len);
		if (conf.zx->romCustom > 0)
			res += SIG_CUSTOM + rom_hex(rom_hash(conf.zx->mem->romData, conf.zx->romCustom)) + ":" + std::to_string(conf.zx->romCustom);
	}
	emu_unlock();
	return res;
}

// the running machine, written back into its own file

// a user file as these lines, removed with none; true if the disk changed
static bool mac_write_or_remove(const std::string& id, const QList<xMacLine>& lines) {
	if (lines.isEmpty()) return QFile::remove(xm_user_path(id));
	return mac_write(id, lines) == MACW_WROTE;
}

void xm_save_over() {
	if (!macLive || !conf.zx || macBorrow) return;		// the host's is not the user's to keep
	const xMachine* mac = xm_find(conf.macId);
	const xMachine* base = xm_stock(conf.macId);
	if (!mac || !base) return;
	std::string id = conf.macId;		// xm_load_all invalidates mac and base
	bool own = !xm_ships(id);		// its file is the machine, not a patch
	QList<xMacLine> lines;
	if (own) {
		lines << mac_line("machine", "name", mac->name);
		lines << mac_line("machine", "inherit", mac->parent);
	} else if (mac->name != base->name) {
		lines << mac_line("machine", "name", mac->name);
	}
	mac_put_all(lines, base);
	if (mac_write_or_remove(id, lines)) xm_load_all();
}

// "Restore machine": what the user changed on it goes. A machine that ships
// comes back as it ships; one of the user's own stays in the list and goes back
// to what it inherits.

void xm_reset_over() {
	if (macBorrow) {			// the host's settings go, the user's own stay
		xm_set(conf.macId);
		return;
	}
	const xMachine* mac = xm_find(conf.macId);
	if (!mac) return;
	std::string id = conf.macId;
	QList<xMacLine> lines;
	if (!xm_ships(id)) {			// keep the machine, drop only its settings
		lines << mac_line("machine", "name", mac->name);
		lines << mac_line("machine", "inherit", mac->parent);
	}
	xm_drop_running();			// so xm_set does not save what we are dropping
	mac_write_or_remove(id, lines);
	xm_load_all();
	xm_set(id);
}

// The Sound page's reset: every machine's own pick of a group goes, the rest of its file stays

void xm_snd_drop_own(int grp) {
	int done = 0;
	foreach(QString qid, macUsr.keys()) {
		const QList<xMacLine>& lines = macUsr.value(qid).lines;
		QList<xMacLine> kept;
		foreach(const xMacLine& ln, lines) {
			// separation: no key of a machine's, a file may still have one beside its order
			bool lay = (ln.name == "psg.layout") || (ln.name == "separation");
			bool board = (ln.name == "board.filter");
			if ((ln.sect != "sound") || !((grp == SND_GRP_LAY) ? lay : board)) kept << ln;
		}
		if (kept.size() == lines.size()) continue;
		mac_write_or_remove(qid.toLocal8Bit().data(), kept);
		done++;
	}
	if (grp == SND_GRP_LAY) conf.snd.own.lay = SND_GLOBAL;
	else conf.snd.own.board = SND_GLOBAL;
	if (done) xm_load_all();
	xm_snd_apply();
	xlog(XLG_CONF, XLL_INFO, "sound picks (group %i) of %i machine files dropped", grp, done);
}

// The sound menus' pick: the running machine's own pick of a group goes, from its file too,
// and it is heard as Global at once. What the own was heard as (a BEEP_* type, an AY_*
// order), SND_GLOBAL with none. The Next never has one (nextOwnKeys)
int xm_snd_drop_running(int grp) {
	Computer* comp = conf.zx;
	if (!comp) return SND_GLOBAL;
	int& own = (grp == SND_GRP_LAY) ? conf.snd.own.lay : conf.snd.own.board;
	int was = own;
	if (was == LAY_MACHINE) was = (grp == SND_GRP_LAY) ? comp->ts->chipA->stereo : comp->beepType;
	if (own != SND_GLOBAL) {
		own = SND_GLOBAL;
		xm_save_over();
	}
	xm_snd_apply();
	return was;
}

// A config from before the machine files kept the same settings in
// [MACHINE.<id>] blocks of config.conf. Read once, they are written out as
// machine files - merged into a file the machine may already have.

void xm_over_migrate() {
	if (macOver.isEmpty()) return;
	int done = 0;
	foreach(QString qid, macOver.keys()) {
		const xMacOver& ov = macOver.value(qid);
		if (ov.isEmpty()) continue;
		std::string id = std::string(qid.toLocal8Bit().data());
		if (!xm_find(id)) {
			xlog(XLG_CONF, XLL_WARN, "settings for machine '%s', which is not here", id.c_str());
			continue;
		}
		QList<xMacLine> lines = macUsr.value(qid).lines;
		foreach(const xMacOver::value_type& kv, ov) {
			xMacLine ln = mac_line_of_key(QString::fromLocal8Bit(kv.first.c_str()), kv.second);
			if (ln.sect == "rom") ln.val = QString::fromLocal8Bit(kv.second.c_str()).toUtf8().data();
			mac_line_set(lines, ln);
		}
		if (mac_write(id, lines) == MACW_WROTE) done++;
	}
	macOver.clear();
	if (!done) return;
	xm_load_all();
	xlog(XLG_CONF, XLL_INFO, "settings of %i machines moved out of config.conf into %s",
		done, xres_dir(MAC_DIR).toLocal8Bit().data());
}

// --------------------------------------------------------------- the media

// What is mounted stays with the application, not with the machine: switching
// machines keeps the tape and the disks, and only what the new machine cannot
// take goes quiet.

std::string getDiskString(Floppy* flp) {
	std::string res = "40SW";
	const int kind = flp_own_kind(flp);	// not a netplay host's
	if (kind & FLP_80) res[0] = '8';
	if (kind & FLP_DS) res[2] = 'D';
	if (kind & FLP_RO) res[3] = 'R';
	if (flp->path) {
		res += ':';
		res += std::string(flp->path);
	}
	return res;
}

static void mac_set_disk(Floppy* flp, std::string st) {
	if (st.size() < 4) return;
	flp_user_kind(flp, FLP_80 | FLP_DS | FLP_RO, ((st.substr(0, 2) == "80") ? FLP_80 : 0)
		| ((st.substr(2, 1) == "D") ? FLP_DS : 0) | ((st.substr(3, 1) == "R") ? FLP_RO : 0));
	if (flp->path || (st.size() < 5) || !conf.storePaths) return;
	st = st.substr(5);
	if (st.size() > 1)
		flp_insert(flp, st.c_str());		// the image itself is loaded once the machine is up
}

// Settings that live on the machine but belong to the user, not to the model:
// what is mounted, and the preferences the machine happens to hold. They are
// collected while the config file is read and applied once the machine is up,
// so building the machine cannot wipe them.

static QList<QPair<std::string, std::string> > macDefer;

void xm_defer(const std::string& nam, const std::string& val) {
	macDefer << qMakePair(nam, val);
}

static void mac_set_defer_key(const std::string& nam, const std::string& val) {
	Computer* comp = conf.zx;
	// an old config's: the Next sets these itself
	if ((comp->hw->id == HW_ZXNEXT) && mac_next_owns_key(nam))
		return;
	xArg arg;
	arg.s = val.c_str();
	arg.b = str2bool(val) ? 1 : 0;
	arg.i = strtol(arg.s, NULL, 0);
	arg.d = strtod(arg.s, NULL);
	if (nam == "tape") {
		if (conf.storePaths) tape_set_path(comp->tape, val.c_str());
	} else if ((nam.size() == 6) && (nam.compare(0, 5, "disk.") == 0)) {
		int drv = nam[5] - 'A';
		if ((drv >= 0) && (drv < 4)) mac_set_disk(comp->dif->flp[drv], val);
	} else if (nam == "hdd.master.type") comp->ide->master->type = arg.i;
	else if (nam == "hdd.master.lba") comp->ide->master->hasLBA = arg.b;
	else if (nam == "hdd.master") ide_mount_later(comp->ide, IDE_MASTER, QString::fromLocal8Bit(arg.s));
	else if (nam == "hdd.slave.type") comp->ide->slave->type = arg.i;
	else if (nam == "hdd.slave.lba") comp->ide->slave->hasLBA = arg.b;
	else if (nam == "hdd.slave") ide_mount_later(comp->ide, IDE_SLAVE, QString::fromLocal8Bit(arg.s));
	else if (nam == "sdcard") xm_sd_mount(QString::fromLocal8Bit(arg.s));
	else if (nam == "sdcard.lock") sdcSetLock(comp->sdc, arg.b);
	else if (nam == "next.card") conf.next.card = val;
	else if (nam == "next.card.own") conf.next.own = arg.b;
	else if (nam == "next.esp.lan") conf.next.espLan = arg.b;
	else if (nam == "divmmc.card1") mac_div_card(comp, 0, QString::fromLocal8Bit(arg.s));
	else if (nam == "divmmc.card1.lock") sdcSetLock(comp->div->card[0], arg.b);
	else if (nam == "divmmc.card2") mac_div_card(comp, 1, QString::fromLocal8Bit(arg.s));
	else if (nam == "divmmc.card2.lock") sdcSetLock(comp->div->card[1], arg.b);
	else if (nam == "cartrige") {
		if (conf.storePaths) sltSetPath(comp->slot, arg.s);
	}
	else if (nam == "frq.mul") {}		// the overclock does not outlive a session any more
	else if (nam == "tape.speed") { if ((arg.i > 94) && (arg.i < 106)) tape_set_speed(comp->tape, arg.i); }
	else if (nam == "psg.frq") {
		ts_set_frq(comp->ts, mac_psg_frq(comp->ts->chipA->type, arg.d), comp->cpuFrq);
	}
	else if (nam == "psg.stereo") {
		comp->ts->chipA->stereo = arg.i;
		comp->ts->chipB->stereo = arg.i;
		comp->ts->chipC->stereo = arg.i;
		comp->sndSeed = 1;
	}
	else if (nam == "psg.separation") {		// an old profile's: Global
		conf.snd.sep = toLimits(arg.i, 0, 100);
		xm_snd_apply();
	}
	else if (nam == "gs.reset") comp->gs->reset = arg.b;
	else if (nam == "gs.stereo") comp->gs->stereo = arg.b ? GS_12_34 : GS_MONO;
	else if (nam == "mouse.wheel") comp->mouse->hasWheel = arg.b;
	else if (nam == "mouse.swapButtons") comp->mouse->swapButtons = arg.b;
	else if (nam == "mouse.sensitivity") comp->mouse->sensitivity = arg.d;
	else if (nam == "kbd.scantab") comp->keyb->pcmode = arg.i;
	else if (nam == "ports") setWatchPorts(comp, QString::fromLocal8Bit(arg.s).split(","));
}

// the images themselves, once the machine is built

void xm_finish_load() {
	foreach(xMacOver::value_type kv, macDefer)
		mac_set_defer_key(kv.first, kv.second);
	macDefer.clear();
	xm_next_card();
	if (!conf.storePaths) return;
	Computer* comp = conf.zx;
	if (comp->tape->path)
		load_file(comp, comp->tape->path, FG_TAPE, 0);
	if (comp->slot->path)
		load_file(comp, comp->slot->path, FH_SLOTS, 0);
	for (int i = 0; i < 4; i++) {
		Floppy* flp = comp->dif->flp[i];
		if (flp->path)
			load_file(comp, flp->path, FG_DISK, flp->id);
	}
	// this is the machine being set up as it was left, so nothing here was
	// opened by the user and nothing here is to be started
	media_autorun_forget();
}

void xm_save_media(FILE* file) {
	Computer* comp = conf.zx;
	fprintf(file, "\n[MEDIA]\n\n");
	// a netplay host's names are not opened again at the next start, nor one made up for a snapshot's image
	auto skip = [comp](int slot) {return media_not_ours(comp, slot) || media_nameless(comp, slot);};
	const char* tape = skip(4) ? NULL : comp->tape->path;
	fprintf(file, "tape = %s\n", tape ? tape : "");
	// a guest's own LBA and locks, not the host's it has for the session
	npOwnConf own;
	const bool guest = np_sync_own(&own);
	for (int i = 0; i < 4; i++) {
		std::string disk = getDiskString(comp->dif->flp[i]);
		if (skip(i)) disk.resize(4);		// the drive, no disk
		fprintf(file, "disk.%c = %s\n", 'A' + i, disk.c_str());
	}
	if (!guest) {
		own.lba[0] = comp->ide->master->hasLBA;
		own.lba[1] = comp->ide->slave->hasLBA;
		for (int i = 0; i < 2; i++) own.lock[i + 1] = comp->div->card[i]->lock;
	}
	fprintf(file, "hdd.master.type = %i\n", comp->ide->master->type);
	fprintf(file, "hdd.master.lba = %s\n", YESNO(own.lba[0]));
	fprintf(file, "hdd.master = %s\n", comp->ide->master->image ? comp->ide->master->image : "");
	fprintf(file, "hdd.slave.type = %i\n", comp->ide->slave->type);
	fprintf(file, "hdd.slave.lba = %s\n", YESNO(own.lba[1]));
	fprintf(file, "hdd.slave = %s\n", comp->ide->slave->image ? comp->ide->slave->image : "");
	fprintf(file, "sdcard = %s\n", xm_next_user_card().c_str());
	fprintf(file, "sdcard.lock = %s\n", YESNO(xm_next_user_lock()));
	fprintf(file, "next.card = %s\n", conf.next.card.c_str());
	fprintf(file, "next.card.own = %s\n", YESNO(conf.next.own));
	fprintf(file, "next.esp = %s\n", serial_conf(0).toLocal8Bit().constData());
	fprintf(file, "next.esp.lan = %s\n", YESNO(conf.next.espLan));
	fprintf(file, "next.pi = %s\n", serial_conf(1).toLocal8Bit().constData());
	for (int i = 0; i < 2; i++) {
		SDCard* card = comp->div->card[i];
		fprintf(file, "divmmc.card%d = %s\n", i + 1, card->image ? card->image : "");
		fprintf(file, "divmmc.card%d.lock = %s\n", i + 1, YESNO(own.lock[i + 1]));
	}
	fprintf(file, "cartrige = %s\n", comp->slot->path ? comp->slot->path : "");
}

// ports the debugger watches, as text: "7FFD" is watched, "-7FFD" keeps its
// place in the list switched off. The editor wants them all; the config file
// takes only what the user decided, since the ports the machine brings itself
// are put back by comp_pwatch_sync() anyway

QStringList getWatchPorts(Computer* comp, int all) {
	QStringList res;
	for (int i = 0; i < comp->pwcount; i++) {
		if (!all && comp->pwatch[i].hw && comp->pwatch[i].on) continue;
		QString str = getPortString(comp->pwatch[i].port, comp->pwatch[i].mask);
		res << (comp->pwatch[i].on ? str : "-" + str);
	}
	return res;
}

// the list is built anew every time: a port that leaves takes its history with
// it, and the emulation reads the same array between two instructions

void setWatchPorts(Computer* comp, QStringList ports) {
	int port, mask;
	emu_lock();
	comp_pwatch_clear(comp);
	foreach(QString str, ports) {
		bool on = !str.startsWith('-');
		if (parsePort(on ? str : str.mid(1), &port, &mask))
			comp_pwatch_add(comp, port, mask, on);
	}
	comp_pwatch_sync(comp);
	emu_unlock();
}

// ----------------------------------------------------------- old profiles

// Read once, on the first run of a build that has no profiles any more. The
// old directories are left exactly where they are - nothing here deletes or
// rewrites them.

static const struct {
	const char* profile;
	const char* id;
} macIdTab[] = {
	{"ZX Spectrum 48K",		"zx48"},
	{"ZX Spectrum 48K + TR-DOS",	"zx48"},
	{"ZX Spectrum 128K",		"zx128"},
	{"ZX Spectrum 128K + TR-DOS",	"zx128"},
	{"ZX Spectrum +2",		"zxplus2"},
	{"ZX Spectrum +2A",		"zxplus2a"},
	{"ZX Spectrum +3",		"zxplus3"},
	{"Pentagon 128",		"pent"},
	{"Pentagon 512",		"pent"},	// 512K rides in as an override
	{"Pentagon 1024 SL",		"pent1024"},
	{"Scorpion ZS 256",		"scorp"},
	{"Profi",			"profi"},
	{"ATM Turbo 2+",		"atm2"},
	{"ZXM-Phoenix",			"phoenix"},
	{"ZX Evo (BaseConf)",		"evo-baseconf"},
	{"ZX Evo (TSConf)",		"evo-tsconf"},
	{NULL, NULL}
};

// what the old file said the machine was, when the name is not one of ours

static std::string mac_id_by_core(const std::string& path) {
	std::ifstream file(path);
	std::string line;
	bool inmac = false;
	while (std::getline(file, line)) {
		std::pair<std::string,std::string> spl = splitline(line);
		if (spl.second.empty() && !spl.first.empty() && (spl.first[0] == '[')) {
			inmac = (spl.first == "[MACHINE]") || (spl.first == "[GENERAL]");
			continue;
		}
		if (!inmac || (spl.first != "current")) continue;
		xm_set_hardware(spl.second);		// resolves an old core name too
		const xMachine* mac = xm_find_by_core(conf.zx->hw->name);
		if (mac) return mac->id;
		break;
	}
	return std::string();
}

static std::string mac_id_for(const std::string& name, const std::string& path) {
	std::string id = xm_id_for_name(name);
	return id.empty() ? mac_id_by_core(path) : id;
}

// a machine id, the name an old profile went by, or a machine's display name

std::string xm_id_for_name(const std::string& name) {
	if (xm_find(name)) return name;
	for (int i = 0; macIdTab[i].profile; i++) {
		if (name == macIdTab[i].profile) return macIdTab[i].id;
	}
	foreach(const xMachine& mac, macList) {
		if (mac.name == name) return mac.id;
	}
	return std::string();
}

// one key of an old profile file, onto the machine that is already up

static std::string oldRomset;

static void mac_set_old_key(int sect, const std::string& nam, const std::string& val) {
	Computer* comp = conf.zx;
	xArg arg;
	arg.s = val.c_str();
	arg.b = str2bool(val) ? 1 : 0;
	arg.i = strtol(arg.s, NULL, 0);
	arg.d = strtod(arg.s, NULL);
	switch (sect) {
		case PS_MACHINE:
			if (nam == "current") xm_set_hardware(val);
			else if (nam == "cpu.type") mac_set_cpu(comp, val);
			else if (nam == "cpu.frq") {
				int frq = arg.i;
				if ((frq > 1) && (frq < 58)) frq *= 5e5;	// the old 2..28 field
				compSetBaseFrq(comp, toLimits(frq, 100000, 28000000) / 1e6);
			}
			else if (nam == "frq.mul") {}		// dropped, see mac_set_defer_key
			else if (nam == "memory") xm_set_ram(mac_ram_size(arg.i, comp->hw->mask));
			else if (nam == "contmem") comp_set_cont(comp, arg.b);
			else if (nam == "contio") comp->flgCNTI = arg.b;
			else if (nam == "scrp.wait") comp->flgEM1 = arg.b;
			else if (nam == "lastdir") conf.lastDir = val;
			break;
		case PS_ROMSET:
			if (nam == "current") oldRomset = val;
			else if (nam == "reset") {
				int res = RES_48;
				if ((val == "basic128") || (val == "0")) res = RES_128;
				if ((val == "basic48") || (val == "1")) res = RES_48;
				if ((val == "shadow") || (val == "2")) res = RES_SHADOW;
				if ((val == "dos") || (val == "3")) res = RES_DOS;
				xm_set_reset(res);		// the machine's own, as the file will hold it
			}
			break;
		case PS_VIDEO:
			if (nam == "geometry") conf.layName = val;
			else if (nam == "4t-border") comp->vid->brdstep = arg.b ? 7 : 1;
			else if (nam == "snow") xm_snow_set(comp, arg.b);
			else if (nam == "snow.crash") comp->flgSNOWX = arg.b;
			else if (nam == "ULAplus") comp->vid->ula->enabled = arg.b;
			else if (nam == "contPattern") comp_set_cont_pattern(comp, arg.i);
			else if (nam == "earlyTiming") comp->vid->ula->early = arg.b;
			else if (nam == "DDpal") comp->flgDDP = arg.b;
			else if (nam == "palette") conf.palette = palette_name(val);
			break;
		case PS_SOUND:
			if (nam == "psg.count") mac_set_psg(comp, toLimits(arg.i, 0, 3), comp->ts->chipA->type,
					comp->ts->frq, comp->ts->chipA->stereo);
			else if (nam == "psg.type") mac_set_psg(comp, mac_psg_count(comp), arg.i,
					comp->ts->frq, comp->ts->chipA->stereo);
			else if ((nam == "psg.frq") || (nam == "psg.stereo") || (nam == "psg.separation")
				|| (nam == "gs.reset") || (nam == "gs.stereo")) xm_defer(nam, val);
			else if (nam == "gs") xm_set_gs(comp, mac_word(gsTab, val, MAC_GS_NONE, "profile"));
			else if (nam == "soundrive_type") comp->sdrv->type = arg.i;
			else if (nam == "saa") comp->saa->enabled = arg.b;
			break;
		case PS_TAPE:
			if (nam == "path") xm_defer("tape", val);
			else if ((nam == "speed") && (arg.i > 94) && (arg.i < 106)) tape_set_speed(comp->tape, arg.i);
			break;
		case PS_DISK:
			if (nam == "type") difSetHW(comp->dif, arg.i);
			else if ((nam.size() == 1) && (nam[0] >= 'A') && (nam[0] <= 'D'))
				xm_defer(std::string("disk.") + nam, val);
			break;
		case PS_IDE:
			if (nam == "iface") ide_set_type(comp->ide, arg.i);
			else if (nam == "master.type") xm_defer("hdd.master.type", val);
			else if (nam == "master.lba") xm_defer("hdd.master.lba", val);
			else if (nam == "master.image") xm_defer("hdd.master", val);
			else if (nam == "slave.type") xm_defer("hdd.slave.type", val);
			else if (nam == "slave.lba") xm_defer("hdd.slave.lba", val);
			else if (nam == "slave.image") xm_defer("hdd.slave", val);
			break;
		case PS_INPUT:
			if (nam == "mouse") comp->mouse->enable = arg.b;
			else if ((nam == "mouse.wheel") || (nam == "mouse.swapButtons")
				|| (nam == "mouse.sensitivity") || (nam == "kbd.scantab")) xm_defer(nam, val);
			else if (nam == "joy.extbuttons") comp->joy->extbuttons = (arg.b && hw_kempston8(comp->hw)) ? 1 : 0;
			else if (nam == "keymap") {		// the user's pick then; the default stays By machine
				conf.kmapName = keymap_name(val);
				if (!conf.kmapName.empty()) conf.kmapBymac = 0;
			}
			else if (nam == "gamepad.map") conf.jmapNameA = val;
			else if (nam == "gamepad2.map") conf.jmapNameB = val;
			break;
		case PS_SDC:
			if (nam == "sdcimage") xm_defer("sdcard", val);
			else if (nam == "sdclock") xm_defer("sdcard.lock", val);
			break;
		case PS_SLOT:
			if (nam == "path") xm_defer("cartrige", val);
			break;
		case PS_DEBUGA:
			if (nam == "ports") setWatchPorts(comp, QString::fromLocal8Bit(val.c_str()).split(","));
			break;
	}
}

// only what is really there: an absent file must not become an empty one

static void mac_copy_nv(const std::string& name, const std::string& id, const char* ext) {
	std::string src = conf.path.prfDir + SLASH + name + SLASH + name + ext;
	if (!QFile::exists(QString::fromLocal8Bit(src.c_str()))) return;
	copyFile(src.c_str(), (conf.path.nvDir + SLASH + id + ext).c_str());
}

// An old config named a romset out of its own [ROMSETS] table. Unless it holds
// what the machine ships with anyway, its files become the user's own.

static void mac_migrate_romset(const std::string& id) {
	const xMachine* mac = xm_find(id);
	xRomset* rs = oldRomset.empty() ? NULL : findRomset(oldRomset);
	oldRomset.clear();
	if (!mac || !conf.zx) return;
	xm_set_roms(mac->roms, true);	// what it ships with, before the old set
	if (!rs) return;
	if (mac_same_roms(rs, &mac->roms)) return;
	xRomset user = conf.roms;
	user.gsFile = rs->gsFile;
	user.fntFile = rs->fntFile;
	user.roms = rs->roms;
	xm_set_roms(user);
}

// MACHINES OF THE USER'S OWN
//
// The running machine, written to the config directory as a definition that
// inherits the one it came from - so it carries only what the user changed and
// follows a shipped fix in everything else.

// the machines the user owns, by name, relative to the config directory

QStringList xm_user_files() {
	QStringList res;
	foreach(QString id, macUsr.keys())
		res << MAC_DIR "/" + id + MAC_SUFFIX;
	return res;
}

bool xm_is_user_file(const QString& nam) {
	return nam.startsWith(MAC_DIR "/");
}

// a machine of the user's own making, as against one that ships - which may
// still carry a patch of theirs, and that is xm_is_changed()

bool xm_is_users(const std::string& id) {
	return !xm_ships(id) && (xm_find(id) != NULL);
}

bool xm_is_changed(const std::string& id) {
	return macUsr.contains(QString::fromLocal8Bit(id.c_str()));
}

// How a machine reads in a list. A machine that ships is marked when it carries
// something of the user's - a machine of their own is not, since there is no
// "as it ships" to tell it from, and the mark would be on it for ever.

QString xm_list_name(const xMachine& mac) {
	QString res = QString::fromLocal8Bit(mac.name.c_str());
	if (xm_ships(mac.id) && xm_is_changed(mac.id)) res += " *";
	return res;
}

// a file name out of a name a person typed

static std::string xm_id_of_name(const std::string& name) {
	QString res;
	foreach(QChar c, QString::fromLocal8Bit(name.c_str()).toLower()) {
		if (c.isLetterOrNumber()) res += c;
		else if (!res.isEmpty() && !res.endsWith('-')) res += '-';
	}
	while (res.endsWith('-')) res.chop(1);
	if (res.isEmpty()) res = "machine";
	return std::string(res.toLocal8Bit().data());
}

// ...and one nobody is using. The id is a file name and never shown, so a
// number on the end of it is nothing the user has to care about - the name is
// theirs and has to be free, which is the caller's question to ask.

std::string xm_free_id(const std::string& name) {
	std::string base = xm_id_of_name(name);
	std::string id = base;
	for (int i = 2; xm_find(id); i++)
		id = base + "-" + std::string(QString::number(i).toLatin1().data());
	return id;
}

bool xm_name_free(const std::string& name) {
	QString nm = QString::fromLocal8Bit(name.c_str()).trimmed();
	foreach(const xMachine& mac, macList) {
		if (QString::fromLocal8Bit(mac.name.c_str()).compare(nm, Qt::CaseInsensitive) == 0)
			return false;
	}
	return true;
}

// A machine of the user's own: the one that is running, under a name and an id
// of its own, inheriting the machine it was made from - so it follows that one
// wherever it is not told otherwise. The machine it came from is left alone:
// what was changed on it is already its own file.

bool xm_save_as(const std::string& id, const std::string& name) {
	// against the machine it inherits, which is that machine as it ships
	const xMachine* base = xm_stock(conf.macId);
	if (!base || xm_find(id)) return false;
	QList<xMacLine> lines;
	lines << mac_line("machine", "name", name);
	lines << mac_line("machine", "inherit", conf.macId);
	mac_put_all(lines, base);
	if (mac_write(id, lines) == MACW_FAIL) return false;
	xm_load_all();
	return true;
}

// a machine of the user's own goes for good; what it inherited stays where it
// is. A machine that ships is not deleted at all - "restore" drops its patch.

bool xm_delete(const std::string& id) {
	if (!xm_is_users(id)) return false;
	if (!QFile::remove(xm_user_path(id))) return false;
	xm_load_all();
	return true;
}

// name is the old profile's directory, file its .conf inside it

bool xm_migrate(const std::string& name, const std::string& file) {
	std::string path = conf.path.prfDir + SLASH + name + SLASH + file;
	std::string id = mac_id_for(name, path);
	if (id.empty() || !xm_find(id)) {
		xlog(XLG_CONF, XLL_ERROR, "profile '%s': no machine to migrate it to", name.c_str());
		return false;
	}
	if (!xm_set(id)) return false;
	// the machine's own nvram, before anything reads it
	mac_copy_nv(name, id, ".cmos");
	mac_copy_nv(name, id, ".nvram");
	xm_load_nvram();

	std::ifstream ifile(path);
	if (!ifile.good()) {
		xlog(XLG_CONF, XLL_WARN, "profile '%s': no settings file, taking the machine as it ships", name.c_str());
		return true;
	}
	std::string line;
	int sect = PS_NONE;
	while (std::getline(ifile, line)) {
		size_t pos = line.find_first_of("#;");
		if (pos != std::string::npos) line.erase(pos);
		std::pair<std::string,std::string> spl = splitline(line);
		if (spl.second.empty() && !spl.first.empty() && (spl.first[0] == '[')) {
			if ((spl.first == "[MACHINE]") || (spl.first == "[GENERAL]")) sect = PS_MACHINE;
			else if (spl.first == "[ROMSET]") sect = PS_ROMSET;
			else if (spl.first == "[VIDEO]") sect = PS_VIDEO;
			else if (spl.first == "[SOUND]") sect = PS_SOUND;
			else if (spl.first == "[TAPE]") sect = PS_TAPE;
			else if (spl.first == "[DISK]") sect = PS_DISK;
			else if (spl.first == "[IDE]") sect = PS_IDE;
			else if (spl.first == "[INPUT]") sect = PS_INPUT;
			else if (spl.first == "[SDC]") sect = PS_SDC;
			else if (spl.first == "[SLOT]") sect = PS_SLOT;
			else if (spl.first == "[DEBUGA]") sect = PS_DEBUGA;
			else sect = PS_NONE;
			continue;
		}
		if (spl.first.empty()) continue;
		mac_set_old_key(sect, spl.first, spl.second);
	}
	mac_migrate_romset(id);
	if (!xm_set_layout(conf.layName)) xm_set_layout(LAY_DEFAULT);
	loadPalette();
	xlog(XLG_CONF, XLL_INFO, "profile '%s' migrated to machine '%s'; the old profiles/ is left as it is",
		name.c_str(), id.c_str());
	return true;
}
