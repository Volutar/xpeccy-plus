#pragma once

// Netplay's messages over one link, under the seal (netplay_crypt.h): datagrams
// that may be lost (Sync's inputs), a stream of messages that arrive whole and in
// order (a snapshot, session events), and the ping. Pure logic: the owner feeds it
// the packets that opened and the time, and sends what it hands back.
//
// The stream cuts a message into fragments of NP_FRAG bytes, each with a sequence
// number; the other side acknowledges the next one it expects and, in 64 bits,
// which after it it holds. A fragment not acknowledged in time goes again; at most
// NP_WINDOW are on the way.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

#define NP_FRAG 1100			// a fragment's payload: the whole packet stays under 1,200 bytes
#define NP_WINDOW 64
#define NP_MAX_MESSAGE (4 << 20)
#define NP_PING_US	250000		// a ping this often: loss in steps of under 2 %
#define NP_LOSS_PINGS	60		// loss: of the last this many pings (15 s)...
#define NP_LOSS_SKIP	4		// ...from this many back (1 s) or a round trip, the later still on their way

enum {
	NP_PT_PING = 1,		// [id 4][time 8]
	NP_PT_PONG,		// the ping's bytes back
	NP_PT_DGRAM,		// [channel][data]
	NP_PT_DATA,		// [seq 4][flags][fragment]
	NP_PT_ACK,		// [next expected 4][the 64 after it held, 8]
	NP_PT_BYE,		// [reason, text]
	NP_PT_READY,		// the first sealed packet: the keys agree
};

class npChan {
	public:
		// sends one packet (to be sealed)
		std::function<void(const uint8_t*, size_t)> out;
		// a datagram or a whole message, with its channel
		std::function<void(int chan, const uint8_t*, size_t)> deliver;
		// the other side said goodbye
		std::function<void(const std::string& reason)> bye;

		// queue a message on the stream; false past NP_MAX_MESSAGE
		bool send(int chan, const uint8_t* data, size_t size);
		// a datagram now; false if too big for one packet
		bool datagram(int chan, const uint8_t* data, size_t size);
		void sendBye(const std::string& reason);
		// a packet that opened; false if it breaks the rules (the link is then dropped)
		bool input(const uint8_t* pkt, size_t size, int64_t nowUs);
		// timers: pings, resends, acks, new fragments
		void tick(int64_t nowUs);

		int pingMs() const {return srtt < 0 ? -1 : (int)((srtt + 500) / 1000);}
		// the last NP_LOSS_PINGS pings (from NP_LOSS_SKIP back) never answered, in percent:
		// a ping or its pong lost; -1 not enough of them yet
		int lossPct() const;
		int64_t lastHeard() const {return heard;}
		size_t queued() const;		// bytes of the stream not yet acknowledged
		// counters for tests
		uint64_t resent = 0;
		uint64_t sentFrags = 0;
	private:
		struct frag {
			uint32_t seq;
			uint8_t flags;
			std::vector<uint8_t> data;
			int64_t sent = 0;
			bool acked = false;
		};
		// sending
		std::deque<std::vector<uint8_t>> pending;	// messages, the channel byte first
		size_t pendingAt = 0;				// how much of the front one is cut
		std::deque<frag> flight;
		uint32_t nextSeq = 1;
		// receiving
		uint32_t expect = 1;
		std::map<uint32_t, frag> early;		// past a gap
		std::vector<uint8_t> assembling;
		bool ackDue = false;
		// the ping
		uint32_t pingId = 0;
		int64_t pingAt = 0;
		int64_t srtt = -1, rttvar = 0;		// microseconds
		uint64_t pongs = 0;			// bit n: the ping n before the last answered
		int64_t heard = 0;

		int64_t rto() const;
		void sendFrag(frag& f, int64_t nowUs);
		void sendAck();
		bool gotData(const uint8_t* p, size_t n);
		void gotAck(const uint8_t* p, size_t n, int64_t nowUs);
};
