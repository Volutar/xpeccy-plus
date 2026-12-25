// xStdThread (src/xcore/xthread.h): every thread runs once and what it was given is freed, joined
// or let go, before and after its end. On Windows a thread's end is made to take longer, as in
// the app with its many DLLs: MinGW's std::thread loses threads there (-DBENCH_STD shows it).

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "../../../src/xcore/xthread.h"

#ifdef BENCH_STD
#define xStdThread std::thread
#endif

static std::atomic<int> ran{0};
static std::atomic<int> alive{0};
static std::atomic<int> ending{0};	// threads in their end

struct given {
	given() {alive++;}
	given(const given&) {alive++;}
	~given() {alive--;}
};

// up to 3 s for n of them
static bool wait_for(std::atomic<int>& what, int n) {
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
	while (what < n) {
		if (std::chrono::steady_clock::now() > end) return false;
		std::this_thread::yield();
	}
	return true;
}

#ifdef _WIN32
#include <windows.h>
static void NTAPI on_thread(PVOID, DWORD why, PVOID) {
	if (why != DLL_THREAD_DETACH) return;
	ending++;
	Sleep(2);
}
// a TLS callback before winpthreads' own, linked in statically
extern "C" {
	extern const PIMAGE_TLS_CALLBACK xOnThread;
	__attribute__((section(".CRT$XLAB"), used)) const PIMAGE_TLS_CALLBACK xOnThread = on_thread;
}
#endif

static void storm(const char* name, int rounds, bool join, bool late) {
	ran = 0;
	ending = 0;
	int made = 0;
	bool ok = true;
	for (int r = 0; ok && (r < rounds); r++) {
		std::vector<xStdThread> th;
		for (int i = 0; i < 6; i++) {
			given g;
			xStdThread t([g]() {ran++;});
			made++;
			if (late && !(i & 1)) {		// the one after it let go at once: winpthreads gives it this one's record
				ok = ok && wait_for(ran, made);
#ifdef _WIN32
				ok = ok && wait_for(ending, made);
#endif
			}
			if (join) th.push_back(std::move(t));
			else t.detach();
		}
		for (xStdThread& t : th) t.join();
		ok = ok && wait_for(ran, made);
	}
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
	while (alive && (std::chrono::steady_clock::now() < end)) std::this_thread::yield();
	printf("%s: %s, not freed: %d\n", name, (ok && (ran == made)) ? "each ran once" : "LOST", alive.load());
	fflush(stdout);
}

static void take(int a, std::string b, std::shared_ptr<int> out) {*out = a + (int)b.size();}

struct counter {
	int n = 0;
	void add(int k) {n += k;}
};

int main() {
	printf("== run\n");
	// first: the records of threads gone are given out in turn, so later the race needs more of them
	storm("detached in its end", 8, false, true);
	storm("joined", 5, true, false);
	storm("detached at once", 5, false, false);
	printf("== use\n");
	auto out = std::make_shared<int>(0);
	xStdThread a(take, 40, "ab", out);
	a.join();
	printf("arguments: %d, copies left: %ld\n", *out, out.use_count() - 1);
	counter c;
	xStdThread b(&counter::add, &c, 7);
	xStdThread d(std::move(b));
	printf("moved: from %d, to %d\n", b.joinable(), d.joinable());
	b = std::move(d);
	b.join();
	printf("member: %d, joinable after join: %d\n", c.n, b.joinable());
	try {
		b.join();
		printf("second join: taken\n");
	} catch (const std::system_error&) {
		printf("second join: refused\n");
	}
	return 0;
}
