#pragma once

// Netplay's messages over one link, under the seal (netplay_crypt.h): datagrams
// that may be lost (Sync's inputs), a stream of messages that arrive whole and in
// order (a snapshot, session events), and the ping. Pure logic: the owner feeds it
// the packets that opened and the time, and sends what it hands back.
//
// The stream cuts a message into fragments of NP_FRAG bytes, each with a sequence
// number; the other side acknowledges the next one it expects and, a bit each,
// which of the NP_RWIN after it it holds. A fragment not acknowledged in time goes
// again. How many are on the way follows the line: the window grows while the
// queue it adds on the path stays under NP_TARGET_US over the path's own delay,
// shrinks past it and on a loss, and its fragments go out spread over the round
// trip - so the game's datagrams, on the same path, wait little longer.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

#define NP_FRAG 1100			// a fragment's payload: the whole packet stays under 1,200 bytes
#define NP_RWIN 2048			// fragments past the next expected a side takes: 2.2 MB a link
#define NP_CWND_MIN 16			// the window's least...
#define NP_CWND_START 64		// ...and where it starts
#define NP_TARGET_US 20000		// the queue the stream may add on the path
#define NP_MAX_MESSAGE (4 << 20)
#define NP_PING_US	250000		// a ping this often: loss in steps of under 2 %
#define NP_LOSS_PINGS	60		// loss: of the last this many pings (15 s)...
#define NP_LOSS_SKIP	4		// ...from this many back (1 s) or a round trip, the later still on their way
#define NP_BASE_SPANS	12		// the path's own delay: the least of this many spans...
#define NP_BASE_SPAN_US	10000000	// ...this long (2 minutes)
#define NP_LOSS_LINE	0.02		// fewer lost with no queue: the line's own losses, the window kept
#define NP_LINK_TIMEOUT_MS	10000	// a link that hears nothing this long is lost
#define NP_SILENT_NS	3000000000LL	// a peer not heard this long while this side waits for it: gone
#define NP_BUSY_NS	(NP_LINK_TIMEOUT_MS * 1000000LL)	// ...unless its link hears it still: up to the link's own timeout
#define NP_LINK_QUIET_MS	1500	// the link heard nothing this long, six of its pings (NP_PING_US): not busy, gone

// A peer whose records have not come for silentNs, its link not heard from for quietMs (-1: no
// link): is it gone? One whose link still hears it is busy, its machine standing (a tape read, a
// STATE taken)
bool np_peer_gone(long long silentNs, int quietMs);

enum {
	NP_PT_PING = 1,		// [id 4][time 8]
	NP_PT_PONG,		// the ping's bytes back
	NP_PT_DGRAM,		// [channel][data]
	NP_PT_DATA,		// [seq 4][flags][fragment]
	NP_PT_ACK,		// [next expected 4][a bit each for the NP_RWIN after it held: 0..NP_RWIN/8 bytes]
	NP_PT_BYE,		// [reason, text]
	NP_PT_READY,		// the first sealed packet: the keys agree
};

class npChan {
	public:
		npChan();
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
		int window() const {return (int)cwnd;}		// fragments the stream may have on the way
		// the window's measures, microseconds (-1 none yet): the path's own round trip, now, the timeout
		void measures(int64_t* base, int64_t* now, int64_t* timeout) const {
			*base = baseDelay();
			*now = nowDelay();
			*timeout = rto();
		}
		size_t inFlight() const {return flight.size();}
		size_t held() const {return early.size();}	// fragments past a gap, kept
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
			bool again = false;		// sent more than once: its ack measures no round trip
		};
		// sending
		std::deque<std::vector<uint8_t>> pending;	// messages, the channel byte first
		size_t pendingAt = 0;				// how much of the front one is cut
		std::deque<frag> flight;
		size_t outstanding = 0;		// of them, not acknowledged
		uint32_t nextSeq = 1;
		// the window
		double cwnd = NP_CWND_START;
		bool fastStart = true;		// doubling each round trip until the queue or a loss says stop
		int64_t cutAt = 0;		// the window last cut: once a round trip at most
		double lossRate = 0;		// of the fragments lately, lost (an average)
		int backoff = 0;		// timeouts in a row: each doubles the next one's wait
		int64_t backoffAt = 0;		// us: when it last grew
		int64_t baseMin[NP_BASE_SPANS];	// the least round trip of each span, -1 none
		int64_t baseAt = -1;		// the newest span's start
		int64_t recent[4];		// the least round trip of each of the last acks, -1 none
		int recentAt = 0;
		double credit = 0;		// fragments the pacing lets go now
		int64_t paceAt = -1;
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
		int64_t baseDelay() const;
		int64_t nowDelay() const;
		int64_t roundTrip() const;
		void sample(int64_t rtt, int64_t nowUs);
		void smooth(int64_t rtt);
		void grow(int acked);
		void cut(int64_t nowUs, bool timeout);
		void sendFrag(frag& f, int64_t nowUs);
		void sendAck();
		bool gotData(const uint8_t* p, size_t n);
		void gotAck(const uint8_t* p, size_t n, int64_t nowUs);
};
