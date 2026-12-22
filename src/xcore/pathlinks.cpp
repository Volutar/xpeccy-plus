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
#define PLK_SURROGATE	0x20000000	// the tag's bit: stands for another name

enum {
	LNK_NONE = 0,		// no link: a file, a folder
	LNK_TO,
	LNK_GONE,		// nothing there
	LNK_BAD,
};

std::wstring path_wide(const QString& path) {
	QString p = QDir::toNativeSeparators(QDir::cleanPath(path));
	if (p.startsWith("\\\\") && !p.startsWith("\\\\?\\")) p = "\\\\?\\UNC\\" + p.mid(2);
	else if ((p.size() > 2) && (p[1] == ':') && (p[2] == '\\')) p = "\\\\?\\" + p;
	return p.toStdWString();
}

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
		return ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (fd.dwReserved0 & PLK_SURROGATE)) ? LNK_BAD : LNK_NONE;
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
			} else if (!(tag & PLK_SURROGATE)) {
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

int path_leads(const QString& path, QString* where) {
	QString name = path_slashes(path);
	*where = path;
	if (name.startsWith("//?/")) {
		name = name.mid(4);		// taken as it is written
	} else {
		if (name.isEmpty() || name.startsWith("//")) return PLK_HERE;
		const std::wstring raw = QDir::toNativeSeparators(name).toStdWString();
		std::vector<wchar_t> full(GetFullPathNameW(raw.c_str(), 0, NULL, NULL) + 1);
		const DWORD len = GetFullPathNameW(raw.c_str(), (DWORD)full.size(), full.data(), NULL);
		if (!len || (len >= full.size())) return PLK_HERE;
		name = path_slashes(QString::fromWCharArray(full.data(), (int)len));
	}
	int hops = 0;
	int root = plk_root(name);
	int pos = root;
	while (root && (pos < name.size())) {
		// a drive letter of the user's for a server is theirs, and asked nothing
		if ((pos == root) && (GetDriveTypeW(QDir::toNativeSeparators(name.left(root)).toStdWString().c_str()) == DRIVE_REMOTE)) return PLK_HERE;
		int end = name.indexOf('/', pos);
		if (end < 0) end = name.size();
		if (end == pos) {
			pos++;
			continue;
		}
		QString to;
		bool rel = false;
		const int kind = plk_read(name.left(end), &to, &rel);
		if (kind == LNK_GONE) return PLK_HERE;
		if (kind == LNK_NONE) {
			pos = end + 1;
			continue;
		}
		if ((kind == LNK_BAD) || (++hops > PLK_HOPS)) return PLK_BAD;
		const QString rest = name.mid(end);
		if (rel) {
			to = (to.startsWith('/') ? name.left(root) : name.left(pos)) + to;
		} else if (to.startsWith("/?\?/")) {	// the NT form ("??/" is a trigraph)
			to = to.mid(4);
			if (to.startsWith("unc/", Qt::CaseInsensitive)) to = "//" + to.mid(4);
			else if (to.startsWith("volume{", Qt::CaseInsensitive)) to = "//?/" + to;
		}
		name = to + rest;
		if ((name.size() == 2) && (name[1] == ':')) name += '/';
		root = plk_root(name);
		if (!root) {
			if (!name.startsWith("//") || name.startsWith("//?/") || name.startsWith("//./")) return PLK_BAD;
			*where = name;
			return PLK_NET;
		}
		QStringList parts;
		for (const QString& one : name.mid(root).split('/')) {
			if (one == "..") {
				if (!parts.isEmpty()) parts.removeLast();
			} else if (!one.isEmpty() && (one != ".")) {
				parts.append(one);
			}
		}
		name = name.left(root) + parts.join('/');
		pos = root;
	}
	return PLK_HERE;
}

#else

// a link here leads where the user's own mounts do: nothing is asked by a name alone
int path_leads(const QString& path, QString* where) {
	*where = path;
	return PLK_HERE;
}

#endif
