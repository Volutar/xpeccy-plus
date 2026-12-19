#ifdef _WIN32
// the handle list needs Vista's headers; Qt 5's MinGW asks for XP's
#if !defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0600)
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#endif

#include <QProcess>
#include <algorithm>
#include <memory>
#include <vector>

#include "procpipes.h"

#ifdef _WIN32

// read by CreateProcess after the modifier returns, so it lives as long as the QProcess
struct procHandles {
	STARTUPINFOEXW six = {};
	std::vector<char> attr;
	HANDLE h[3] = {};
	void drop() {
		if (!attr.empty()) DeleteProcThreadAttributeList((LPPROC_THREAD_ATTRIBUTE_LIST)attr.data());
		attr.clear();
	}
	~procHandles() {drop();}
};

// CreateProcess passes a child every inheritable handle unless a list names the ones it gets
void proc_pipes_only(QProcess* p) {
	auto keep = std::make_shared<procHandles>();
	p->setCreateProcessArgumentsModifier([keep](QProcess::CreateProcessArguments* a) {
		STARTUPINFOW* si = a->startupInfo;
		if (!si || !a->inheritHandles || !(si->dwFlags & STARTF_USESTDHANDLES)) return;
		keep->drop();
		int n = 0;
		for (HANDLE c : {si->hStdInput, si->hStdOutput, si->hStdError}) {
			DWORD fl = 0;
			// Windows 7's console pseudo-handles (low bits 3) are refused in the list
			if (!c || (c == INVALID_HANDLE_VALUE) || (((ULONG_PTR)c & 3) == 3)) continue;
			if (!GetHandleInformation(c, &fl) || !(fl & HANDLE_FLAG_INHERIT)) continue;
			if (std::find(keep->h, keep->h + n, c) == keep->h + n) keep->h[n++] = c;
		}
		if (!n) {		// no redirected channel: inherit nothing
			a->inheritHandles = false;
			return;
		}
		SIZE_T size = 0;
		InitializeProcThreadAttributeList(NULL, 1, 0, &size);
		if (!size) return;
		keep->attr.assign(size, 0);
		LPPROC_THREAD_ATTRIBUTE_LIST list = (LPPROC_THREAD_ATTRIBUTE_LIST)keep->attr.data();
		if (!InitializeProcThreadAttributeList(list, 1, 0, &size)) {
			keep->attr.clear();
			return;
		}
		if (!UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, keep->h, n * sizeof(HANDLE), NULL, NULL)) {
			keep->drop();
			return;
		}
		keep->six.StartupInfo = *si;
		keep->six.StartupInfo.cb = sizeof(keep->six);
		keep->six.lpAttributeList = list;
		a->startupInfo = &keep->six.StartupInfo;
		a->flags |= EXTENDED_STARTUPINFO_PRESENT;
	});
}

#else

void proc_pipes_only(QProcess*) {}

#endif
