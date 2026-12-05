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
	std::vector<npPeerInfo> peers;		// host: its guests; guest: the host and the others
	std::vector<npRequestInfo> requests;	// host: guests waiting for an answer
	unsigned noteSeq = 0;			// grows with each note
	std::vector<std::string> notes;		// the last few things that happened ("Bob left")
	unsigned screenSeq = 0;			// grows with each of these
	std::vector<std::string> screen;	// the ones to show over the picture: players in and out
};

// NP_ENDED's why when the two sides' passwords differ
#define NP_WHY_PASSWORD "The password does not match"

// a TURN server of the user's own, beside the lobby's relay: "host:port" or "turn:host:port"
struct npTurnConf {
	std::string url;
	std::string user;
	std::string pass;
};

struct npHostConf {
	std::string server;		// the lobby, "https://..."
	std::string fallback;		// empty, or the lobby to go to when the first does not take it
	std::string session;		// the session's name in the list
	std::string name;		// the host's own
	std::string machine;
	std::string app;
	std::string password;		// empty: none
	int maxPlayers = NP_MAX_PEERS + 1;	// everyone in it, watchers too, the host counted
	bool open = true;
	bool relayOnly = false;		// no one learns this side's address
	std::vector<npTurnConf> turn;	// the user's own, tried before the lobby's
};

struct npJoinConf {
	std::string server;
	std::string session;		// its id
	std::string name;
	std::string app;
	std::string password;
	bool relayOnly = false;
	std::vector<npTurnConf> turn;
};

void np_host(const npHostConf& conf);
void np_join(const npJoinConf& conf);
// host: a guest waiting
void np_answer(const std::string& join, bool accept);
// host: take new guests or not
void np_set_open(bool open);
// host: end a guest's link
void np_drop(int peer);
// end the session (a host's guests are told)
void np_leave();
// at exit
void np_close();

npStatus np_status();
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
