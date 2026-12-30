#pragma once

#include <QByteArray>
#include <QString>
#include <atomic>
#include <mutex>
#include <string>

#include "xthread.h"

// Downloads over HTTPS with libcurl, one per object, on a thread of its own: the
// caller starts it, polls status() from its timer and reads the result. Linked on
// Windows (our static Schannel build) and macOS (the system's); loaded at run time
// on Linux, where dl_available() says whether there is one.

enum {DL_IDLE = 0, DL_RUN, DL_DONE, DL_FAIL, DL_CANCEL};

struct dlStatus {
	int state = DL_IDLE;
	qint64 done = 0;	// bytes of the whole file, a resumed part included
	qint64 total = 0;	// 0 while the server has not said
	QString error;		// DL_FAIL: short, for the user
	int http = 0;		// ...the server's code, 0 if it gave none
};

class xDownload {
	public:
		xDownload() = default;
		~xDownload();		// cancels and waits for the thread
		// whole into memory; timeout in seconds, 0 for none; more than limit bytes fails
		void toMemory(const QString& url, int timeout = 0, qint64 limit = 4 << 20);
		// into part, continued from its end where the server allows it, else from the start;
		// the part stays after a failure or a cancel, for the next try to continue
		void toFile(const QString& url, const QString& part);
		void cancel();
		dlStatus status() const;
		QByteArray data() const;	// toMemory, once DL_DONE
		QByteArray take();		// ...and none of it kept here: a file may be large
		// neither to be changed under a download
		std::string header;		// "Name: value" to send besides
		std::string post;		// sent as a POST; empty: a GET
	private:
		friend struct dlTransfer;
		mutable std::mutex lock;
		xStdThread worker;
		std::atomic<bool> stop{false};
		dlStatus st;
		QByteArray mem;
		void start(const QString& url, const QString& part, int timeout, qint64 limit);
		void run(QString url, QString part, int timeout, qint64 limit);
		void progress(qint64 done, qint64 total);
		void finish(int state, const QString& error, int http = 0);
};

// false when no libcurl can be had here; why says what to install
bool dl_available(QString* why = nullptr);

// One HTTP call (netplay's lobby): method, a JSON body (empty: none), a bearer token
// (empty: none); HTTPS, or plain HTTP to this machine for tests. Blocks the caller; stop
// ends it within a second. packed: the body may come in gzip, as it is then in reply.
// The HTTP status with the body in reply, or 0 with error saying why there was no answer
// (empty when stop ended it).
int dl_request(const std::string& method, const std::string& url, const std::string& body,
	const std::string& token, int timeout, const std::atomic<bool>* stop,
	std::string* reply, std::string* error, bool packed = false);
// true for plain "http://" to this machine: taken besides HTTPS here and by xDownload
bool dl_local_http(const std::string& url);
