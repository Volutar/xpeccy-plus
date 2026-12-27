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
#if defined(__linux__)
#include <sys/xattr.h>
#endif

#include "defines.h"
#include "fileout.h"
#include "filetypes/filetypes.h"
#include "xlog.h"

#define FOUT_NAMES	20	// names tried for the file beside: others may be left by a crash

void (*fout_hook)(FILE*) = NULL;
void (*x_image_closing)(FILE*, unsigned) = NULL;
int x_media_failed = 0;

#if defined(_WIN32)

typedef wchar_t fchar;

static int fo_there(const fchar* path) {
	return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static int fo_full(DWORD err) {
	return (err == ERROR_DISK_FULL) || (err == ERROR_HANDLE_DISK_FULL);
}

// Some folders let files be made but not deleted, and a .part would stay there for good.
// 1: this one can be deleted. 0: it cannot, and is removed through the handle that made it
static int fo_goes(HANDLE h, const fchar* part) {
	HANDLE d = CreateFileW(part, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
	if (d != INVALID_HANDLE_VALUE) {
		CloseHandle(d);
		return 1;
	}
	if (GetLastError() != ERROR_ACCESS_DENIED) return 1;
	FILE_DISPOSITION_INFO inf = {TRUE};
	SetFileInformationByHandle(h, FileDispositionInfo, &inf, sizeof(inf));
	return 0;
}

// Past MAX_PATH, the file beside it counted, only a full path written \\?\ is taken. All that
// follows asks and opens this one string
static fchar* fo_long(fchar* path) {
	DWORD len = GetFullPathNameW(path, 0, NULL, NULL);
	if ((len + 16 < MAX_PATH) || !wcsncmp(path, L"\\\\?\\", 4)) return path;
	fchar* full = (fchar*)malloc((len + 8) * sizeof(fchar));
	if (!full) return path;
	fchar* at = full + 6;		// so that \\?\UNC\ takes the place of its two slashes
	if (!GetFullPathNameW(path, len, at, NULL) || !wcsncmp(at, L"\\\\.\\", 4)) {
		free(full);
		return path;
	}
	if (!wcsncmp(at, L"\\\\", 2)) {		// \\server\share\... is written \\?\UNC\server\share\...
		memcpy(full, L"\\\\?\\UNC\\", 8 * sizeof(fchar));
	} else {
		memcpy(full, L"\\\\?\\", 4 * sizeof(fchar));
		memmove(full + 4, at, (wcslen(at) + 1) * sizeof(fchar));
	}
	free(path);
	return full;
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
	FILE* file = _fdopen(fd, (flags & FOUT_TEXT) ? "w" : (flags & FOUT_BACK) ? "w+b" : "wb");
	if (!file) _close(fd);
	return file;
}

// a new file, only if the name is still nobody's: not another's file, not one a link leads to
static FILE* fo_make(const fchar* path, int flags) {
	HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
	return (h == INVALID_HANDLE_VALUE) ? NULL : fo_stream(h, flags);
}

static FILE* fo_begin(xFileOut* out, const char* name) {
	const UINT page = (out->flags & FOUT_UTF8) ? CP_UTF8 : CP_ACP;
	int len = MultiByteToWideChar(page, 0, name, -1, NULL, 0);
	fchar* path = (len > 0) ? (fchar*)malloc(len * sizeof(fchar)) : NULL;
	if (!path) return NULL;
	MultiByteToWideChar(page, 0, name, -1, path, len);
	// a name in the system's code page is the core's, which cannot read such a path back
	if (out->flags & FOUT_UTF8) path = fo_long(path);
	out->path = path;
	int beside = 1;
	// what is there must take writes, as it would in place
	HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h != INVALID_HANDLE_VALUE) {
		BY_HANDLE_FILE_INFORMATION inf;
		out->there = (GetFileType(h) == FILE_TYPE_DISK);
		// one file under several names stays one
		if (out->there && GetFileInformationByHandle(h, &inf) && (inf.nNumberOfLinks > 1)) out->over = 1;
		if (!out->there) {
			beside = 0;
		} else if (GetFileAttributesW(path) & FILE_ATTRIBUTE_REPARSE_POINT) {
			fchar* to = fo_final(h);
			if (to) {
				free(path);
				out->path = path = to;
			} else {
				out->over = 1;
			}
		}
		CloseHandle(h);
	} else {
		if (GetLastError() != ERROR_FILE_NOT_FOUND) return NULL;
		beside = out->fresh = !fo_there(path);		// else a link to nothing: what it names is made
	}
	size_t max = wcslen(path) + 16;
	fchar* part = beside ? (fchar*)malloc(max * sizeof(fchar)) : NULL;
	for (int i = 1; part && (i <= FOUT_NAMES); i++) {
		if (i == 1) _snwprintf(part, max, L"%ls.part", path);
		else _snwprintf(part, max, L"%ls.%i.part", path, i);
		h = CreateFileW(part, GENERIC_WRITE | DELETE | ((out->flags & FOUT_BACK) ? GENERIC_READ : 0), FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_NEW,
			FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);	// not through a link of that name
		if (h != INVALID_HANDLE_VALUE) {
			if (!fo_goes(h, part)) {
				CloseHandle(h);
				break;
			}
			out->part = part;
			return fo_stream(h, out->flags);
		}
		DWORD err = GetLastError();
		if (err == ERROR_FILE_EXISTS) continue;
		if (fo_full(err)) {		// not over the old one: a compressed or sparse file needs room even there
			free(part);
			return NULL;
		}
		break;
	}
	free(part);
	if (out->fresh) return fo_make(path, out->flags);
	if (!out->there) return _wfopen(path, (out->flags & FOUT_TEXT) ? L"w" : L"wb");
	out->over = 1;
	if (out->flags & FOUT_SWAP) return NULL;
	// a folder that takes no new files, or no longer names: the new one waits elsewhere
	wchar_t dir[MAX_PATH + 1];
	part = (fchar*)malloc(MAX_PATH * sizeof(fchar));
	if (!part) return NULL;
	if (GetTempPathW(MAX_PATH + 1, dir) && GetTempFileNameW(dir, L"xpp", 0, part)) {
		out->part = part;
		return _wfopen(part, (out->flags & FOUT_TEXT) ? L"w" : (out->flags & FOUT_BACK) ? L"w+b" : L"wb");
	}
	free(part);
	return NULL;		// nowhere to keep it whole: the old file is not risked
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

static FILE* fo_file(const fchar* path, int rw) {
	return _wfopen(path, rw ? L"r+b" : L"rb");
}

static void fo_left(const fchar* part) {
	char name[1024] = "";
	WideCharToMultiByte(CP_ACP, 0, part, -1, name, sizeof(name) - 1, NULL, NULL);
	xlog(XLG_FILE, XLL_ERROR, "the old file is lost, the new one is whole in %s", name);
}

// a file object of its own: on the file's, a read or a write would wait for the flush
long long x_flush_take(FILE* file) {
	HANDLE h = ReOpenFile((HANDLE)_get_osfhandle(_fileno(file)), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0);
	return (h == INVALID_HANDLE_VALUE) ? -1 : (long long)(intptr_t)h;
}

int x_flush_end(long long at) {
	HANDLE h = (HANDLE)(intptr_t)at;
	int res = FlushFileBuffers(h) != 0;
	CloseHandle(h);
	return res;
}

static xFileStamp fo_stamp(HANDLE h) {
	xFileStamp res = {0, 0, 0};
	BY_HANDLE_FILE_INFORMATION inf;
	if (!GetFileInformationByHandle(h, &inf) || (inf.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return res;
	res.ok = 1;
	res.size = ((long long)inf.nFileSizeHigh << 32) | inf.nFileSizeLow;
	res.time = ((long long)inf.ftLastWriteTime.dwHighDateTime << 32) | inf.ftLastWriteTime.dwLowDateTime;
	return res;
}

xFileStamp x_stamp(const char* path) {
	xFileStamp res = {0, 0, 0};
	HANDLE h = CreateFileA(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) return res;
	res = fo_stamp(h);
	CloseHandle(h);
	return res;
}

xFileStamp x_stamp_of(FILE* file) {
	return fo_stamp((HANDLE)_get_osfhandle(_fileno(file)));
}

static int fo_cut(FILE* file, long long size) {
	return !_chsize_s(_fileno(file), size);
}

#else

typedef char fchar;

// what a new file in its place would not have: other names, an owner, an access list
static int fo_own(int fd, const char* path, const struct stat* st) {
	if (st->st_nlink > 1) return 1;
	struct stat now;		// a FAT stick has one owner for all, and lets nobody set it
	if (fstat(fd, &now)) return 1;
	if (((now.st_uid != st->st_uid) || (now.st_gid != st->st_gid)) && fchown(fd, st->st_uid, st->st_gid)) return 1;
#if defined(__linux__)
	if (getxattr(path, "system.posix_acl_access", NULL, 0) > 0) return 1;
#endif
	return 0;
}

// a new file, only if the name is still nobody's: not another's file, not one a link leads to
static FILE* fo_make(const fchar* path, int flags) {
	int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
	FILE* file = (fd < 0) ? NULL : fdopen(fd, (flags & FOUT_TEXT) ? "w" : "wb");
	if (!file && (fd >= 0)) close(fd);
	return file;
}

static FILE* fo_begin(xFileOut* out, const char* name) {
	const char* mode = (out->flags & FOUT_TEXT) ? "w" : (out->flags & FOUT_BACK) ? "w+b" : "wb";
	struct stat st;
	int there = !stat(name, &st);
	out->fresh = !there && lstat(name, &st);	// else, not there: a link to nothing, what it names is made
	char* path = there ? realpath(name, NULL) : NULL;
	if (!path) path = strdup(name);
	if (!path) return NULL;
	out->path = path;
	if (there && access(path, W_OK)) return NULL;	// must take writes, as it would in place
	out->there = there && S_ISREG(st.st_mode);
	size_t max = strlen(path) + 16;
	char* part = (out->there || out->fresh) ? (char*)malloc(max) : NULL;
	for (int i = 1; part && (i <= FOUT_NAMES); i++) {
		if (i == 1) snprintf(part, max, "%s.part", path);
		else snprintf(part, max, "%s.%i.part", path, i);
		int fd = open(part, ((out->flags & FOUT_BACK) ? O_RDWR : O_WRONLY) | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
		if (fd >= 0) {
			if (there) {
				out->over = fo_own(fd, path, &st);	// the owner first: it clears bits of the mode
				(void)!fchmod(fd, st.st_mode & 07777);	// refused: the mode a new file gets
			}
			out->part = part;
			FILE* file = fdopen(fd, mode);
			if (!file) close(fd);
			return file;
		}
		if (errno == EEXIST) continue;
		if ((errno == ENOSPC) || (errno == EDQUOT)) {	// not over the old one: that may need room even so
			free(part);
			return NULL;
		}
		break;
	}
	free(part);
	if (out->fresh) return fo_make(path, out->flags);
	if (!out->there) return fopen(path, mode);
	out->over = 1;
	if (out->flags & FOUT_SWAP) return NULL;
	// a folder that takes no new files, or no longer names: the new one waits elsewhere
	const char* dirs[] = {getenv("TMPDIR"), "/tmp", "/var/tmp"};
	int fd = -1;
	for (int i = 0; (i < 3) && (fd < 0); i++) {
		if (!dirs[i] || !*dirs[i]) continue;
		max = strlen(dirs[i]) + 24;
		part = (char*)malloc(max);
		if (!part) return NULL;
		snprintf(part, max, "%s/xpeccy.XXXXXX", dirs[i]);
		fd = mkstemp(part);
		if (fd < 0) free(part);
	}
	if (fd < 0) return NULL;		// nowhere to keep it whole: the old file is not risked
	out->part = part;
	FILE* file = fdopen(fd, mode);
	if (!file) close(fd);
	return file;
}

static int fd_sync(int fd) {
#if defined(__APPLE__)
	if (fcntl(fd, F_FULLFSYNC) != -1) return 1;	// fsync() there leaves it in the drive's own cache
#endif
	if (!fsync(fd)) return 1;
	return (errno == EINVAL) || (errno == ENOTSUP) || (errno == ENOSYS);	// a file system that knows no such thing
}

static int fo_sync(FILE* file) {
	return fd_sync(fileno(file));
}

long long x_flush_take(FILE* file) {
	return dup(fileno(file));
}

int x_flush_end(long long fd) {
	int res = fd_sync((int)fd);
	close((int)fd);
	return res;
}

static int fo_swap(const fchar* part, const fchar* path) {
	return !rename(part, path);
}

static void fo_remove(const fchar* path) {
	remove(path);
}

static FILE* fo_file(const fchar* path, int rw) {
	return fopen(path, rw ? "r+b" : "rb");
}

static int fo_there(const fchar* path) {
	struct stat st;
	return !stat(path, &st);
}

static void fo_left(const fchar* part) {
	xlog(XLG_FILE, XLL_ERROR, "the old file is lost, the new one is whole in %s", part);
}

static xFileStamp fo_stamp(const struct stat* st) {
	xFileStamp res = {0, 0, 0};
	if (!S_ISREG(st->st_mode)) return res;
	res.ok = 1;
	res.size = st->st_size;
#if defined(__APPLE__)
	res.time = st->st_mtimespec.tv_sec * 1000000000LL + st->st_mtimespec.tv_nsec;
#else
	res.time = st->st_mtim.tv_sec * 1000000000LL + st->st_mtim.tv_nsec;
#endif
	return res;
}

xFileStamp x_stamp(const char* path) {
	xFileStamp none = {0, 0, 0};
	struct stat st;
	return stat(path, &st) ? none : fo_stamp(&st);
}

xFileStamp x_stamp_of(FILE* file) {
	xFileStamp none = {0, 0, 0};
	struct stat st;
	return fstat(fileno(file), &st) ? none : fo_stamp(&st);
}

static int fo_cut(FILE* file, long long size) {
	return !ftruncate(fileno(file), size);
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
	out->file = fo_begin(out, name);
	if (out->file) {
		if (fout_hook) fout_hook(out->file);
	} else {
		if (out->part) fo_remove((fchar*)out->part);
		fo_free(out);
	}
	return out->file;
}

static long long fo_size(FILE* file) {
	return x_fseek(file, 0, SEEK_END) ? -1 : x_ftell(file);
}

// The old file cannot be swapped: another program has it open, its folder takes no new files,
// a new one would lose its owner or its other names.
// Written over from the new one, once it has the room. 1: done, 0: as it was, -1: lost
static int fo_over(const fchar* part, const fchar* path, int sync, int fresh) {
	char buf[0x4000];
	int res = 0;
	FILE* src = fo_file(part, 0);
	FILE* dst = fresh ? fo_make(path, 0) : fo_file(path, 1);	// new: a folder that lets nothing be renamed
	long long len = src ? fo_size(src) : -1;
	long long old = dst ? fo_size(dst) : -1;
	if ((len >= 0) && (old >= 0)) {
		int ok = 1;
		memset(buf, 0, sizeof(buf));
		for (long long pos = old; ok && (pos < len); pos += sizeof(buf))
			ok = fwrite(buf, 1, (len - pos < (long long)sizeof(buf)) ? (size_t)(len - pos) : sizeof(buf), dst) > 0;
		ok = !fflush(dst) && !ferror(dst) && ok && (!sync || fo_sync(dst));
		if (!ok) {
			clearerr(dst);
			fo_cut(dst, old);
		} else {
			size_t n;
			rewind(src);
			rewind(dst);
			while (ok && ((n = fread(buf, 1, sizeof(buf), src)) > 0)) ok = (fwrite(buf, 1, n, dst) == n);
			ok = !fflush(dst) && !ferror(src) && ok && fo_cut(dst, len) && (!sync || fo_sync(dst));
			res = ok ? 1 : -1;
		}
	}
	if (!dst && !fresh && !fo_there(path)) res = -1;		// a swap broken off half way took it
	if (src) fclose(src);
	if (dst && fclose(dst) && (res > 0)) res = -1;
	if (fresh && dst && (res <= 0)) {		// nothing was there to lose
		fo_remove(path);
		res = 0;
	}
	return res;
}

int fout_close(xFileOut* out) {
	fchar* path = (fchar*)out->path;
	fchar* part = (fchar*)out->part;
	int ok = !ferror(out->file) && !fflush(out->file);
	if (ok && (out->flags & FOUT_SYNC)) ok = fo_sync(out->file);
	if (fclose(out->file)) ok = 0;
	int res = ok;		// as fo_over() has it
	if (ok && part) {
		res = out->over ? 0 : fo_swap(part, path);
		if (!res) {
			// -1: a swap broken off half way took the old one
			if (out->flags & FOUT_SWAP) res = fo_there(path) ? 0 : -1;
			else res = fo_over(part, path, out->flags & FOUT_SYNC, out->fresh);
			if (res < 0) fo_left(part);
			else fo_remove(part);
		}
	} else if (!ok && (part || out->fresh)) {
		fo_remove(part ? part : path);
	}
	fo_free(out);
	if (ok && (res <= 0) && (out->flags & FOUT_SWAP)) return ERR_CANT_SWAP;
	return (res > 0) ? ERR_OK : ERR_CANT_WRITE;
}

int fout_put(const char* name, const void* data, size_t len, int flags) {
	xFileOut out;
	if (!fout_open(&out, name, flags)) return ERR_CANT_WRITE;
	fwrite(data, 1, len, out.file);
	return fout_close(&out);
}

void fout_drop(xFileOut* out) {
	fclose(out->file);
	if (out->part || out->fresh) fo_remove((fchar*)(out->part ? out->part : out->path));
	fo_free(out);
}

int fout_put_if(const char* name, const void* data, size_t len, int flags, int (*good)(FILE*, void*), void* ptr) {
	xFileOut out;
	if (!fout_open(&out, name, flags | FOUT_BACK | FOUT_SWAP)) return out.over ? ERR_CANT_SWAP : ERR_CANT_WRITE;
	if (out.over) {
		fout_drop(&out);
		return ERR_CANT_SWAP;
	}
	int ok = out.there && out.part && (fwrite(data, 1, len, out.file) == len) && !fflush(out.file);
	ok = ok && !fseek(out.file, 0, SEEK_SET) && good(out.file, ptr) && !fseek(out.file, 0, SEEK_END);
	if (ok) return fout_close(&out);
	fout_drop(&out);
	return ERR_CANT_WRITE;
}

int x_stamp_same(xFileStamp a, xFileStamp b) {
	return a.ok && b.ok && (a.size == b.size) && (a.time == b.time);
}

void x_image_close(FILE* file, unsigned puts) {
	if (x_image_closing) x_image_closing(file, puts);
	fclose(file);
}

int x_sector_put(FILE* file, long long pos, const void* data, size_t len, int kind, const char* image) {
	if (!x_fseek(file, pos, SEEK_SET) && (fwrite(data, 1, len, file) == len) && !fflush(file)) return 1;
	clearerr(file);
	if (!(x_media_failed & kind))
		xlog(XLG_DISK, XLL_ERROR, "%s: can't write at %lld of %s", (kind == XMF_HDD) ? "hdd" : "sd card", pos, image);
	x_media_failed |= kind;
	return 0;
}
