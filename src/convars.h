#pragma once

#include <QString>
#include <QStringList>
#include <deque>
#include <functional>

// The settings by name, as the Console, the control port and scripts call them: group.name.
// config.conf keeps its own keys (xConVar::key); its reader and writer are config.cpp's

enum {
	CVT_YN = 0,
	CVT_INT,
	CVT_REAL,
	CVT_WORD,		// one of words, the setting is its number
	CVT_LIST,		// one of list(): files, or numbers with gaps
	CVT_TEXT
};

// what has to follow a change (MainWin::varApply), as Options' Apply does it
enum {
	CVA_NONE = 0,
	CVA_WINDOW,		// the window laid out again
	CVA_ZOOM,		// ...at the zoom's size
	CVA_BORDERLESS,		// these two set the value themselves
	CVA_MENUBAR,
	CVA_ONTOP,
	CVA_POINTER,
	CVA_TOOLBAR,
	CVA_ICONS,		// ...its icons' size too
	CVA_CRISP,
	CVA_PICTURE,		// a paused picture drawn again
	CVA_PALETTE,
	CVA_FILL,
	CVA_LOOK,
	CVA_KEYWIN,
	CVA_PADWIN,
	CVA_LIBRARY,
	CVA_IOSD,
	CVA_ACTIONS,		// the menus' and the toolbar's ticks
	CVA_TAPE,
	CVA_GUESTPAUSE,
	CVA_PORTS,
	CVA_ALL			// everything Options' Apply tells: styles, fonts, the Debugger
};

#define CVF_GUEST	1	// the machine's: a netplay guest cannot change it
#define CVF_LOCAL	2	// this computer's, as every folder and file: set in the Console alone, not by --exec, a script or
				// the port, as in xconf_import()
#define CVF_ANY		4	// CVT_LIST: other values too, set() looks at them
#define CVF_LOCK	8	// the emulation thread reads it: written under emu_lock (not where the setter takes it)

struct xConVar {
	QString name;
	QString key;		// "VIDEO scale": its section and key in config.conf
	QString help;
	int type = CVT_YN;
	double lo = 0;
	double hi = 0;
	const char* const* words = nullptr;		// CVT_WORD, up to a NULL
	const char* yes = nullptr;			// CVT_WORD: the word yes and on stand for, toggle's too
	std::function<QStringList()> list;
	std::function<double()> num;			// CVT_YN, INT, REAL, WORD
	std::function<void(double)> setNum;
	std::function<QString()> text;			// CVT_LIST, TEXT
	std::function<QString(const QString&)> setText;	// says why not, empty: set
	std::function<QString()> note;			// said after a change, empty: nothing
	int apply = CVA_NONE;
	int flags = 0;
};

const std::deque<xConVar>& cv_all();
const xConVar* cv_find(const QString& name);		// in any case
QString cv_value(const xConVar&);			// "" as it is: empty
QStringList cv_choices(const xConVar&);			// empty: a number or any text
QString cv_allowed(const xConVar&);			// in words: "0 to 100", "yes | no"
QString cv_unquoted(const QString&);			// without the quotes around it
// a value as typed made the setting's own spelling; false: not one of its
bool cv_read(const xConVar&, const QString& typed, QString* val);
QString cv_set(const xConVar&, const QString& val);	// cv_read's; says why not, empty: set. Applies nothing
