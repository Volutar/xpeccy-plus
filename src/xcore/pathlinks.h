#pragma once

#include <QHash>
#include <QString>
#include <functional>
#include <string>

// with "/" alone; Qt's own call takes a \\?\ off too
QString path_slashes(QString path);
#ifdef _WIN32
// for Windows' own calls: in the \\?\ form, which has no MAX_PATH
std::wstring path_wide(const QString& path);
#endif

// Where a name leads through the symbolic links and junctions on its way. Each is read, not
// followed.
enum {
	PLK_HERE = 0,		// to this computer, or nowhere; or it is a network name itself
	PLK_NET,		// to a name on another computer: where
	PLK_BAD,		// a link that cannot be read or is of a kind not known, or too many of them
};

// What was read at each name, for several ways walked at one time: none is read twice
struct PathLink {
	int kind;
	QString to;
	bool rel;		// to: from the link's folder
};
typedef QHash<QString, PathLink> PathLinks;

// The way ends at the first network name. With enter, only at one it says no to: past the others
// the server is asked, as a link kept on it may lead to another computer
int path_leads(const QString& path, QString* where, const std::function<bool(const QString&)>& enter = nullptr,
	PathLinks* seen = nullptr);
