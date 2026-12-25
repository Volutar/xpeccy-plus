#pragma once

// std::thread's interface over a thread Windows starts, for every thread of ours: no std::thread
// or std::async in src (regress.py quick looks). MinGW starts theirs through winpthreads, which at a
// thread's end
// - frees thread_local objects before their destructors run: Qt 6 keeps one on each thread that
//   used a regular expression, a QDir name filter's too
// - gives the thread's record to the next one while still using it, if the thread ended before
//   detach(): the next one crashes or never runs
// A thread_local of the program's own must still have no destructor: it would run on freed memory
// here and on a QThread too, as Windows calls the program last at a thread's end

#include <thread>

#ifndef _WIN32
using xStdThread = std::thread;
#else
#include <exception>
#include <functional>
#include <type_traits>
#include <utility>

class xStdThread {
	public:
		xStdThread() noexcept {}
		template <class F, class... A, class = typename std::enable_if<!std::is_same<typename std::decay<F>::type, xStdThread>::value>::type>
		explicit xStdThread(F&& f, A&&... a) {
			start(new xJobOf<decltype(std::bind(std::forward<F>(f), std::forward<A>(a)...))>(std::bind(std::forward<F>(f), std::forward<A>(a)...)));
		}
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

		struct xJob {
			virtual ~xJob() {}
			virtual void run() = 0;
		};
	private:
		template <class B> struct xJobOf : xJob {
			explicit xJobOf(B&& b) : call(std::move(b)) {}
			void run() override {call();}
			B call;
		};
		void* han = nullptr;
		void start(xJob*);	// takes the job; std::system_error when no thread can be had
};
#endif
