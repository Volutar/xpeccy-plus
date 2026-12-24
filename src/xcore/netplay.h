#pragma once

// Netplay's link: copies of Xpeccy+ finding each other through a lobby server
// (docs/netplay-protocol.md) and holding a sealed path to each other - direct
// through both NATs where one exists, through the server's relay where not.
// Nothing of the machine is touched here; the messages (netplay_chan.h) are what
// later work puts its traffic on.
//
// A star: the host holds a link to each guest, a guest one to the host. All of it
// runs on a thread of its own, started on first use; the calls below only post
// work to it and return. np_close() at exit ends everything and joins the threads.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#define NP_MAX_PEERS 8			// links a host holds
#define NP_HOST_ID 0			// the host, as its guests see it
#define NP_BACKLOG (1100 * 64)		// a stream with more queued is busy with a big message

enum {NP_ROLE_OFF = 0, NP_ROLE_HOST, NP_ROLE_GUEST};

// where the session stands
enum {
	NP_OFF = 0,
	NP_STARTING,		// talking to the lobby
	NP_LISTED,		// host: announced, taking guests
	NP_ASKING,		// guest: waiting for the host's answer
	NP_CONNECTING,		// guest: finding the path to the host
	NP_UP,			// guest: linked to the host (a host stays NP_LISTED)
	NP_ENDED,		// over; why says why
};

enum {NP_PEER_CONNECTING = 0, NP_PEER_UP};
// how a link that was up ended: lost (the network, a crash, silence), the other side left or
// ended the session, the host let it go
enum {NP_GONE_LOST = 0, NP_GONE_LEFT, NP_GONE_DROPPED};
enum {NP_PATH_NONE = 0, NP_PATH_DIRECT, NP_PATH_RELAY};

struct npSessionInfo {
	std::string id;
	std::string name;
	std::string host;
	std::string machine;
	std::string app;
	int players = 0;
	int maxPlayers = 0;
	bool password = false;
};

struct npPeerInfo {
	int id;
	std::string name;
	std::string app;
	int state;		// NP_PEER_
	int path;		// NP_PATH_
	int ping;		// ms, -1 not yet
	int loss;		// % of the last pings (netplay_chan.h), -1 not known
	uint64_t resent = 0;	// stream fragments sent again
	uint64_t queued = 0;	// stream bytes not yet acknowledged
	int quiet = 0;		// ms it had not been heard from, as of this status
};

// host: a guest whose link was up and ended
struct npGoneInfo {
	int id;
	std::string name;
	std::string why;	// in words; empty when it left
	int kind;		// NP_GONE_*
};

struct npRequestInfo {
	std::string join;
	std::string name;
	std::string app;
};

struct npStatus {
	int role = NP_ROLE_OFF;
	int state = NP_OFF;
	unsigned attempt = 0;			// grows with each np_host() and np_join()
	std::string sessionId;
	std::string sessionName;
	std::string server;			// the lobby the session is on
	bool open = true;
	std::string why;			// NP_ENDED: why, in words
	int endKind = NP_GONE_LEFT;		// NP_ENDED of a guest that was in: how its link ended
	std::vector<npPeerInfo> peers;		// host: its guests; guest: the host and the others
	std::vector<npRequestInfo> requests;	// host: guests waiting for an answer
	unsigned goneSeq = 0;			// host: grows with each of these
	std::vector<npGoneInfo> gone;		// host: the last few guests whose links ended
	unsigned noteSeq = 0;			// grows with each note
	std::vector<std::string> notes;		// the last few things that happened ("Bob left")
	unsigned screenSeq = 0;			// grows with each of these
	std::vector<std::string> screen;	// the ones to show over the picture: players in and out
};

// NP_ENDED's why when the two sides' passwords differ
#define NP_WHY_PASSWORD "The password does not match"
// a link ended: the other side silent (the log says how long), the path gone
#define NP_WHY_SILENT "Not responding"
#define NP_WHY_LOST "Lost connection"

struct npHostConf {
	std::string server;		// the lobby, "https://..."
	std::string fallback;		// empty, or the lobby to go to when the first does not take it
	std::string session;		// the session's name in the list
	std::string name;		// the host's own
	std::string machine;
	std::string app;
	std::string password;		// empty: none
	int maxPlayers = NP_MAX_PEERS + 1;	// everyone in it, observers too, the host counted
	bool open = true;
	bool relayOnly = false;		// no one learns this side's address
};

struct npJoinConf {
	std::string server;
	std::string session;		// its id
	std::string name;
	std::string app;
	std::string password;
	bool relayOnly = false;
};

void np_host(const npHostConf& conf);
void np_join(const npJoinConf& conf);
// the last join asked for, to ask again (a link lost); false: none yet
bool np_join_last(npJoinConf* conf);
// host: a guest waiting
void np_answer(const std::string& join, bool accept);
// host: take new guests or not
void np_set_open(bool open);
// host: end a guest's link; lost: the program found it gone (silent, broken), not the host's choice
void np_drop(int peer, const std::string& why = "dropped by the host", bool lost = false);
// end the session (a host's guests are told); why: not this side's choice, the link was lost
void np_leave(const std::string& why = std::string());
// at exit
void np_close();

npStatus np_status();
// ms the link to a peer has heard nothing from it, pings too, which its netplay thread answers
// while its machine stands (a file read); -1: no such link up
int np_link_quiet_ms(int peer);
#define NP_LINK_TIMEOUT_MS	10000	// a link that hears nothing this long is lost
// called on the netplay thread whenever np_status() would say something new
void np_on_change(std::function<void()> fn);

// the lobby's list; the reply comes on another thread, ok false with why
void np_list(const std::string& server,
	std::function<void(bool ok, const std::vector<npSessionInfo>& list, const std::string& why)> reply);

// ------------------------------------------------------------ the messages

// channel 0 is netplay's own; 1 and on are free
// send to one peer, or to every one that is up with peer -1; reliable: on the
// stream (whole, in order), else a datagram (up to 1,100 bytes, may be lost)
bool np_send(int peer, int chan, const void* data, size_t size, bool reliable);
// what arrives, on the netplay thread
void np_on_receive(std::function<void(int peer, int chan, const uint8_t* data, size_t size)> fn);

// tests: this share of the sealed packets sent, in percent, is dropped
void np_test_loss(int percent);
// tests: every sealed packet goes this many ms late, and up to jitter ms more (kept in order)
void np_test_delay(int ms, int jitter);
int np_test_delay_ms();
// tests: this side's sealed packets share a line of kb KB a second, its queue spilling past queueMs
void np_test_rate(int kb, int queueMs);
// tests: the links' sockets bound to this local address alone, so no other interface's address
// is offered (a VPN's: the direct path goes through it)
void np_test_bind(const char* addr);
// tests: s seconds after the first link is up, nothing more goes or comes on it (a cable pulled)
void np_test_cut(int s);
