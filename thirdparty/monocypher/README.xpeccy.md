# Monocypher in Xpeccy+

Netplay seals its packets with Monocypher: X25519 to agree on keys, BLAKE2b to derive them,
XChaCha20-Poly1305 to seal, Argon2 to turn a session's password into a key.

- Release: Monocypher 4.0.3 by Loup Vaillant and contributors, tag `4.0.3` (commit
  `ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f`) of https://github.com/LoupVaillant/Monocypher.
- Kept, unchanged: `LICENCE.md`, `src/monocypher.c`, `src/monocypher.h`. Left out: the
  optional SHA-512/Ed25519 file, the tests, the documentation.
- License: 2-clause BSD or CC0, at the user's choice (`LICENCE.md`); taken under the BSD
  license, credited in `LICENSE_MONOCYPHER`.

To update: replace the two files with the new tag's.
