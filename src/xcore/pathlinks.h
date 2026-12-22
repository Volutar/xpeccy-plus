#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <functional>
#include <string>

// with "/" alone; Qt's own call takes a \\?\ off too
QString path_slashes(QString path);
#ifdef _WIN32
// for Windows' own calls: in the \\?\ form, which has no MAX_PATH
std::wstring path_wide(const QString& path);
// Each entry of a folder but "." and "..", until take says false. With a prefix, those Windows finds
// by it, short 8.3 names too
struct _WIN32_FIND_DATAW;
void path_each(const QString& dir, const QString& prefix, const std::function<bool(const QString& name, const _WIN32_FIND_DATAW& fd)>& take);
bool path_is_link(const _WIN32_FIND_DATAW& fd);		// a symbolic link, a junction or another name that stands for one
#endif
QString path_exact(const QString& path);	// for path_leads(): judged as written; else Windows' plain form drops the dot of "name."
// Neither goes through a link, or asks where a Windows shortcut leads as Qt does:
bool path_taken(const QString& path);		// something has that name, a link to nothing too
QStringList path_names(const QString& dir, bool hidden = true, int most = 0);	// a folder's, unsorted; most: no more than that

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
bool path_links_pass(PathLinks* seen);		// the links that ended a way as PLK_BAD taken for plain folders; false: none
