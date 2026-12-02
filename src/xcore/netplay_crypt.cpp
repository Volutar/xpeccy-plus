// Netplay's sealed packets (netplay_crypt.h)

#include "netplay_crypt.h"

#include <cstdlib>
#include <cstring>
#include <vector>

#include "monocypher.h"

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <stdlib.h>
#else
#include <sys/random.h>
#include <errno.h>
#endif

#define NP_CRYPT_VERSION 2

bool np_random(void* buf, size_t size) {
#ifdef _WIN32
	return BCryptGenRandom(NULL, (PUCHAR)buf, (ULONG)size, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#elif defined(__APPLE__)
	arc4random_buf(buf, size);
	return true;
#else
	uint8_t* p = (uint8_t*)buf;
	while (size) {
		ssize_t got = getrandom(p, size, 0);
		if (got < 0) {
			if (errno == EINTR) continue;
			return false;
		}
		p += got;
		size -= (size_t)got;
	}
	return true;
#endif
}

void np_password_key(const std::string& password, const std::string& sessionId, uint8_t key[32]) {
	if (password.empty()) {
		memset(key, 0, 32);
		return;
	}
	const std::string salt = "xpeccy+netplay:" + sessionId;
	crypto_argon2_config cfg;
	cfg.algorithm = CRYPTO_ARGON2_ID;
	cfg.nb_blocks = 16384;		// 16 MB
	cfg.nb_passes = 3;
	cfg.nb_lanes = 1;
	crypto_argon2_inputs in;
	in.pass = (const uint8_t*)password.data();
	in.pass_size = (uint32_t)password.size();
	in.salt = (const uint8_t*)salt.data();
	in.salt_size = (uint32_t)salt.size();
	std::vector<uint8_t> work((size_t)cfg.nb_blocks * 1024);
	crypto_argon2(key, 32, work.data(), cfg, in, crypto_argon2_no_extras);
	crypto_wipe(work.data(), work.size());
}

npCrypt::npCrypt() {
	wipe();
}

npCrypt::~npCrypt() {
	wipe();
}

void npCrypt::wipe() {
	crypto_wipe(secret, sizeof(secret));
	crypto_wipe(txKey, sizeof(txKey));
	crypto_wipe(rxKey, sizeof(rxKey));
	memset(pub, 0, sizeof(pub));
	memset(peer, 0, sizeof(peer));
	memset(rxSeen, 0, sizeof(rxSeen));
	keyed = false;
	txCount = 0;
	rxTop = 0;
}

bool npCrypt::start(bool host, const uint8_t psk[32], const uint8_t* fixedSecret) {
	wipe();
	isHost = host;
	if (fixedSecret) {
		memcpy(secret, fixedSecret, sizeof(secret));
	} else if (!np_random(secret, sizeof(secret))) {
		return false;
	}
	// CPace: the base point is the password's own, mapped onto the curve; the public half
	// is the secret times it, so only a side with the same password shares a secret
	uint8_t hidden[32];
	crypto_blake2b_keyed(hidden, sizeof(hidden), psk, 32, (const uint8_t*)"xpn2-cpace", 10);
	uint8_t gen[32];
	crypto_elligator_map(gen, hidden);
	crypto_x25519(pub, secret, gen);
	crypto_wipe(hidden, sizeof(hidden));
	crypto_wipe(gen, sizeof(gen));
	return true;
}

void npCrypt::hello(uint8_t* out) const {
	out[0] = NP_PKT_HELLO;
	out[1] = NP_CRYPT_VERSION;
	out[2] = isHost ? 1 : 0;
	memcpy(out + 3, pub, 32);
}

bool npCrypt::agree(const uint8_t* pkt, size_t size) {
	if ((size != NP_HELLO_SIZE) || (pkt[0] != NP_PKT_HELLO) || (pkt[1] != NP_CRYPT_VERSION)) return false;
	if ((pkt[2] != 0) == isHost) return false;	// both ends think they are the host
	if (keyed) return memcmp(peer, pkt + 3, 32) == 0;	// the same hello again
	memcpy(peer, pkt + 3, 32);
	uint8_t shared[32];
	crypto_x25519(shared, secret, peer);
	uint8_t zero = 0;
	for (int i = 0; i < 32; i++) zero |= shared[i];
	if (!zero) {
		memset(peer, 0, sizeof(peer));
		return false;			// a low-order point: no secret
	}
	// "xpn2" | shared | host's key | guest's key; the password is in the shared secret already
	uint8_t msg[4 + 32 * 3];
	memcpy(msg, "xpn2", 4);
	memcpy(msg + 4, shared, 32);
	memcpy(msg + 36, isHost ? pub : peer, 32);
	memcpy(msg + 68, isHost ? peer : pub, 32);
	uint8_t keys[64];
	crypto_blake2b(keys, 64, msg, sizeof(msg));
	// the first half seals what the host sends
	memcpy(isHost ? txKey : rxKey, keys, 32);
	memcpy(isHost ? rxKey : txKey, keys + 32, 32);
	crypto_wipe(shared, sizeof(shared));
	crypto_wipe(msg, sizeof(msg));
	crypto_wipe(keys, sizeof(keys));
	crypto_wipe(secret, sizeof(secret));		// no further use
	keyed = true;
	return true;
}

static void np_nonce(uint8_t nonce[24], uint64_t count) {
	memset(nonce, 0, 24);
	for (int i = 0; i < 8; i++) nonce[i] = (uint8_t)(count >> (8 * i));
}

size_t npCrypt::seal(const uint8_t* plain, size_t size, uint8_t* out) {
	const uint64_t count = ++txCount;
	out[0] = NP_PKT_SEALED;
	for (int i = 0; i < 8; i++) out[1 + i] = (uint8_t)(count >> (8 * i));
	uint8_t nonce[24];
	np_nonce(nonce, count);
	crypto_aead_lock(out + NP_SEAL_OVERHEAD, out + 9, txKey, nonce, out, 9, plain, size);
	return size + NP_SEAL_OVERHEAD;
}

int npCrypt::open(const uint8_t* pkt, size_t size, uint8_t* plain) {
	if (!keyed || (size < NP_SEAL_OVERHEAD) || (pkt[0] != NP_PKT_SEALED)) return -1;
	uint64_t count = 0;
	for (int i = 0; i < 8; i++) count |= (uint64_t)pkt[1 + i] << (8 * i);
	if (count == 0) return -1;
	if ((rxTop >= 1024) && (count <= rxTop - 1024)) return -2;
	const uint64_t bit = count & 1023;
	if ((count <= rxTop) && (rxSeen[bit >> 6] & (1ULL << (bit & 63)))) return -2;
	uint8_t nonce[24];
	np_nonce(nonce, count);
	const size_t len = size - NP_SEAL_OVERHEAD;
	if (crypto_aead_unlock(plain, pkt + 9, rxKey, nonce, pkt, 9, pkt + NP_SEAL_OVERHEAD, len)) return -1;
	if (count > rxTop) {
		// the bits of the counters skipped over are free again
		if (count - rxTop >= 1024) {
			memset(rxSeen, 0, sizeof(rxSeen));
		} else {
			for (uint64_t c = rxTop + 1; c < count; c++) rxSeen[(c & 1023) >> 6] &= ~(1ULL << (c & 63));
		}
		rxTop = count;
	}
	rxSeen[bit >> 6] |= 1ULL << (bit & 63);
	return (int)len;
}
