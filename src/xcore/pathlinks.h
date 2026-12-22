#pragma once

#include <QString>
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

int path_leads(const QString& path, QString* where);
