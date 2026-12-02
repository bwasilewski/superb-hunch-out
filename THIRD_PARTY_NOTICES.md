# Third-party notices

This project's own code is under the MIT licence (see `LICENSE`). It builds on, was informed by, or links against the
work of others. Anything whose licence requires a notice to accompany this repository is reproduced in full below.

| Component | How it is used | Licence | In this repository? |
|---|---|---|---|
| **ares** (S-DSP) | `emu/dsp.c` follows its algorithm and documented hardware quirks | ISC | Algorithm only, as an independent rewrite (notice below) |
| **SDL2** | Window, input, audio; linked dynamically by the front end | zlib | No (installed by the user's system) |
| **cc65** | Assembler and linker for the byte-identical check | zlib | No (built locally into `tools/cc65/`, git-ignored) |
| **SingleStepTests** (65816, SPC700) | Conformance vectors for the CPU and sound CPU | See their repositories | No (downloaded on demand into `build/`) |
| **Yoshifanatic1's Super Punch-Out!! disassembly** | Reference for work-RAM addresses | GPL-3.0 | No code used (see below) |
| **Super Punch-Out!! Special Edition** (gallaux) | Reference for how the Time Attack menu is organised | CC BY-NC 4.0 | No code or data used (see below) |

---

## ares: ISC licence

`emu/dsp.c` is an independent C rewrite that follows the algorithm and the documented hardware quirks of ares' S-DSP
implementation (`ares/sfc/dsp/`), including the Gaussian-table formula, the counter and envelope rate tables, the BRR
filters, the 32-tick pipeline schedule and the echo and FIR handling. Source: <https://github.com/ares-emulator/ares>

```
ares

Copyright (c) 2004-2025 ares team, Near et al

Permission to use, copy, modify, and/or distribute this software for any
purpose with or without fee is hereby granted, provided that the above
copyright notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
```

---

## SDL2: zlib licence

Linked dynamically by the desktop front end. SDL is not included in this repository. Source: <https://libsdl.org>

The Android build (`tools/build_android.sh`) downloads the SDL2 2.32.10 source into `android/third_party/` (git-ignored)
and compiles it, together with its Java classes (`org.libsdl.app.*`), into the app. The same notice applies.

The Gradle wrapper in `android/gradle/wrapper/` and `android/gradlew*` was copied from SDL's `android-project`
template. Gradle is licensed under the Apache License 2.0 (<https://gradle.org>).

```
Simple DirectMedia Layer
Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

---

## cc65

Used only as a development tool to reassemble the converted sources and confirm they are byte-identical to the
original ROM. It is built locally into `tools/cc65/`, which is git-ignored, and nothing from it is distributed here.
Source and licence: <https://github.com/cc65/cc65>

## SingleStepTests

The 65816 and SPC700 test vectors are downloaded on demand by `tools/fetch_sst.py` and `tools/fetch_spc_sst.py`, used
only for testing, and never committed. Source and licences: <https://github.com/SingleStepTests>

---

## References that contributed facts, not code

These were consulted. No source code, data tables or text were copied from them. They are credited because the
addresses and layouts in `docs/ram_map.md` started from them, and every address listed there was re-checked in this
emulator before being recorded.

- **Yoshifanatic1, Super Punch-Out!! Disassembly** (GPL-3.0), `SPO/RAM_Map_SPO.asm`:
  <https://github.com/Yoshifanatic1/Super-Punch-Out-Disassembly>. It gave the starting list of work-RAM addresses for
  stamina, the bout clock and related values. Addresses are facts about the game, and are not copyrightable text.
- **gallaux, Super Punch-Out!! Special Edition** (CC BY-NC 4.0), `doc/TECHNICAL.md`:
  <https://github.com/gallaux/super-punch-out-special-edition>. Consulted for how the mode-select and Time Attack
  screens are organised. Nothing from it is included here.

If either author would like the credit worded differently, or the reference removed, please open an issue.

---

## Original work

- `port/font5x7.h` is generated by `tools/gen_font5x7.py`, which holds the glyph bitmaps for the menu's five-by-seven
  pixel font. It was written for this project.
- Everything else under `emu/`, `port/` and `tools/` was written for this project, apart from the ares-informed
  algorithm noted above.

*Super Punch-Out!!* is a trademark and copyrighted work of Nintendo. This is an unofficial fan project, not
affiliated with or endorsed by Nintendo or any rights holder.
