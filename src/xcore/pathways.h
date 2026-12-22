#pragma once

#include "pathlinks.h"

#include <QStringList>

// Names the program makes itself, from one the user picked: which of them may be looked at. A way
// may lead to this computer, to a share the picked name is on or goes through, and to one the user
// goes to (szx_net_shares). Past a link on the picked one's own way that cannot be read, names go as
// it did. For one listing or one lookup: what is read on a way is kept. On any thread but the
// dialog's lister, which is not to wait for the emulation and has a copy of the shares (dlglinks.cpp)
class PathWays {
public:
	// exact: names are opened as written too (path_exact)
	explicit PathWays(const QString& picked, const std::function<QStringList()>& known = nullptr, bool exact = false);
	bool away(const QString& path);		// to another share, or by a link that cannot be read; path is not looked at
	bool leftOut(const QString& path);	// ...and said in the log, once a run
	const QString& picked() const {return from;}
	QString where();			// the last network name on the way to the picked one; a local one: itself
	QStringList taken() const {return used;}	// the shares ways were let into
private:
	bool enter(const QString& name);
	void walk();
	int leads(const QString& path);

	QString from, last;
	QStringList shares;			// on the way to the picked one, then the user's too
	QStringList used;
	std::function<QStringList()> user;
	PathLinks seen;
	bool asIs, walked = false, asked = false;
};

// one name of that kind
bool path_left_out(const QString& picked, const QString& path);
// a name to offer in a save dialog, which looks it up: its folder alone when it leads away
QString path_offer(const QString& path);
