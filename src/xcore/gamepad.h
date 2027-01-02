#pragma once

#include <cstdio>
#include <string>
#include <QMap>
#include <QObject>
#include <QKeySequence>
#include <QStringList>
#include <SDL_joystick.h>
#include <SDL_gamecontroller.h>

// joystick

// use QKeySequence to bind gamepad to pc keyboard, instead of single key
#define USE_SEQ_BIND 1

// What a map entry is bound to on the pad. The first three are raw SDL
// joystick numbers, which differ from pad to pad and from one platform to
// the next; the last two are SDL's normalized layout (A/B/X/Y, d-pad,
// sticks, triggers) and mean the same thing everywhere.
enum {
	JOY_NONE = 0,
	JOY_AXIS,
	JOY_BUTTON,
	JOY_HAT,
	JOY_CBUTTON,		// SDL_CONTROLLER_BUTTON_*
	JOY_CAXIS,		// SDL_CONTROLLER_AXIS_*
	JOY_KEY,		// a host key, num is its XKEY_*
	JOY_VDIR		// "Gamepad up": a direction on whatever the pad has for it, num is PR_*
};

enum {
	JMAP_NONE = 0,
	JMAP_KEY,
	JMAP_JOY,
	JMAP_JOYB,
	JMAP_MOUSE,
	JMAP_CUT,		// an emulator action, dir is its XCUT_*
	JMAP_ZX,		// a Spectrum key, dir is its char in the keymap's zxKey terms
	JMAP_VJOY		// the player's joystick, whichever it is: dir is XJ_*, pressed as that row
};

typedef struct xJoyMapEntry {
	int type = JOY_NONE;	// axis/button
	int num = 0;		// number of axis/button
	int state = 0;		// -x/+x for axis, 0/x for button
	int dev = JMAP_NONE;	// device for action JMAP_*
#if USE_SEQ_BIND
	QKeySequence seq;	// key sequence to activate
#else
	int key;		// key XKEY_* for keyboard
#endif
	int dir = 0;		// XJ_* for kempston
	int stick = 0;		// KBD_STICK_*: a joystick scheme's key, which a socket or an interface presses
	int rps = 0;		// pressed now: the output, which turbo flips
	int held = 0;		// the input is down
	int rpt = 0;		// turbo, presses a second (0 = none)
	int cnt = 0;		// turbo phase, see repTick()
} xJoyMapEntry;

bool pad_same_binding(const xJoyMapEntry&, const xJoyMapEntry&);	// the same input pressing the same thing

// The joystick a player's joystick rows stand for. Changing it changes what
// they press, never what presses them.
enum {
	GPS_KEMPSTON = 0,	// Fire 2..4 too when the machine's Kempston has them
	GPS_KEMPSTON2,		// port 55; the Next's right connector
	GPS_FULLER,		// port 127
	GPS_SINCLAIR1,		// Interface 2, keys 6-0
	GPS_SINCLAIR2,		// Interface 2, keys 1-5
	GPS_CURSOR,		// keys 5-8 and 0
	GPS_QAOP,		// fire on Space
	GPS_QAOPM,		// fire on M
	GPS_CUSTOM,		// Spectrum keys of the user's own
	GPS_COUNT
};

#define PRESET_MAX 8

// where a change to a game's table goes, once the user has said
enum {
	GE_ASK = 0,
	GE_FILE,		// into the game's .pad
	GE_NOW			// nowhere: it lasts until the next image
};

// the host keyboard as a player's device, in the two layouts it comes in
enum {
	GPK_NONE = 0,
	GPK_ARROWS,		// arrows and Ctrl
	GPK_WASD		// WASD and Space
};

// Which pad it is: what its buttons are called, and the Next's defaults. Worked out
// where the pad gives itself away, see padLooksSix(), and the player's to change
enum {
	GPL_XBOX = 0,
	GPL_SIX,		// A B C and X Y Z, as Sega's: each presses its own letter
	GPL_COUNT
};

// the joystick rows, in this order; extra rows follow them
enum {
	PR_UP = 0,
	PR_DOWN,
	PR_LEFT,
	PR_RIGHT,
	PR_FIRE,
	PR_FIRE2,		// an 8-button Kempston only
	PR_FIRE3,
	PR_FIRE4,
	PR_X,			// the ZX Spectrum Next only
	PR_Y,
	PR_Z,
	PR_MODE,
	PR_JOY
};

const char* pad_scheme_key(int);		// config word
const char* pad_scheme_name(int);		// what the gui says
bool pad_scheme_kempston(int);			// the first Kempston or the second
bool pad_joy2_on();				// the running machine has a second Kempston
bool pad_scheme_on(int);			// the running machine has it: a second Kempston, a Fuller
int pad_scheme_kind(int);			// the joystick: both Kempstons are one, both QAOPs too
const char* pad_kbd_key(int);			// GPK_* as config.conf has it, "" for none
int pad_kbd_find(const QString&);		// GPK_NONE if the word is not one
const char* pad_kbd_name(int);			// what the gui says
extern const char* pad_layout_key[];		// GPL_* as config.conf has it
bool pad_next();				// the machine is a ZX Spectrum Next: two connectors of twelve lines
QString pad_game_file(const QString&);		// an image's own .pad: beside it, with its name
QString pad_key_name(int);			// a host key, XKEY_*, as the gui says it
const char* pad_role_name(int, bool next = false);	// Up, Down...; next: as the Next's pad has them
int pad_role_xj(int);				// XJ_* of a row
int pad_role_bit(const char*);			// XJ_* of a row by its config word (up, fire2...), 0 if none
const char* pad_role_word(int mask);		// ...and the word of the first row in a mask, NULL if none
QString pad_zx_name(int);			// a Spectrum key, JMAP_ZX's dir
const char* pad_zx_keys();			// all forty of them, in the order of the keyboard
QString pad_zx_ext_name(int);			// what Caps Shift and this key make, empty if nothing
const char* pad_zx_ext_keys();			// the keys that make something with Caps Shift

// One row of a player's table: what the Spectrum gets, and what presses it.
// A joystick row takes its target from the joystick, and its inputs are the
// defaults until the user picks others; an extra row has both of its own.
class xPadRow {
	public:
		QList<xJoyMapEntry> tgt;	// an extra row's targets; a joystick row's on Custom
		QList<xJoyMapEntry> pad;	// the pad inputs
		QList<xJoyMapEntry> key;	// the host keys
		bool padDef = true;		// a joystick row on its default pad inputs
		bool keyDef = true;		// ...and keys
		bool rapid = false;		// turbo: repeats while held, at the player's rate (turbo is a macro in fdc.h)
};

enum {
	GPBACKEND_NONE = 0,
	GPBACKEND_SDL,
	GPBACKEND_QT
};

// How a remembered pad is told apart from another one of the same model.
// Every pad of a model shares one guid, so this is what picks between two
// of them - best first, and which one was available is recorded in the
// config so the next run does not silently change its mind.
enum {
	GPD_NONE = 0,		// guid alone
	GPD_ORD,		// nth device with this guid, in SDL's order
	GPD_PATH,		// os device path: holds while the pad stays in one port
	GPD_SERIAL		// device serial: holds for good, but few pads report one
};

// What is remembered about a pad so it can be found again. guid is SDL's
// device guid - the same key gamecontrollerdb.txt is indexed by.
class xPadId {
	public:
		QString guid;
		QString disc;		// serial or path, per dtype
		QString name;		// for display only
		int dtype = GPD_NONE;
		int ord = 0;		// 1-based, for GPD_ORD
		bool false360 = false;	// a 360 pad by its guid, an M30 by its USB maker

		bool isEmpty() const;
		bool sameAs(const xPadId&) const;
		QString toConfig() const;
		QString kindName() const;	// name, and that it is a six-button pad where the name does not say
		QString title() const;		// that for the gui, with the twin marker
		QString keyName() const;	// which key tells this one from its twins
		static xPadId fromConfig(QString);
};

// A device SDL can see right now. index is only good until the device list
// changes, which is why nothing outside a rescan holds on to it.
class xPadDev {
	public:
		xPadId id;
		QString label;		// how the gui names it, one of a kind in the list
		int index = -1;
		int player = -1;	// host's player number, -1 when it will not say
		bool ctrl = false;	// SDL knows a controller layout for it
};

class xGamepad : public QObject {
	Q_OBJECT
	public:
		xGamepad(QObject* = nullptr);
		~xGamepad();
		void openDev(const xPadDev&);
		void close();
		int isOpened();
		int getId();
		int isController();
		void setDeadZone(int);
		int deadZone();
		void setDeadPercent(int);	// ...as the windows show it
		int deadPercent();		// the nearest
		QString name();			// name of the open pad, empty if there is none
		xPadId padId();			// what is remembered, open or not
		void setPadId(const xPadId&);
		static QString getButtonName(int);
		static QString getEntryName(const xJoyMapEntry&, int lay);	// named as on the pad
		static QString getTargetName(const xJoyMapEntry&);
		static QList<xPadDev> devList();
		void update();

		// the player plays from the host keyboard instead of a pad
		bool isKeyboard();
		int keyboard();			// GPK_*
		void setKeyboard(int);
		bool isLive();			// a pad open, or the keyboard
		QString deviceName();		// for the user, with why it does not work if it does not
		bool asController();		// bound by name: open as one, or a model SDL knows
		bool inUse();			// a device picked, plugged in or not
		bool bindable(int);		// a JOY_* worth binding: a hat comes as buttons, a known pad by name
		int slot = 0;			// 0 or 1: which player, for the log

		// what the player's inputs do now
		int mapSize();
		xJoyMapEntry mapItem(int);
		QStringList whatDoes(int, int, int);	// targets of one input, for the gui
		bool drives(int);		// XJ_KEMPSTON, XJ_KEMPSTON2 or XJ_FULLER: plays it
		bool presses(int dev, int dir);		// a binding held now presses this JMAP_* target
		bool bindsKey(int);
		QList<xJoyMapEntry> dropHeld();		// let go of everything held: the releases
		QList<xJoyMapEntry> takeChanges();	// presses (rps) and releases a rebuild owes the machine

		// the table
		int scheme();			// the joystick played
		int schemePicked();		// ...and the one picked, even a second Kempston the machine does not have
		void setScheme(int);
		int turboRate();		// presses a second
		void setTurboRate(int);
		int rowCount();
		bool rowShown(int);		// Fire 2..4 only where the Kempston has them, X Y Z MODE on the Next
		int layout();			// GPL_*
		bool known() const {return scptr != nullptr;}	// SDL has its buttons by name
		void setLayout(int);
		bool pickLayout(int);		// ...by the player: kept for the model; false: no pad picked
		void rebuild();			// again: the machine's Kempston changed
		xPadRow row(int);
		void setRow(int, const xPadRow&);	// -1 adds an extra row
		void delRow(int);
		void resetRows();			// the joystick's defaults, no extra rows
		QList<xJoyMapEntry> rowInputs(int);	// what presses it, with the device in use
		QList<xJoyMapEntry> liveInputs(int);	// ...less what another row has taken
		static QList<xJoyMapEntry> inputChoices(bool);	// every input there is to bind, by name or not
		QString heldText();			// what is held now and what it presses, for the gui
		QList<xJoyMapEntry> rowTargets(int);	// what it presses
		QList<xJoyMapEntry> defInputs(int, bool keys);
		QList<xJoyMapEntry> aliasInputs(int);	// what "Gamepad up" is on this pad
		QString rowName(int);
		QString schemeName(int);		// a GPS_* as the gui names it: Custom with its keys
		QString schemeName();			// the one in use
		static QString targetsName(const QList<xJoyMapEntry>&);
		static QString inputsName(const QList<xJoyMapEntry>&, int lay);

		// config.conf: "<prefix>.<name> = <value>"; a .pad file is the same
		// lines with no prefix
		bool loadConf(const std::string&, const std::string&);
		QStringList confLines();		// the table as "name = value", no prefix
		void setConfLines(const QStringList&);
		bool mergeFile(const QString&);		// a game's file over this table: what it names wins
		bool saveFile(const QString&);
		bool loadFile(const QString&);
		void importMap(const QString&);		// a .pad from before the table

		QList<xJoyMapEntry> scanMap(int, int, int);
		QList<xJoyMapEntry> repTick(int);	// turbo, ms since the last call
		void mouseSpeed(int, double*, double*);	// dots a second the inputs held move the mouse, ms since the last call
	signals:
		// type is JOY_*, num the button/axis/hat number, state its value
		void inputChanged(int, int, int);
	private:
		int id;
		int dead;
		xPadId pid;
		int kbd;				// GPK_*
		bool ctrl;				// bound by controller names, see padIsCtrl()
		int scm;				// GPS_*
		int lay;				// GPL_*
		int trate;				// turbo, presses a second
		QList<xPadRow> rows;			// PR_JOY joystick rows, then the extras
		QList<xJoyMapEntry> map;		// what is in effect, see rebuild()
		QList<xJoyMapEntry> changes;		// see takeChanges()
		QMap<int, QMap<int, int> > jState;	// last value handed out, per type and number
		QMap<int, int> hatPrev;			// last hat value scanMap acted on
		int mouseMs = 0;			// how long the mouse has been moving, for its speed
		double axisLevel(const xJoyMapEntry&);	// how far an input is pushed, 0..1
		SDL_Joystick* sjptr;
		SDL_GameController* scptr;
		void emitChanged(int, int, int);
		bool rowOnDefaults(int);
		QList<xJoyMapEntry> customTargets(int);
		QList<xJoyMapEntry> flatInputs(const QList<xJoyMapEntry>&);	// aliases opened up
};

class xGamepadController : public QObject {
	Q_OBJECT
	public:
		xGamepadController(QObject* = nullptr);
		void rescan();
		xGamepad* gpada;
		xGamepad* gpadb;
		bool presses(int dev, int dir);		// either player, as in xGamepad
		bool bindsKey(int);
		// A game's own table for player 1: <image>.pad beside the image, in
		// effect until the next image, with the player's own kept meanwhile.
		bool gameOn = true;			// the option
		QString gameFile;			// the .pad in effect, empty for none
		int gameEdit = 0;			// GE_*: where a change to it goes
		bool gameImage(const QString&);		// an image was opened: true if player 1's table changed
		void gameKeep();			// the game's table becomes the player's own
		bool gameRevert();			// the player's own table back, the game's dropped: true if one was on
		bool gameChanged();			// player 1's table is not the one the game's file gave
		void gameUndo();			// ...and back to that one
		QStringList tableLines(int);		// what config.conf keeps for a player
		bool gameSave(const QString&);		// player 1's table as a game's file: without the player's own rows
		// Presets: the .pad files loaded or saved by hand, the PRESET_MAX used
		// last. A game's own, picked up with its image, is not one.
		QStringList presets;			// newest first
		void presetUsed(const QString&);
		QStringList presetList();		// the ones still there, by name
		bool presetLoad(xGamepad*, const QString&);
		bool presetIs(const QStringList&, const QString&);	// a table's confLines() are what the file says
		QStringList seen;		// guids of the pads met so far, see newPad
		QMap<QString, int> kinds;	// GPL_* the player picked, by padKindKey()
		int kindOf(const xPadId&);	// that, or what the pad says of itself
	signals:
		void devicesChanged();
		void newPad(int);		// a model never met before took slot 0/1
		void padOn(int);		// slot 0/1 has its own pad again: plugged in or woken up
		void padOff(int);		// slot 0/1 lost its pad: pulled out or gone to sleep
	protected:
		void timerEvent(QTimerEvent*);
	private:
		QStringList gameOwn;			// player 1's own table while a game's is in effect
		QStringList gameLines;			// what the game's file said, as confLines() has it
		QStringList gameStart;			// player 1's table as the game's file left it
		QString gameBeside;			// the open image's own .pad, there or not: never a preset
		void meetNew(const QList<xPadDev>&, const int*);
		int pollId = 0;				// the timer, and its period
		int pollMs = 0;
		void pollEvery(int);
};

// The mouse the pads move: the gui sets its speed as it reads them, the
// emulation takes it a frame at a time (dots moved in a frame of that many ns).
void pad_mouse_set(double vx, double vy);
void pad_mouse_frame(int ns, int* dx, int* dy);

// gamecontrollerdb.txt, if the user dropped one in the config dir
void padLoadControllerDb();
void padLogSdl();

// the key a key event is about, as the keymap counts keys (XKEY_*)
class QKeyEvent;
int pad_key_id(QKeyEvent*);
