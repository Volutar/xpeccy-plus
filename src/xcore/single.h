#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

// One running copy (conf.single) for a program and its settings folder. The copy that has the
// lock listens; a start with nothing but files to open hands them to it and ends. On macOS the
// system does this itself, and nothing here runs.

#define SINGLE_NAME	"xpeccy-single-"	// starts the names of the lock, the socket and the name file
#define SINGLE_HELLO	"xpeccy-plus 1"		// the running copy's first line: it is there, and speaks this

// what a command line asks for
struct xSingleArgs {
	bool own = false;	// more than files to open: a copy of its own
	bool listen = true;	// ...a windowed one, so files may be handed to it later
	QString confdir;	// --confdir, empty: the usual one
	int run = -1;		// --autostart 1, --no-autostart 0, -1: as Options says
	QList<QPair<int, QString>> files;	// the drive, the full path
	QByteArray token;	// of a start under Wayland: lets a window to the front, once
	std::shared_ptr<void> from;	// the start that brought them: ends once no copy of this is left
};

// the drive --disk names, 0..3 or a letter; -1: none
int single_drive(const QString& val);
// args: without the program's name
xSingleArgs single_args(const QStringList& args);

// set for the program an update starts: a copy of its own, whoever has the lock
#define SINGLE_RESTART	"XPECCY_RESTART"

// the user's own folder, where the lock is; empty: none
QString single_dir();
// Before anything else of a start. true: the running copy has opened the files, this one is to end.
// on: conf.single as that folder's config has it
bool single_start(const xSingleArgs& args, const QString& confdir, bool on);
// conf.single as it is now: take the lock, or wait for it, and listen; or let go
void single_apply(bool on);
// the window is closing: starts from now on are on their own
void single_closing(bool on);
// the program ends: starts whose files are not open yet go on by themselves
void single_stop();
// what other starts hand over, on the gui thread; what came before this is told at once
void single_on_files(std::function<void(const xSingleArgs&)> fn);
