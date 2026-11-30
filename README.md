# Superb Hunch Out

**An unofficial native port of the SNES boxing game *Super Punch-Out!!* (USA), built by statically recompiling the
game's code to C.** Bring your own ROM.

*Superb Hunch Out* is a fan project and a joke of a name. It is not the game, and it is not affiliated with or endorsed
by Nintendo.

It is built from **your own copy of the ROM**, with modern options on top: widescreen, rebindable controls, picture filters, rewind, colour customisation, cheats,
turbo and more.

It is not an emulator you load other games into. A static recompiler turns this one game's 65816 code into C, and a
small hardware core (CPU, SPC700, S-DSP, PPU) runs everything the recompiled code doesn't cover. Timing is identical
between the recompiled and interpreted paths.

> **This repository does not contain the game.** You must supply your own legally obtained ROM. No ROM, game code,
> audio or save data is distributed here, and the build refuses to produce anything without your file. The only game
> imagery in the repository is the handful of [screenshots](#screenshots) illustrating the port.
>
> **This is a personal, educational project.** It exists to study how the game works and to explore static
> recompilation. It is not intended for piracy and is not a way to get the game. See [Legal](#legal).

**Status:** works on Linux, and is tested by the author there. There are **no Windows, macOS or Android builds yet**
(see [Platforms](#platforms)).

---

## Contents

- [Quick start](#quick-start)
- [Screenshots](#screenshots)
- [Platforms](#platforms)
- [Features](#features)
- [Controls](#controls)
- [The options menu](#the-options-menu)
- [Configuration files](#configuration-files)
- [Command line](#command-line)
- [Building and requirements](#building-and-requirements)
- [How it works](#how-it-works)
- [Verification](#verification)
- [Testing](#testing)
- [Project layout](#project-layout)
- [Roadmap](#roadmap)
- [Credits](#credits)
- [Legal](#legal)

---

## Quick start

You need the USA ROM with this SHA-1:

```
3604c855790f37db567e9b425252625045f86697
```

```sh
mkdir -p baserom
cp /path/to/your/rom.sfc baserom/spo_usa.sfc
sha1sum baserom/spo_usa.sfc            # must match the hash above

tools/regen_port.sh                    # generates the C from your ROM and builds (about 1-2 minutes)
build/port/spo baserom/spo_usa.sfc     # play
```

Press **F1** (or the gamepad **Home** button) in game for the options menu. Everything in it is saved automatically.

The recompiled C (`port/gen/`) is generated from your ROM on your machine and is never committed.

---

## Screenshots

| Original 4:3 | Widescreen (16:9) |
|:---:|:---:|
| ![The original 4:3 picture](docs/screenshots/original-4x3.png) | ![The same moment in widescreen](docs/screenshots/widescreen.png) |
| The original picture. | The same moment: the PPU draws more of the ring instead of stretching. |

| CRT filter | Knockdown count |
|:---:|:---:|
| ![The CRT filter](docs/screenshots/crt-filter.png) | ![The knockdown-count effects](docs/screenshots/knockdown-count.png) |
| One of five picture filters, with integer scaling available. | The count's translucency and italic skew are reproduced. |

| Default colours | Custom gloves and shorts |
|:---:|:---:|
| ![Default gloves and shorts](docs/screenshots/colors-default.png) | ![Custom gloves and shorts](docs/screenshots/colors-custom.png) |
| The game's own colours. | Any colour for the gloves and the shorts, set in the menu. |

| Options menu (F1 / Home) | Cheats, turbo and macro |
|:---:|:---:|
| ![The options menu](docs/screenshots/menu-main.png) | ![The cheats, turbo and macro rows](docs/screenshots/menu-cheats-turbo.png) |
| Colours, picture, rewind, fast-forward and audio. | Further down the same menu. |

![Fast-forward banner](docs/screenshots/fast-forward.png)

*The banner in the corner shows the fast-forward speed while the button is held.*

These screenshots show the game running, so they contain its artwork. They are here only to illustrate this port, and
will be removed on request. See [Legal](#legal).

---

## Platforms

| Platform | Status |
|---|---|
| **Linux** | Works. Built and tested by the author. |
| **Windows** | Not built. Planned: a CMake and MinGW-w64 build. The front end still uses a few POSIX-only calls (config and screenshot paths, `mkdir`, `strcasecmp`, `strtok_r`) that need replacing first. |
| **Android** | Not built. Planned: an SDL2 activity, touch controls and a ROM file picker. |
| **macOS** | Not planned yet. The code uses SDL2 and plain C, so a port should be possible, but nobody has tried it. |

None of these has been attempted yet, so don't expect a download. Pull requests are welcome once the Linux version is
public.

---

## Features

### Presentation
- **Widescreen** (16:9 by default, any ratio via `--widescreen W:H`, toggle with F10). The picture is rendered wider
  by the PPU itself, and the ring backdrop is slid so the wide view never runs off the artwork. It never changes game
  state, and at 4:3 the output is byte-identical to the original. Ratios wider than about 19:9 would run past the
  backdrop art.
- **Picture filters:** nearest, smooth, sharp, scanlines, CRT. **Integer scaling** with black borders. (F3 cycles
  filters.)
- **Knockdown-count effects** (the translucency and italic skew on the count) are reproduced.
- **Gloves and shorts colours.** Pick a preset or build a custom RGB colour with a live preview. Recolouring happens at
  render time, only in fights. (F6 / F7 cycle, Shift goes backwards.)
- **Screenshots** (F12) as PNG, and on-screen messages for every hotkey.

### Controls
- **Fully rebindable** keyboard, gamepad and raw-joystick bindings, in the menu or in `input.cfg`.
- **Gamepads** map by position, so a Nintendo-layout pad reports the right buttons. Unmapped pads fall back to the raw
  joystick. `--list-pads` shows what is detected.
- **Dodge on the shoulder buttons** by default (the game ignores the SNES L/R buttons, so they would be wasted).
- **Turbo** auto-repeat for chosen buttons, and a **one-slot macro** recorder (see [Controls](#controls)).

### Playing
- **Rewind** (hold Backspace or the left trigger) with 0 to 60 seconds of history, about 2 KB per frame.
- **Save states** in 9 slots (keys 1-9 pick, F5 saves, F9 loads), and normal battery saves (`.srm`).
- **Fast-forward** (hold Tab or the right trigger) at 2x, 4x or 8x, with an on-screen speed banner.
- **Pause** (P), **auto-pause** when the window loses focus, **mute** (M), fullscreen (F11).
- **Reset game** and **Quit game** from the menu, each with a confirmation. A reset keeps your battery save.

### Audio
- **Volume**, **stereo width**, a **low-pass** filter, and a choice of **sample interpolation** (the real chip's
  Gaussian filter by default, or the brighter linear or cubic). With the defaults the sound matches the hardware's
  algorithm exactly. Per-voice muting is available through the config file.

### Cheats
- **Infinite stamina** (only during a bout) and **custom RAM patches** (`ADDR:VALUE` lines written every frame).
  See `docs/ram_map.md` for the verified addresses.

Anything that changes the game (cheats, turbo, macros) is treated as "assisted" play, so future stats and records can
keep it apart.

---

## Controls

### Default keyboard

| Key | Action |
|---|---|
| Arrow keys | D-pad |
| Z / X | B / A |
| A / S | Y / X |
| Q / W | L / R (dodge left / right) |
| Enter | Start |
| Right Shift | Select |
| F1 | Options menu |
| Esc | Quit (or close the menu) |
| P | Pause |
| M | Mute |
| Tab (hold) | Fast-forward |
| Backspace (hold) | Rewind |
| 1-9 | Choose save-state slot |
| F5 / F9 | Save / load state in the chosen slot |
| F3 | Next picture filter |
| F6 / F7 | Next gloves / shorts colour (Shift for previous) |
| F10 | Widescreen on / off |
| F11 | Fullscreen |
| F12 | Screenshot |
| F2 | Turbo on / off |
| F4 | Start / stop recording a macro |
| F8 | Play (or cancel) the macro |

### Default gamepad

The face buttons map by position: south = B, east = A, west = Y, north = X. Shoulder buttons dodge. Back = Select,
Start = Start, **Home** (or right-stick click) opens the menu, the left trigger rewinds and the right trigger
fast-forwards.

Everything above can be rebound from **F1 -> CONTROLS** (A replaces a binding, Y adds one) or in `input.cfg`.
`build/port/spo --dump-input-config` prints the full list of names and the defaults.

### Turbo and macro

- **Turbo:** a chosen set of buttons (`Y B`, `B`, `Y`, `A X` or all face buttons) alternates pressed and released
  while held. The speed is adjustable. Turn it on with F2 or in the menu. A small `[TURBO]` tag shows in the window
  title.
- **Macro:** press F4, perform some inputs, press F4 again to save them (up to 60 seconds, idle time at both ends is
  trimmed). F8 plays them back, merged with whatever you press at the same time, and F8 again cancels. It is stored in
  `turbo.cfg`.
- Both run once per emulated frame, so they are frame-accurate even in fast-forward.

---

## The options menu

Open with **F1** or the gamepad **Home** button. Up / Down choose a row, Left / Right change the value, A confirms,
B or Esc backs out.

| Row | What it does |
|---|---|
| Gloves, Shorts | Colour presets, or A for a custom RGB colour |
| Filter, Widescreen, Integer scale | Picture settings |
| Rewind | Length of history (off, 10, 20, 40 or 60 seconds) |
| Fast forward | 2x, 4x or 8x |
| Auto pause | Pause when the window loses focus |
| Volume, Interpolation, Low pass, Stereo | Audio |
| Inf stamina, RAM patches | Cheats |
| Turbo, Turbo keys, Turbo speed, Macro | Turbo and the macro slot |
| Controls | The rebinding screen |
| Reset colors | Back to the game's own colours |
| Reset game, Quit game | With a yes / no confirmation |

---

## Configuration files

Settings live in `~/.config/spo/` (or `$XDG_CONFIG_HOME/spo/`). They are plain `key = value` text, are written by the
menu, and are safe to edit by hand. Each has a command-line override (see below).

| File | Contents |
|---|---|
| `input.cfg` | Button and action bindings |
| `video.cfg` | Filter, widescreen, integer scale, rewind length, fast-forward speed, auto-pause |
| `colors.cfg` | Gloves and shorts colours |
| `audio.cfg` | Volume, interpolation, low-pass, stereo width, voice mutes |
| `cheats.cfg` | Infinite stamina, custom RAM patches |
| `turbo.cfg` | Turbo set and rate, the stored macro |

Next to your ROM the game writes `<rom>.srm` (the battery save), `<rom>.state` (state slot 1) and `<rom>.N.state`
(slots 2-9). Screenshots go to `~/Pictures/spo`, or `./screenshots` if that folder doesn't exist.

> **Save states hold raw emulated memory, which includes game data.** They are git-ignored here. Don't share them.

Examples:

```
# input.cfg: one SNES button per line, bindings separated by commas
b = key:Z, pad:south, joy:0

# audio.cfg
interpolation = cubic
lowpass = soft

# cheats.cfg
infinite_stamina = on
ram = 089C:FF        # applied only when custom_ram = on
custom_ram = on
```

---

## Command line

```
build/port/spo ROM [options]
```

| Option | Meaning |
|---|---|
| `--scale N` | Initial window scale |
| `--vsync` | Use the display's vertical sync |
| `--par` | Stretch to the SNES pixel aspect ratio |
| `--interp` | Use the interpreter only (no recompiled blocks); slower, for comparison |
| `--widescreen [W:H]`, `--no-widescreen` | Widescreen ratio, or the original 4:3 |
| `--filter nearest\|smooth\|sharp\|scanlines\|crt` | Picture filter |
| `--integer-scale`, `--no-integer-scale` | Whole-number scale factors only |
| `--rewind SECONDS` | History length |
| `--gloves COLOR`, `--shorts COLOR`, `--list-colors` | Player colours |
| `--state FILE` | Load a state file at start |
| `--mute` | No sound |
| `--record FILE` | Write the pad the game saw on every frame to FILE (button presses only, no game data), so a real play session can be replayed and verified (see [Verification](#verification)) |
| `--list-pads` | Print the detected controllers and exit |
| `--test-input` | Print SNES buttons as you press them (Esc quits); handy for checking bindings |
| `--dump-input-config` | Print the default bindings and exit |
| `--input-config`, `--video-config`, `--colors-config`, `--audio-config`, `--cheats-config`, `--turbo-config FILE` | Use a different config file |
| `--frames N`, `--bmp FILE` | Headless self-test: run N frames and save the last one (used by the tests) |

Headless runs need `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`. Always pass the `--*-config` overrides in scripts,
because menu and hotkey code saves to `~/.config/spo/`.

---

## Building and requirements

**To play (Linux):**

- a C compiler and `make`
- SDL2 development files (for example `sdl2` on Arch / Manjaro, `libsdl2-dev` on Debian / Ubuntu)
- Python 3 (the generator scripts use only the standard library; run them with `python3 -I`)
- your ROM at `baserom/spo_usa.sfc`

Then `tools/regen_port.sh` generates `port/gen/` from the ROM and builds `build/port/spo`. After editing C code,
`make -C port -j8` is enough.

**Optional, for the byte-for-byte verification:**

- `cc65` (the assembler `ca65` and linker `ld65`), built into `tools/cc65/`, to run `make compare`. This reassembles
  the converted bank sources and checks that the output is identical to your ROM.
- `tools/regen.sh` generates those bank sources (`src/bank_*.s`) from your ROM and `analysis/coverage.txt`.

**Generated, never committed:** `port/gen/` (recompiled C), `src/bank_*.s` (disassembly), `build/`, `baserom/*.sfc`,
`*.srm`, `*.state`.

Other platforms: see [Platforms](#platforms).

---

## How it works

```
 your ROM --+--> tools/disasm.py ----> src/bank_XX.s     (verifies byte-identical with cc65: make compare)
            |
            +--> tools/recomp.py ----> port/gen/*.c      (65816 basic blocks as C)
                                           |
        emu/ (CPU, SPC700, S-DSP, PPU) <---+--- port/runtime.c (runs recompiled blocks, falls back to the interpreter)
                       |
                       +--> port/ (SDL2 front end: window, input, menu, audio, filters, rewind, ...)
```

- **Emulation core (`emu/`).**
  - `cpu.c` and `cpu_ops.h`: the 65816. It passes all 294,346 SingleStepTests vectors.
  - `spc700.c`: the sound CPU. It passes all 199,703 SingleStepTests vectors.
  - `dsp.c`: the S-DSP, an independent rewrite that follows the ares implementation (see [Credits](#credits)).
  - `ppu.c`, `ppu_render.c`: background modes 0-3, sprites, HDMA, sub-screen, colour math and windows. Mosaic, hi-res
    and Mode 7 are not implemented because the game doesn't use them. Widescreen and recolouring live here.
  - `snes.c`: bus, DMA / HDMA, timing and the audio glue.
- **Static recompiler (`tools/recomp.py`).** Turns the 65816 basic blocks that the game actually executes
  (`analysis/coverage.txt`) into C. Recompiled and interpreted code share one cost model, so timing is identical.
- **Hybrid runtime (`port/runtime.c`).** Runs recompiled blocks. It falls back to the interpreter for code in RAM,
  unknown jump targets and any guard failure.
- **Front end (`port/`).** `main.c` (window, loop, hotkeys, states), `input.c` (bindings), `menu.c` (the F1 menu and
  its font), `colors.c`, `filter.c`, `settings.c`, `audio.c`, `hooks.c` (cheats), `turbo.c`, `rewind.c`, `png.c`.

Design rules that matter if you work on the code:

- **Don't change the layout of the `Snes` struct casually.** Save states are raw copies guarded by `sizeof`, so a layout
  change invalidates every saved state. Front-end options live in globals instead.
- **Defaults must leave the game exactly as it was.** Every new option is off or neutral by default, and the emulation
  hashes must stay identical.
- **Never commit ROM-derived data.**

---

## Verification

The claim is narrow and measured: **the recompiled build behaves identically to the interpreter, frame for frame, on
everything checked so far.** It is *not* a claim of hardware accuracy.

**What is compared.** `tools/lockstep.sh` runs the same input through the interpreter (`build/emu/runner`) and the
recompiled build (`build/port/runner_recomp --recomp`), and on **every frame** compares hashes of:

- the full machine state: work RAM, save RAM, video RAM, sprite memory, palettes, sound RAM and the DSP registers
- every audio sample produced so far
- the CPU registers, cycle count, scanline and the PPU registers that shape the picture
- the rendered picture itself

**What was checked** (the default suite, all five runs passing, 51,000 frames each side):

| Run | Frames | What it exercised |
|---|---|---|
| Scripted menu navigation into a bout | 3,000 | The menus, then 1,535 frames inside a bout (no punch connects in this one) |
| Fight-fuzz, 4 seeds | 12,000 each | Random punches, dodges and movement inside bouts: both boxers hurt, up to 3 knockdowns, wins and losses |

Each run prints what it covered, so a pass can be judged by what it exercised rather than only by the word "pass".
Across the fight-fuzz runs the player was hurt in tens of thousands of frames and the opponent in a similar number,
with knockdowns on both sides and bouts that ended in both a win and a loss.

**The check can fail.** Two deliberate negative controls were run: changing only the glove colour on one side is
caught as `picture differs` at the first fight frame, and giving one side different input is caught as
`state differs` on frame 0.

**Beneath that:**

- the CPU core passes all 294,346 SingleStepTests 65816 vectors, and the SPC700 all 199,703 of theirs
- every generated block is fuzzed against the interpreter (`make -C port fuzz`)

**What this does not show:**

- **Not hardware.** The reference is this project's own interpreter, validated against public test vectors. The
  picture and sound hardware are not compared with captures from a real console.
- **Limited scenes.** The scripted and fuzzed inputs only reach the first bout of a new game (the Minor Circuit).
  Later opponents, the other circuits, and the results and ending screens are not yet covered. Recorded play sessions
  (below) are how that gets extended.
- **Coverage-driven recompilation.** Only code seen executing during exploration is recompiled (see
  `analysis/coverage.txt`). Anything else runs on the interpreter, so a path no one has reached yet is covered by the
  interpreter's conformance tests but not by this lockstep check.

**Check your own play.** Record a session and add it to the check:

```sh
build/port/spo baserom/spo_usa.sfc --record my-session.inp     # play, then quit
tools/lockstep.sh --replay my-session.inp
```

The recording holds only button presses. It starts from power-on, and a reset in the menu starts a fresh one. The
more varied the play (other opponents and circuits, winning, losing, the results screens), the more the check covers,
and a session that finds a difference is a bug report worth having. Useful options: `--quick` for a shorter suite,
`--seeds "1 2 3"` and `--frames N` for the fuzz runs.

---

## Testing

| Command | What it checks |
|---|---|
| `make -C emu test` | 65816 conformance (downloads the vectors once; needs network) |
| `make -C emu test-spc` | SPC700 conformance (same) |
| `make -C port fuzz` | Every recompiled block against the interpreter |
| `make -C port test-input` | Controls rebinding logic with a fake keyboard |
| `make -C port test-rewind` | 900 real frames recorded, stepped back, every state byte-identical |
| `make -C port test-audio` | Audio options, and each interpolation mode against the real emulator |
| `make -C port test-hooks` | Cheats config and infinite stamina against the real emulator |
| `make -C port test-turbo` | Turbo and macro logic |
| `tools/lockstep.sh` | Per-frame comparison of the recompiled build against the interpreter (see [Verification](#verification)) |

The ROM-dependent tests skip themselves if `baserom/spo_usa.sfc` is missing.

**Interpreter versus recompiled equivalence.** Run `build/emu/runner` (interpreter) and `build/port/runner_recomp
--recomp` with identical `--input` and `--hash 50` arguments and compare the output. The hashes include audio. After
touching timing or PPU code, the 256-wide picture output must also be unchanged. The input format for scripted runs
(`FRAME:MASK:HOLD,...`) and example commands are in `docs/PIPELINE.md`.

---

## Project layout

```
emu/            hardware core and its conformance tests, plus a headless runner
port/           SDL2 front end, runtime, menu, settings, cheats, turbo, rewind, tests
tools/          disassembler, recompiler, generators, regeneration scripts
analysis/       coverage.txt: which instructions the game executes (drives the disassembler and recompiler)
docs/           PIPELINE.md (build pipeline), ram_map.md (work-RAM addresses)
LICENSE         MIT licence for this project's own code
THIRD_PARTY_NOTICES.md   credits and the licence notices that must accompany them
src/            converted bank sources (generated from your ROM)
baserom/        put your ROM here (git-ignored); spo_usa.sha1 is the expected hash
```

---

## Roadmap

Done: widescreen, input remapping, gloves and shorts colours, filters and scaling, rewind, save slots, audio options,
cheats (infinite stamina, RAM patches), turbo and macro, fast-forward banner, reset and quit.

Planned:

- Training mode, difficulty presets, boss rush and time attack, a stats screen. These need more reverse engineering
  of the game's state (current opponent, circuit, round state, damage and AI tables); see `docs/ram_map.md`.
- HUD margin panels for widescreen, a configurable message position.
- Frame pacing options, including run-ahead for lower input latency.
- Windows and Android builds, with a first-run ROM picker and hash check.
- Bug fixes behind an "original behaviour" toggle.

---

## Credits

- **ares** (ISC licence): `emu/dsp.c` follows the algorithm and documented hardware quirks of ares' S-DSP. The full
  notice is in `THIRD_PARTY_NOTICES.md`.
- **SingleStepTests** (65816 and SPC700): conformance vectors, downloaded on demand and never committed.
- **Yoshifanatic1's Super Punch-Out!! disassembly**: its RAM map was the starting point for `docs/ram_map.md`; every
  address listed there was re-checked in this emulator. No code was copied. See `THIRD_PARTY_NOTICES.md`.
- **cc65**: assembler and linker for the byte-identical check.
- **SDL2**: window, input and audio.

---

## Legal

*Super Punch-Out!!* is a trademark and copyrighted work of Nintendo. This project is an independent, unofficial
fan project and is not affiliated with or endorsed by Nintendo.

This project is for **educational and personal use only**. This repository contains **original code and tooling**, plus
a few screenshots in `docs/screenshots/` that show the game running (so they contain its artwork, and are included only
to illustrate the port; they will be removed on request). It contains no ROM, no game code, no audio, no save data and
no save states. The disassembly (`src/bank_*.s`) and the
recompiled C (`port/gen/`) are derived from the game, so they are **generated on your own machine from your own ROM**
and are git-ignored; they are never part of this repository. You must provide your own legally obtained copy of the
game for anything here to run.

Do not open issues or pull requests that attach ROMs, save states, disassembly output or other copyrighted material,
and please don't share any of those files.

This project's own code is released under the [MIT licence](LICENSE). That licence does not cover the game or anything
derived from it. Third-party credits and notices are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
