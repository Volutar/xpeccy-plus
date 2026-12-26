#pragma once

// Every thread in src/ starts through xStdThread, std::thread's interface over a thread of Windows'
// own (regress.py quick looks for others). At the end of a std::thread MinGW frees thread_local
// objects before their destructors run, Qt's too, and may give its record to the next thread, which
// then crashes or never runs. A thread_local of ours must have no destructor: it would run on freed memory
// here too.

#include <thread>

#ifndef _WIN32
using xStdThread = std::thread;
#else
#include <exception>
#include <functional>
#include <utility>

class xStdThread {
	public:
		xStdThread() noexcept {}
		template <class F, class... A>
		explicit xStdThread(F&& f, A&&... a) {start(std::bind(std::forward<F>(f), std::forward<A>(a)...));}
		xStdThread(xStdThread&& t) noexcept {std::swap(han, t.han);}
		xStdThread& operator=(xStdThread&& t) noexcept {
			if (han) std::terminate();
			std::swap(han, t.han);
			return *this;
		}
		~xStdThread() {if (han) std::terminate();}	// as std::thread: join() or detach() first
		bool joinable() const noexcept {return han != nullptr;}
		void join();
		void detach();
		static unsigned hardware_concurrency() noexcept {return std::thread::hardware_concurrency();}
	private:
		void* han = nullptr;
		void start(std::function<void()>);	// std::system_error when no thread can be had
};
#endif
