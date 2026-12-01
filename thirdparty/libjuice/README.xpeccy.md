# libjuice in Xpeccy+

Netplay finds a path between two copies of Xpeccy+ with libjuice: ICE (RFC 8445) over UDP, STUN
(RFC 8489) and a TURN client (RFC 8656) for the relay. Built from this copy on every
platform; no distribution packages it.

- Release: libjuice v1.7.6 by Paul-Louis Ageneau, tag `v1.7.6` (commit
  `2c348b4b9c14541240a847503fc8ad2ea98417e9`) of https://github.com/paullouisageneau/libjuice.
- Kept, unchanged: `LICENSE`, `include/`, `src/`. Left out: the tests, the fuzzer, the
  build files (ours is in `CMakeLists.txt`, `xpjuice`).
- Built static (`JUICE_STATIC`), without Nettle (`USE_NETTLE=0`: its own SHA and HMAC). The
  STUN/TURN server in `server.c` stays in: the netplay tests use it as a local relay.
- Its own tests were run on this release, from its checkout, before it came in; they are
  not part of our build.
- License: Mozilla Public License 2.0 (`LICENSE`), credited in `LICENSE_LIBJUICE`. Changes
  to these files would have to be published under the same license.

To update: replace `include/` and `src/` with the new tag's, compare `src/` against the
source list in `CMakeLists.txt`, run libjuice's tests from its own checkout.
