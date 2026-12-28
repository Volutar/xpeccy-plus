#include "fsstill.h"

#if defined(_WIN32)

#include <windows.h>
#include <dwmapi.h>
#include <atomic>
#include <cstring>
#include <memory>
#include <system_error>

#include "xcore/xthread.h"

#define	STILL_MS	500

// Not a Qt widget and with no owner: an owned window would wait for the owner's thread,
// and the code that walks our windows would take a widget for one of them
struct xStill {
	QImage pic;
	RECT rc;
	HANDLE shown = CreateEventW(nullptr, TRUE, FALSE, nullptr);		// or given up
	HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	std::atomic<HWND> win{nullptr};
	~xStill() {
		if (shown) CloseHandle(shown);
		if (stop) CloseHandle(stop);
	}
};

static std::shared_ptr<xStill> still;	// used by the main thread only; the still's thread has its own pointer

static RECT monitor_rect(QWidget* w) {
	MONITORINFO mi;
	mi.cbSize = sizeof(mi);
	if (!GetMonitorInfoW(MonitorFromWindow(reinterpret_cast<HWND>(w->winId()), MONITOR_DEFAULTTONEAREST), &mi))
		SetRectEmpty(&mi.rcMonitor);
	return mi.rcMonitor;
}

bool still_up() {
	return still && still->win.load();
}

static bool still_stopped(xStill* st) {
	return WaitForSingleObject(st->stop, 0) == WAIT_OBJECT_0;
}

// the top left corners together, cut to the smaller size: at 150% the window can be a pixel off the monitor's
static void still_copy(const QImage& pic, quint32* bits, const SIZE& sz) {
	const int w = qMin(pic.width(), int(sz.cx));
	const int h = qMin(pic.height(), int(sz.cy));
	for (int y = 1; y <= h; y++) {
		const uchar* src = pic.constScanLine(pic.height() - y);
		quint32* dst = bits + size_t(sz.cy - y) * sz.cx;
		for (int x = 0; x < w; x++, src += 4) dst[x] = (src[0] << 16) | (src[1] << 8) | src[2];
	}
}

static HWND still_make(xStill* st) {
	const RECT& rc = st->rc;
	SIZE sz = {rc.right - rc.left, rc.bottom - rc.top};
	BITMAPINFO bi;
	std::memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = sz.cx;
	bi.bmiHeader.biHeight = sz.cy;		// bottom row first, as GL reads it
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void* bits = nullptr;
	HWND win = nullptr;
	const HDC scr = GetDC(nullptr);
	const HDC mem = CreateCompatibleDC(scr);
	const HBITMAP bmp = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (mem && bmp) {
		const HGDIOBJ was = SelectObject(mem, bmp);
		bool ok = true;
		if (!st->pic.isNull()) {
			still_copy(st->pic, static_cast<quint32*>(bits), sz);
			st->pic = QImage();
		} else {
			ok = BitBlt(mem, 0, 0, sz.cx, sz.cy, scr, rc.left, rc.top, SRCCOPY);
		}
		if (ok) {
			win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
				L"STATIC", L"", WS_POPUP | WS_DISABLED, rc.left, rc.top, sz.cx, sz.cy, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		}
		if (win) {
			POINT at = {rc.left, rc.top};
			POINT org = {0, 0};
			if (UpdateLayeredWindow(win, scr, &at, &sz, mem, &org, 0, nullptr, ULW_OPAQUE) && !still_stopped(st)) {
				ShowWindow(win, SW_SHOWNOACTIVATE);
			} else {
				DestroyWindow(win);
				win = nullptr;
			}
		}
		SelectObject(mem, was);
	}
	if (bmp) DeleteObject(bmp);
	if (mem) DeleteDC(mem);
	ReleaseDC(nullptr, scr);
	return win;
}

static void still_run(const std::shared_ptr<xStill>& st) {
	const DWORD start = GetTickCount();
	const HWND win = still_stopped(st.get()) ? nullptr : still_make(st.get());
	st->win = win;
	if (win) DwmFlush();		// on the screen before anything moves under it
	SetEvent(st->shown);
	while (win) {
		const DWORD been = GetTickCount() - start;
		if (been >= STILL_MS) break;
		if (MsgWaitForMultipleObjects(1, &st->stop, FALSE, STILL_MS - been, QS_ALLINPUT) != WAIT_OBJECT_0 + 1) break;
		MSG msg;
		while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
	}
	st->win = nullptr;
	if (win) DestroyWindow(win);
}

void still_show(QWidget* win, const QImage& pic) {
	still.reset();
	std::shared_ptr<xStill> st = std::make_shared<xStill>();
	st->pic = pic;
	st->rc = monitor_rect(win);
	if (!st->shown || !st->stop || IsRectEmpty(&st->rc)) return;
	try {
		xStdThread([st]() {still_run(st);}).detach();
	} catch (const std::system_error&) {
		return;		// no thread to be had: the switch goes on without a still
	}
	if (WaitForSingleObject(st->shown, STILL_MS) == WAIT_OBJECT_0) {
		still = st;
	} else {
		SetEvent(st->stop);
	}
}

void still_raise() {
	const HWND win = still ? still->win.load() : nullptr;
	if (win) SetWindowPos(win, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

void still_drop() {
	if (still_up()) {
		GdiFlush();
		DwmFlush();
	}
	if (still) SetEvent(still->stop);
	still.reset();
}

#else

bool still_up() {return false;}
void still_raise() {}
void still_drop() {}

#endif
