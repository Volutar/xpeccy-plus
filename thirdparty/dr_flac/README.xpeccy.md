# dr_flac in Xpeccy+

The drive sound's recordings (`res/drives/`) are FLAC; dr_flac decodes them when the sound
is loaded (`src/xcore/drivesound.cpp`).

- Release: dr_flac v0.13.4 by David Reid, tag `flac-0.13.4` (commit
  `806ee9ada8ca9827b22f76827f739c290f37ba48`) of https://github.com/mackron/dr_libs,
  `dr_flac.h` sha256 `b8078eeb5d523502eb7964508cd7ec8450bc79d383bec90aa17fd9e2fefd9c24`.
- Kept, unchanged: `dr_flac.h`. Ours: `dr_flac.c`, the implementation in a unit of its own,
  with `DR_FLAC_NO_STDIO` and `DR_FLAC_NO_OGG` (from memory only, no Ogg).
- Built as the static library `xpdrflac`.
- License: public domain (Unlicense) or MIT No Attribution, at the user's choice (the end of
  `dr_flac.h`); taken as public domain, credited in `LICENSE_DRFLAC`.

To update: replace `dr_flac.h` with the new release tag's.
