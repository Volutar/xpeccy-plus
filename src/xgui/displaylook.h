#pragma once

// A look is what the Display list holds: a shader file, one of its presets, and the
// knobs turned on top. conf.vid.shader and conf.vid.shdPreset name the chosen one;
// the knobs turned are kept by look in shaders/values.conf of the config folder.

#include "shaderchain.h"

#include <QList>
#include <QMap>
#include <QString>

// the list's parts, in its order; a line stands between two
enum {
	LOOK_BASIC = 0,		// None, and the built-in files with knobs and no presets
	LOOK_PRESET,		// a file's own presets
	LOOK_USER,		// the user's presets
	LOOK_FILE,		// the other shader files
	LOOK_LEGACY		// the build's older shader files: a submenu, until the tube does all they did
};

struct xLook {
	int part = LOOK_BASIC;
	QString file;		// the shader's file; empty: None
	QString preset;		// a preset of the file, or a user's .preset by its file name; empty: the file as it is
	QString title;		// what the lists show
	bool user = false;	// the preset is a file of the user's
	bool operator==(const xLook& o) const {return (file == o.file) && (preset == o.preset);}
};

QList<xLook> look_list();
QString look_legacy_tip();				// what a Legacy item says of itself
QString look_flat_tip();				// ...and Flat screen
xLook look_current();
void look_choose(const xLook&);
bool look_has_knobs(const xLook&);		// its file has parameters
// the look loaded is an old one-pass file, with which no cabinet is drawn (set as the chain loads)
void look_set_old(bool);
bool look_old();
QString look_old_bezel();				// what the Bezel items say then

// the file's parameters and presets, read once and again when the file changes;
// NULL: no such file, or one that cannot be read
const xShdPreset* look_file(const QString& file);

// The look's own values: its preset's over the file's defaults...
xShdValues look_base(const xLook&);
// ...and with the knobs turned on top: what the chain is loaded with
xShdValues look_values(const xLook&);
float look_value(const xLook&, const QString& name);

// a knob turned: kept, unless it is back at the look's own value
void look_keep(const xLook&, const QString& name, float value);
void look_reset(const xLook&);			// every knob back
bool look_changed(const xLook&);		// a knob is turned
bool look_turned(const xLook&, const QString& name);	// this one is
void look_back(const xLook&, const QString& name);	// ...and is no more
float look_own(const xLook&, const QString& name);	// what it is back at: the look's own value

// the kept values as a whole, for a window that can be cancelled
typedef QMap<QString, QMap<QString, float> > xLookStore;
xLookStore look_store_take();
void look_store_put(const xLookStore&);
void look_store_save();				// to values.conf, if anything changed
void look_store_reload();			// the configuration is read again

// The look as it stands, as a preset of the user's: <name>.preset in the config's
// shaders folder; it becomes the chosen look. false: err says why
bool look_save_preset(const xLook&, const QString& name, QString* err);
// the title of the user's preset that one saved under this name would replace, or empty
QString look_preset_taken(const QString& name);
bool look_delete_preset(const xLook&);

// a shader file name of an older version in the config: the look it is now
void look_old_names();
