#include "xthread.h"

#ifdef _WIN32
#include <process.h>
#include <windows.h>

#include <memory>
#include <system_error>

#ifdef __MINGW32__
extern "C" void __cdecl _fpreset(void);	// MinGW 8.1's float.h hides it under -std=c++14
#endif

// 32-bit Windows aligns a new thread's stack to 4 bytes, GCC's SSE code takes it for 16
#if defined(__GNUC__) && defined(__i386__)
__attribute__((force_align_arg_pointer))
#endif
static unsigned __stdcall job_run(void* ptr) noexcept {	// an exception let out ends the program, as with std::thread
#ifdef __MINGW32__
	_fpreset();		// the x87 at MinGW's precision, as on the main thread
#endif
	std::unique_ptr<std::function<void()>> job(static_cast<std::function<void()>*>(ptr));
	(*job)();
	return 0;
}

void xStdThread::start(std::function<void()> fn) {
	std::unique_ptr<std::function<void()>> job(new std::function<void()>(std::move(fn)));
	han = reinterpret_cast<void*>(_beginthreadex(nullptr, 0, job_run, job.get(), 0, nullptr));
	if (!han) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
	job.release();		// the thread's now
}

void xStdThread::join() {
	if (han) WaitForSingleObject(han, INFINITE);
	detach();
}

void xStdThread::detach() {
	if (!han) throw std::system_error(std::make_error_code(std::errc::invalid_argument));
	CloseHandle(han);
	han = nullptr;
}
#endif
