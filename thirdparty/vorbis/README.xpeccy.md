# libogg and libvorbis in Xpeccy+

The slide show's music comes from ZXArt as Ogg Vorbis; `src/xcore/tune.cpp` decodes it.

- Releases by the Xiph.Org Foundation, https://downloads.xiph.org/releases/:
  - `ogg/libogg-1.3.6.tar.gz`, sha256
    `83e6704730683d004d20e21b8f7f55dcb3383cdf84c0daedf30bde175f774638`, in `ogg/`;
  - `vorbis/libvorbis-1.3.7.tar.gz`, sha256
    `0e982409a9c3fc82ee06e08205b1355e5c6aa4c36bca58146ef399621b0ce5ab`, in `vorbis/`.
- Kept: the sources of the two libraries and `vorbisfile.c`, their headers and
  `COPYING`; no encoder (`vorbisenc.c`), no tools. Ours: `ogg/include/ogg/config_types.h`, which
  configure would write.
- **Changed**, one line in `vorbis/lib/codebook.c`: a codebook of more than 16384 entries, or of more than
  65536 values (entries times dimensions), is refused. A few bytes in a file can ask for millions of
  either, and the program died: `vorbis_book_init_decode()` has two arrays of the entries on the
  stack, `_book_unquantize()` does not check its calloc of the values. The encoder's largest book
  has 6561 entries and 52488 values; 256 books, the most in a file, take 64 MB. `tests/core/tunes`
  has such files (`book.ogg`, `values.ogg`).
- Built as one static library, `xpvorbis`.
- License: 3-clause BSD, the text in `LICENSE_VORBIS`.
- 1.3.7 has an open bug, CVE-2026-137078: `ov_time_tell()` reads out of bounds after a failed seek.
  We neither seek (the file is given as a stream) nor call it. Keep it so, or take a fixed release.

To update: replace the files by the new releases' of the same names, and put the change back in.
