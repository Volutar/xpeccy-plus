#include "xthread.h"

#ifdef _WIN32
#include <process.h>
#include <windows.h>

#include <memory>
#include <system_error>

#ifdef __MINGW32__
extern "C" void __cdecl _fpreset(void);	// float.h has it only without -std=c++14
#endif

// 32-bit Windows aligns a new thread's stack to 4 bytes, GCC's SSE code takes it for 16
#if defined(__GNUC__) && defined(__i386__)
__attribute__((force_align_arg_pointer))
#endif
static unsigned __stdcall job_run(void* ptr) noexcept {	// an exception let out ends the program, as with std::thread
#ifdef __MINGW32__
	_fpreset();		// the x87 at MinGW's precision, as on the main thread
#endif
	std::unique_ptr<xStdThread::xJob> job(static_cast<xStdThread::xJob*>(ptr));
	job->run();
	return 0;
}

void xStdThread::start(xJob* ptr) {
	std::unique_ptr<xJob> job(ptr);
	han = reinterpret_cast<void*>(_beginthreadex(nullptr, 0, job_run, ptr, 0, nullptr));
	if (!han) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
	job.release();
}

void xStdThread::join() {
	if (!han) throw std::system_error(std::make_error_code(std::errc::invalid_argument));
	WaitForSingleObject(han, INFINITE);
	CloseHandle(han);
	han = nullptr;
}

void xStdThread::detach() {
	if (!han) throw std::system_error(std::make_error_code(std::errc::invalid_argument));
	CloseHandle(han);
	han = nullptr;
}
#endif
