#include "pathlinks.h"

QString path_slashes(QString path) {
#ifdef _WIN32
	path.replace('\\', '/');
#endif
	return path;
}

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>

#include <QDir>
#include <QRegularExpression>
#include <QStringList>

#include <string.h>
#include <string>
#include <vector>

#include "../libxpeccy/filetypes/szx.h"

#ifndef IO_REPARSE_TAG_SYMLINK
#define IO_REPARSE_TAG_SYMLINK 0xA000000CL
#endif

#define PLK_HOPS	40		// links on one way; Windows itself follows 63

enum {
	LNK_NONE = 0,		// no link: a file, a folder
	LNK_TO,
	LNK_GONE,		// nothing there
	LNK_BAD,
};

static bool plk_gone(DWORD err) {
	switch (err) {
		case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_INVALID_NAME: case ERROR_BAD_PATHNAME:
		case ERROR_DIRECTORY: case ERROR_INVALID_DRIVE: case ERROR_NOT_READY:
			return true;
	}
	return false;
}

// one name, no link before its last part; rel: the target starts from the link's folder
static int plk_read(const QString& path, QString* to, bool* rel) {
	const std::wstring name = path_wide(path);
	HANDLE h = CreateFileW(name.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
	if (h == INVALID_HANDLE_VALUE) {
		if (plk_gone(GetLastError())) return LNK_GONE;
		// not ours to open: its folder says whether it is a link
		WIN32_FIND_DATAW fd;
		HANDLE f = FindFirstFileW(name.c_str(), &fd);
		if (f == INVALID_HANDLE_VALUE) return plk_gone(GetLastError()) ? LNK_GONE : LNK_BAD;
		FindClose(f);
		return ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(fd.dwReserved0)) ? LNK_BAD : LNK_NONE;
	}
	int res = LNK_BAD;
	BY_HANDLE_FILE_INFORMATION inf;
	if (GetFileInformationByHandle(h, &inf) && !(inf.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
		res = LNK_NONE;
	} else {
		std::vector<unsigned char> buf(MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
		DWORD len = 0;
		if (DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, NULL, 0, buf.data(), (DWORD)buf.size(), &len, NULL) && (len >= 8)) {
			// tag, length, 0, then the target's offset and length, the shown name's, a symlink's flags
			const unsigned tag = rd_dword(&buf[0]);
			const bool sym = (tag == IO_REPARSE_TAG_SYMLINK);
			if (sym || (tag == IO_REPARSE_TAG_MOUNT_POINT)) {
				const size_t names = sym ? 20 : 16;
				if (len >= names) {
					const size_t off = rd_word(&buf[8]), cnt = rd_word(&buf[10]);
					if (cnt && !(cnt & 1) && (names + off + cnt <= len)) {
						std::vector<wchar_t> txt(cnt / 2);
						memcpy(txt.data(), &buf[names + off], cnt);
						*to = path_slashes(QString::fromWCharArray(txt.data(), (int)txt.size()));
						*rel = sym && (buf[16] & 1);
						res = to->contains(QChar(0)) ? LNK_BAD : LNK_TO;
					}
				}
			} else if (!IsReparseTagNameSurrogate(tag)) {
				res = LNK_NONE;		// a file kept elsewhere by its driver (OneDrive), not a name for another
			}
		}
	}
	CloseHandle(h);
	return res;
}

// "C:/" or "//?/Volume{...}/", what no link is before
static int plk_root(const QString& name) {
	static const QRegularExpression root("^([a-z]:|//\\?/volume\\{[^/]*\\})/", QRegularExpression::CaseInsensitiveOption);
	return root.match(name).capturedLength();
}

// A name in the NT form ("/??/", which has a trigraph in it) or the "//?/" one as the plain name
// it stands for; a volume's stays "//?/Volume{...}/", and so does any other, no root of ours
static QString plk_plain(const QString& name) {
	if (!name.startsWith("/?\?/") && !name.startsWith("//?/")) return name;
	const QString rest = name.mid(4);
	if (rest.startsWith("unc/", Qt::CaseInsensitive)) return "//" + rest.mid(4);
	if ((rest.size() == 2) && (rest[1] == ':')) return rest + "/";
	return ((rest.size() > 2) && (rest[1] == ':') && plk_root(rest)) ? rest : "//?/" + rest;
}

std::wstring path_wide(const QString& path) {
	QString p = plk_plain(path_slashes(path));
	if (p.startsWith("//?/")) {
		p = QDir::cleanPath(p.mid(4));		// Qt 6 would take the "//?/" off, and no volume is found without
		if (!p.contains('/')) p += '/';
		return QDir::toNativeSeparators("//?/" + p).toStdWString();
	}
	p = QDir::toNativeSeparators(QDir::cleanPath(p));
	if (p.startsWith("\\\\")) p = "\\\\?\\UNC\\" + p.mid(2);
	else if ((p.size() > 2) && (p[1] == ':') && (p[2] == '\\')) p = "\\\\?\\" + p;
	return p.toStdWString();
}

// "//server/share/", what no link is before in a network name; 0 for one of another form
static int plk_share(const QString& name) {
	static const QRegularExpression share("^//[^/?.][^/]*/[^/]+(/|$)");
	return share.match(name).capturedLength();
}

// "..", "." and empty parts taken out; false: a ".." climbs over the root, out of a share if it is one
static bool plk_fold(QString* name, int root) {
	bool in = true;
	QStringList parts;
	for (const QString& one : name->mid(root).split('/')) {
		if (one == "..") {
			if (parts.isEmpty()) in = false;
			else parts.removeLast();
		} else if (!one.isEmpty() && (one != ".")) {
			parts.append(one);
		}
	}
	*name = name->left(root) + parts.join('/');
	return in;
}

int path_leads(const QString& path, QString* where, const std::function<bool(const QString&)>& enter, PathLinks* seen) {
	const QString given = path_slashes(path);
	QString name = plk_plain(given);
	*where = path;
	int root = 0;
	if (name.startsWith("//?/")) {
		if (!plk_root(name)) return enter ? PLK_BAD : PLK_HERE;		// "//?/GLOBALROOT/..." may be anything
	} else if (enter && name.startsWith("//")) {
		root = plk_share(name);
		if (root && !plk_fold(&name, root)) return PLK_BAD;
		*where = name;
		if (!root || !enter(name)) return PLK_NET;
	} else if (name.isEmpty() || name.startsWith("//")) {
		return PLK_HERE;
	} else if (name == given) {		// the other forms are taken as they are written
		const std::wstring raw = QDir::toNativeSeparators(name).toStdWString();
		std::vector<wchar_t> full(GetFullPathNameW(raw.c_str(), 0, NULL, NULL) + 1);
		const DWORD len = GetFullPathNameW(raw.c_str(), (DWORD)full.size(), full.data(), NULL);
		if (!len || (len >= full.size())) return PLK_HERE;
		name = path_slashes(QString::fromWCharArray(full.data(), (int)len));
	}
	int hops = 0;
	if (!root) root = plk_root(name);
	int pos = root;
	while (root && (pos < name.size())) {
		// a drive letter of the user's for a server is theirs, and asked nothing
		if ((pos == root) && !name.startsWith("//") && (GetDriveTypeW(QDir::toNativeSeparators(name.left(root)).toStdWString().c_str()) == DRIVE_REMOTE)) return PLK_HERE;
		int end = name.indexOf('/', pos);
		if (end < 0) end = name.size();
		if (end == pos) {
			pos++;
			continue;
		}
		const QString part = name.left(end);
		PathLink link = {LNK_NONE, QString(), false};
		if (seen && seen->contains(part)) {
			link = seen->value(part);
		} else {
			link.kind = plk_read(part, &link.to, &link.rel);
			if (seen) seen->insert(part, link);
		}
		if (link.kind == LNK_GONE) return PLK_HERE;
		if (link.kind == LNK_NONE) {
			pos = end + 1;
			continue;
		}
		if ((link.kind == LNK_BAD) || (++hops > PLK_HOPS)) return PLK_BAD;
		const QString rest = name.mid(end);
		QString to = link.to;
		if (link.rel) {
			to = (to.startsWith('/') ? name.left(root) : name.left(pos)) + to;
		}
		name = plk_plain(to + rest);
		root = plk_root(name);
		if (!root) {
			if (!name.startsWith("//") || name.startsWith("//?/") || name.startsWith("//./")) return PLK_BAD;
			*where = name;
			root = plk_share(name);
			if (!enter || !root) return PLK_NET;
			if (!plk_fold(&name, root)) return PLK_BAD;
			*where = name;
			if (!enter(name)) return PLK_NET;
		} else {
			plk_fold(&name, root);
		}
		pos = root;
	}
	return PLK_HERE;
}

#else

// a link here leads where the user's own mounts do: nothing is asked by a name alone
int path_leads(const QString& path, QString* where, const std::function<bool(const QString&)>&, PathLinks*) {
	*where = path;
	return PLK_HERE;
}

#endif
