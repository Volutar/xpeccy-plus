#pragma once

// Netplay's sealed packets. Each side of a link makes an X25519 key pair of its
// own; the two swap the public halves in the clear (a hello), and each derives
// one key per direction from the shared secret, both public keys and a key from
// the session's password (Argon2; none: zeros). A packet is then a kind byte, an
// 8-byte counter in the clear, a 16-byte tag and the XChaCha20-Poly1305 of the
// rest; a counter seen before, or more than 1024 behind the newest, is dropped.
// A wrong password shows as packets that never open.

#include <cstddef>
#include <cstdint>
#include <string>

enum {
	NP_PKT_HELLO = 1,	// [kind][version][role][public key 32]
	NP_PKT_SEALED = 2,	// [kind][counter 8][tag 16][sealed]
};

#define NP_HELLO_SIZE 35
#define NP_SEAL_OVERHEAD 25

// bytes from the system's random source; false if it failed
bool np_random(void* buf, size_t size);

// the password's key for a session (Argon2id, salted by the session id; takes
// tens of milliseconds); an empty password gives zeros
void np_password_key(const std::string& password, const std::string& sessionId, uint8_t key[32]);

class npCrypt {
	public:
		npCrypt();
		~npCrypt();
		// a new key pair; host: which end of the link this is
		bool start(bool host);
		// the hello to send: NP_HELLO_SIZE bytes
		void hello(uint8_t* out) const;
		// the other side's hello: the keys are agreed. false if it is not one, or
		// carries a key that gives no secret
		bool agree(const uint8_t* pkt, size_t size, const uint8_t psk[32]);
		bool ready() const {return keyed;}
		// out takes size + NP_SEAL_OVERHEAD bytes; returns that
		size_t seal(const uint8_t* plain, size_t size, uint8_t* out);
		// plain takes size - NP_SEAL_OVERHEAD bytes; returns that, or -1 when the
		// packet does not open (a wrong key, damage) or -2 when it came before
		int open(const uint8_t* pkt, size_t size, uint8_t* plain);
		// the other side's public key from its hello (zeros before)
		const uint8_t* peerKey() const {return peer;}
	private:
		bool isHost = false;
		bool keyed = false;
		uint8_t secret[32];
		uint8_t pub[32];
		uint8_t peer[32];
		uint8_t txKey[32];
		uint8_t rxKey[32];
		uint64_t txCount = 0;
		uint64_t rxTop = 0;		// the newest counter opened
		uint64_t rxSeen[16];		// 1024 bits: counters rxTop-1023..rxTop
		void wipe();
};
