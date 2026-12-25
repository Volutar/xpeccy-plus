#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#if defined(_WIN32)
#if !defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0600)
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600		// GetFinalPathNameByHandle
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "defines.h"
#include "fileout.h"
#include "filetypes/filetypes.h"

#define FOUT_NAMES	20	// names tried for the file beside: others may be left by a crash

void (*fout_hook)(FILE*) = NULL;
int x_media_failed = 0;

#if defined(_WIN32)

typedef wchar_t fchar;

static int fo_full(DWORD err) {
	return (err == ERROR_DISK_FULL) || (err == ERROR_HANDLE_DISK_FULL);
}

// The file's own path: a link's is its target's, NULL when it cannot be told
static fchar* fo_final(HANDLE h) {
	DWORD len = GetFinalPathNameByHandleW(h, NULL, 0, FILE_NAME_NORMALIZED);
	fchar* res = len ? (fchar*)malloc((len + 1) * sizeof(fchar)) : NULL;
	if (res && !GetFinalPathNameByHandleW(h, res, len + 1, FILE_NAME_NORMALIZED)) {
		free(res);
		res = NULL;
	}
	return res;
}

static FILE* fo_stream(HANDLE h, int flags) {
	int fd = _open_osfhandle((intptr_t)h, (flags & FOUT_TEXT) ? _O_TEXT : _O_BINARY);
	if (fd < 0) {
		CloseHandle(h);
		return NULL;
	}
	FILE* file = _fdopen(fd, (flags & FOUT_TEXT) ? "w" : "wb");
	if (!file) _close(fd);
	return file;
}

static FILE* fo_begin(xFileOut* out, const char* name) {
	const UINT page = (out->flags & FOUT_UTF8) ? CP_UTF8 : CP_ACP;
	int len = MultiByteToWideChar(page, 0, name, -1, NULL, 0);
	fchar* path = (len > 0) ? (fchar*)malloc(len * sizeof(fchar)) : NULL;
	if (!path) return NULL;
	MultiByteToWideChar(page, 0, name, -1, path, len);
	out->path = path;
	int beside = 1;
	// what is there must take writes, as it would in place
	HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h != INVALID_HANDLE_VALUE) {
		if (GetFileType(h) != FILE_TYPE_DISK) {
			beside = 0;
		} else if (GetFileAttributesW(path) & FILE_ATTRIBUTE_REPARSE_POINT) {
			fchar* to = fo_final(h);
			if (to) {
				free(path);
				out->path = path = to;
			} else {
				beside = 0;
			}
		}
		CloseHandle(h);
	} else {
		if (GetLastError() != ERROR_FILE_NOT_FOUND) return NULL;
		if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) beside = 0;	// a link to nothing: what it names is made
	}
	size_t max = wcslen(path) + 16;
	fchar* part = beside ? (fchar*)malloc(max * sizeof(fchar)) : NULL;
	for (int i = 1; part && (i <= FOUT_NAMES); i++) {
		if (i == 1) _snwprintf(part, max, L"%ls.part", path);
		else _snwprintf(part, max, L"%ls.%i.part", path, i);
		h = CreateFileW(part, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
		if (h != INVALID_HANDLE_VALUE) {
			out->part = part;
			return fo_stream(h, out->flags);
		}
		DWORD err = GetLastError();
		if (err == ERROR_FILE_EXISTS) continue;
		if (fo_full(err)) {
			out->err = ERR_CANT_WRITE;
			free(part);
			return NULL;
		}
		break;
	}
	free(part);
	// a folder that takes no new files, or no longer names
	return _wfopen(path, (out->flags & FOUT_TEXT) ? L"w" : L"wb");
}

static int fo_sync(FILE* file) {
	if (FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file)))) return 1;
	DWORD err = GetLastError();		// a file system or a device that knows no such thing
	return (err == ERROR_INVALID_FUNCTION) || (err == ERROR_NOT_SUPPORTED) || (err == ERROR_INVALID_HANDLE);
}

static int fo_swap(const fchar* part, const fchar* path) {
	for (int i = 0; i < 10; i++) {		// an antivirus or an indexer may hold either for a moment
		if (i) Sleep(20);
		// keeps the old file's attributes and rights; not every file system has it
		if ((GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) && ReplaceFileW(path, part, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL))
			return 1;
		if (MoveFileExW(part, path, MOVEFILE_REPLACE_EXISTING)) return 1;
		DWORD err = GetLastError();
		if ((err != ERROR_ACCESS_DENIED) && (err != ERROR_SHARING_VIOLATION) && (err != ERROR_LOCK_VIOLATION)) break;
	}
	return 0;
}

static void fo_remove(const fchar* path) {
	_wremove(path);
}

#else

typedef char fchar;

static int fo_full(int err) {
	return (err == ENOSPC) || (err == EDQUOT);
}

static FILE* fo_begin(xFileOut* out, const char* name) {
	const char* mode = (out->flags & FOUT_TEXT) ? "w" : "wb";
	struct stat st;
	int there = !stat(name, &st);
	int link = !there && !lstat(name, &st);		// to nothing: what it names is made
	char* path = there ? realpath(name, NULL) : NULL;
	if (!path) path = strdup(name);
	if (!path) return NULL;
	out->path = path;
	if (there && access(path, W_OK)) return NULL;	// must take writes, as it would in place
	size_t max = strlen(path) + 16;
	char* part = ((there && !S_ISREG(st.st_mode)) || link) ? NULL : (char*)malloc(max);
	for (int i = 1; part && (i <= FOUT_NAMES); i++) {
		if (i == 1) snprintf(part, max, "%s.part", path);
		else snprintf(part, max, "%s.%i.part", path, i);
		int fd = open(part, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
		if (fd >= 0) {
			if (there) {		// the owner first: it clears bits of the mode
				if (fchown(fd, st.st_uid, st.st_gid)) errno = 0;
				if (fchmod(fd, st.st_mode & 07777)) errno = 0;
			}
			out->part = part;
			FILE* file = fdopen(fd, mode);
			if (!file) close(fd);
			return file;
		}
		if (errno == EEXIST) continue;
		if (fo_full(errno)) {
			out->err = ERR_CANT_WRITE;
			free(part);
			return NULL;
		}
		break;
	}
	free(part);
	// a folder that takes no new files, or no longer names
	return fopen(path, mode);
}

static int fo_sync(FILE* file) {
	if (!fsync(fileno(file))) return 1;
	return (errno == EINVAL) || (errno == ENOTSUP) || (errno == ENOSYS);	// a file system that knows no such thing
}

static int fo_swap(const fchar* part, const fchar* path) {
	return !rename(part, path);
}

static void fo_remove(const fchar* path) {
	remove(path);
}

#endif

static void fo_free(xFileOut* out) {
	free(out->path);
	free(out->part);
	out->file = NULL;
	out->path = NULL;
	out->part = NULL;
}

FILE* fout_open(xFileOut* out, const char* name, int flags) {
	memset(out, 0, sizeof(xFileOut));
	out->flags = flags;
	out->err = ERR_CANT_OPEN;
	out->file = fo_begin(out, name);
	if (out->file) {
		out->err = ERR_OK;
		if (fout_hook) fout_hook(out->file);
	} else {
		if (out->part) fo_remove((fchar*)out->part);
		fo_free(out);
	}
	return out->file;
}

int fout_close(xFileOut* out) {
	int ok = !ferror(out->file) && !fflush(out->file);
	if (ok && (out->flags & FOUT_SYNC)) ok = fo_sync(out->file);
	if (fclose(out->file)) ok = 0;
	if (out->part) {
		if (ok) ok = fo_swap((fchar*)out->part, (fchar*)out->path);
		if (!ok) fo_remove((fchar*)out->part);
	}
	fo_free(out);
	return ok ? ERR_OK : ERR_CANT_WRITE;
}

void fout_drop(xFileOut* out) {
	fclose(out->file);
	if (out->part) fo_remove((fchar*)out->part);
	fo_free(out);
}

int fout_put(const char* name, const void* data, size_t len, int flags) {
	xFileOut out;
	if (!fout_open(&out, name, flags)) return out.err;
	fwrite(data, 1, len, out.file);
	return fout_close(&out);
}

int x_sector_put(FILE* file, long long pos, const void* data, size_t len) {
	int ok = !x_fseek(file, pos, SEEK_SET) && (fwrite(data, 1, len, file) == len) && !fflush(file);
	if (!ok) clearerr(file);
	return ok;
}
