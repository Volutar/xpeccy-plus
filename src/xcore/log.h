#pragma once

#include <QString>
#include <QStringList>

#include <stdio.h>
#include <string>

#include "../libxpeccy/xlog.h"

// The app side of the log: where the file goes, what the header says, and the
// bridge that puts Qt's own messages into the same stream. The core half is
// libxpeccy/xlog.h.

// conf.log.grp[]: the group has not been set apart, it follows conf.log.level
#define XLOG_FOLLOW	(-1)

void log_init();		// as early as main can call it
void log_done();

// parse one argument, the way main's own loop does it: arg is the switch, n
// already points at what follows it and moves on when a value is eaten.
// Returns false when the argument is not ours. Safe to run twice.
bool log_arg(const char* arg, int& n, int ac, char** av);

// open or close the file and push the levels into the core. Called after the
// config is read and again whenever the options change it.
void log_apply();
void log_started();		// the start is over: the Console gets warnings alone from here

// Drop what the command line asked for. conf.log then means exactly what the
// config file and the options page hold, which is what log_save writes - so a
// --log meant for one run never turns the log on for good.
void log_args_clear();
// one of conf.log set by name: its switch of the command line gives way, the others stay
enum {LOGC_ENABLED = 0, LOGC_CONSOLE, LOGC_LEVEL, LOGC_GROUPS, LOGC_DIR};
void log_conf_changed(int what);

// the [LOG] section, both halves in one place
void log_save(FILE* file);
bool log_load(const std::string& key, const char* val, bool flag);

QString log_dir();			// where the log file goes
QString log_file();			// the open one, empty when there is none
// a file of another kind where the log would go, named after the log with suffix
FILE* log_open_beside(const char* suffix, QString* path);

// "video:debug,net:off": every group named here is set apart from the base
// level, everything else follows it
void log_groups_set(const QString& spec);
QString log_groups_text();		// ...as set, the same way

// the build, the start, the system and the libraries, a line each: the log's header and `info`
QStringList log_about();
