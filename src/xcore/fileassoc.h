#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Which files the system opens with this program when they are double-clicked. Per user, no
// admin rights. Windows: the registry's Software\Classes; Linux: the user's mimeapps.list and
// mime types. Not on macOS, where each type would bring a question of the system's own.

enum {
	FAG_SNAP = 0,
	FAG_TAPE,
	FAG_DISK,
	FAG_OTHER,
	FAG_SHARED,		// other programs' files too: never ticked by Select all
	FAG_COUNT
};

struct xFaType {
	const char* ext;
	const char* name;
	int group;
	const char* mime;	// Linux: its types, parted by ';'
	bool known;		// ...they are the system's: not defined by us
};

enum {
	FAS_NONE = 0,		// nothing opens it
	FAS_OURS,		// this program
	FAS_COPY,		// another copy of it, where is in prog
	FAS_OTHER,		// another program, its name is in prog
	FAS_ASKS		// Windows asks which one
};

struct xFaState {
	int kind = FAS_NONE;
	bool put = false;	// our entry for this very program is there
	bool chosen = false;	// Windows: the user's own choice, which no program may change
	bool fixed = false;	// Windows: it is this program, but not by our entry
	QString prog;
};

const QList<xFaType>& fa_types();
bool fa_able();
QList<xFaState> fa_states(const QList<xFaType>& types);
xFaState fa_state(const xFaType& type);
// what went wrong, empty: nothing
QString fa_apply(const QList<xFaType>& on, const QList<xFaType>& off);
// a program that is not there any more and that some format still opens with by our entry, but
// for those in skip; empty: none
QString fa_gone(const QStringList& skip = QStringList());
QString fa_repair(const QString& gone);		// its entries to this program
// Windows' page where the user changes a choice of their own
void fa_settings();

#ifdef _WIN32
// for tests: everything under this key of HKEY_CURRENT_USER, not where the system looks
void fa_test_root(const QString& key);
#endif
