#pragma once

#include <stddef.h>
#include <string.h>

#define X_MIX_SEED	0xcbf29ce484222325ULL	// x_mix64's start (FNV's offset basis)

// A 64-bit mix over a block (FNV's prime, folded every 8 bytes): only there to tell two
// runs or two machines apart - the bench's hashes, netplay's checksum
static inline unsigned long long x_mix64(unsigned long long h, const void* data, size_t n) {
	const unsigned char* p = (const unsigned char*)data;
	while (n >= 8) {
		unsigned long long v;
		memcpy(&v, p, 8);
		h = (h ^ v) * 0x100000001b3ULL;
		h ^= h >> 29;
		p += 8;
		n -= 8;
	}
	while (n-- > 0)
		h = (h ^ *p++) * 0x100000001b3ULL;
	return h;
}

// splitmix64: a well spread number from any 64 bits (the bench's noise and lateness)
static inline unsigned long long x_splitmix64(unsigned long long x) {
	x += 0x9e3779b97f4a7c15ULL;
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
	x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
	return x ^ (x >> 31);
}
