# Superb Hunch Out

An unofficial native port of the SNES game *Super Punch-Out!!* (USA). It statically recompiles the game's 65816 code to
C, so it runs as an ordinary program on Linux and Android. It is a fan project, not affiliated with or endorsed by
Nintendo.

You need your own copy of the ROM. This repository contains no game code, art, audio or saves, and the build won't
produce anything without your file. More on that in [Legal](#legal).

On top of the original game it adds widescreen, rebindable controls, picture filters, rewind, custom glove and shorts
colours, cheats, turbo, fast-forward and touch controls. It isn't a general emulator: one game's code is recompiled, and a
small hardware core (CPU, SPC700, S-DSP, PPU) runs everything else.

**Status:** Linux is the main platform and the one the author tests on. Android builds and runs, on an emulator and on a
Pixel 9 Pro. Its touch controls are new and haven't had much play. Windows builds exist but are untested; macOS doesn't exist yet. See
[Platforms](#platforms).

## Contents

- [Quick start](#quick-start)
- [Platforms](#platforms)
- [Features](#features)
- [Controls](#controls)
- [The options menu](#the-options-menu)
- [Configuration files](#configuration-files)
- [Command line](#command-line)
- [Building](#building)
- [How it works](#how-it-works)
- [Verification](#verification)
- [Testing](#testing)
- [Project layout](#project-layout)
- [Roadmap](#roadmap)
- [Credits](#credits)
- [Legal](#legal)

## Quick start

The ROM must be the USA release, with this SHA-1:

```
3604c855790f37db567e9b425252625045f86697
```

```sh
mkdir -p baserom
cp /path/to/your/rom.sfc baserom/spo_usa.sfc
sha1sum baserom/spo_usa.sfc            # should print the hash above

tools/regen_port.sh                    # generates the C from your ROM and builds (1-2 minutes)
build/port/spo baserom/spo_usa.sfc     # play
```

Press **F1** (the gamepad Home button, or click either stick) for the options menu. Everything in it is saved automatically.

## Platforms

| Platform | Status |
|---|---|
| Linux | Works. Built and tested by the author. |
| Android | Builds and runs; see [Android](#android) below. |
| Windows | Cross-compiled with MinGW-w64: `tools/build_windows.sh` (interpreter-only, 64-bit, SDL2 fetched for you; see docs/RELEASING.md). Not yet run on real Windows. Settings go in `%APPDATA%\spo`. |
| macOS | Not planned yet. It's SDL2 and plain C, so it should be possible, but nobody has tried. |

There are no downloads for any platform. You build it yourself from your own ROM.

### Android

```sh
tools/build_android.sh                     # generates port/gen from baserom/spo_usa.sfc, then builds the APK
tools/build_android.sh --interp-only       # skips the generated code entirely
tools/build_android.sh --release           # the publishable build: interpreter-only, signed with your release key (docs/RELEASING.md)
ABIS=arm64-v8a,x86_64 tools/build_android.sh
adb install -r android/app/build/outputs/apk/debug/app-debug.apk
```

You need a JDK 17 (`JAVA_HOME`), the Android SDK with platform 34, build-tools, CMake 3.22.1 and NDK 26.3.11579264
(`ANDROID_HOME`), and a network connection for SDL2 and Gradle. The APK is debug-signed, for sideloading.

On first launch the app asks you to pick your ROM. It checks the SHA-1, then keeps a private copy in its own storage,
along with settings, saves and screenshots.

**Touch controls.** A D-pad, A/B/X/Y, L/R (dodge) and Start/Select, plus small buttons for rewind, fast-forward, save
state, load state and the menu. In landscape they sit over the sides of the picture. In portrait the picture goes at the
top and the controls go below it. By default they hide while a gamepad is attached, and come back for a few seconds
when you touch the screen. The **Touch controls** option (Controls page) can set them to always on or always off. Off
is for handhelds with built-in controls (a Retroid Pocket, an AYN Thor) and clamshell grips: nothing is drawn, touches
do nothing, and in portrait the picture still sits at the top of the screen where the grip doesn't cover it. With no
gamepad detected they still appear while the options menu is open, so they can be turned back on. The Android Back button opens the options menu.
The save, load and menu buttons act when you lift your finger while still on them, so a stray touch or a slide off the
button does nothing, and save and load are ignored while the menu is open.

**Two kinds of build.** The normal build embeds code recompiled from the game, so **keep that APK to yourself and don't
publish it.** The `--interp-only` build leaves that code out and runs everything on the interpreter, so the app contains
no game-derived code. On a Pixel 9 Pro, an unpaced run inside a bout managed 225 fps interpreted and 241 fps recompiled
(60 is real time), so the interpreter-only build is fast enough.

## Features

### Picture
- **Aspect ratio**: Auto by default, or 8:7, 4:3 or 16:9 (F10 cycles, `--aspect`). 8:7 is the original pixels
  unstretched, 4:3 is the shape the game had on a TV, and 16:9 adds extra picture on the sides. Auto looks at the screen:
  portrait or near 8:7 (such as the AYN Thor's lower screen) gets 8:7, near 4:3 gets 4:3, and anything wider gets a
  widescreen picture that matches it, up to about 19:9 (wider screens get thin bars). On Android it follows rotation
  and moving between screens. The PPU renders the extra width itself and the ring backdrop slides so the wide view
  never runs off the artwork. It never changes game state, and at 8:7 and 4:3 the output is byte-identical to the
  original. Any ratio with `--widescreen W:H`; ratios wider than about 19:9 would run past the backdrop art.
- **Filters**: nearest, smooth, sharp, scanlines and CRT (F3 cycles). **Integer scaling** with black borders.
- **Glove and shorts colours**: pick a preset or build an RGB colour with a live preview. Recolouring happens at render
  time and only in fights. F6 and F7 cycle, Shift goes backwards.
- **Screenshots** with F12, saved as PNG. Every hotkey shows an on-screen message.

### Playing
- **Rewind**: hold Backspace or the left trigger. History is 0 to 60 seconds, about 2 KB per frame.
- **Fast-forward**: hold Tab or the right trigger, at 2x, 4x or 8x, with a speed banner.
- **Save states** in 9 slots (keys 1-9 choose, F5 saves, F9 loads), plus normal battery saves (`.srm`).
- **Pause** (P), **auto-pause** when the window loses focus (off by default on desktop, on by default on Android), **mute** (M), fullscreen (F11).
- **Reset game** and **Quit game** in the menu, each with a confirmation. A reset keeps your battery save.

### Controls
- Keyboard, gamepad and raw-joystick bindings are all rebindable, in the menu or in `input.cfg`.
- Gamepads map by position, so a Nintendo-layout pad reports the right buttons. Retroid handhelds are treated the same way; if A/B/X/Y still come out swapped (Retroid's own button-layout setting can flip them), set **Face buttons** to swapped or normal in the Controls page. `--list-pads` shows what's detected.
- Dodge is on the shoulder buttons by default, since the game ignores the SNES L/R buttons otherwise.
- **Turbo** auto-repeat for chosen buttons, and a one-slot **macro** recorder. See [Controls](#controls).

### Audio
Volume, stereo width, a low-pass filter, and a choice of sample interpolation: the real chip's Gaussian filter by default,
or the brighter linear or cubic. With the defaults, the sound matches the hardware's algorithm exactly. Individual
voices can be muted from the config file.

### Cheats
Infinite stamina (during a bout only) and custom RAM patches, written as `ADDR:VALUE` lines applied every frame. The
verified addresses are in `docs/ram_map.md`. Cheats, turbo and macros count as "assisted" play, so future stats and
records can keep them apart.

## Controls

### Keyboard

| Key | Action |
|---|---|
| Arrow keys | D-pad |
| Z / X | B / A |
| A / S | Y / X |
| Q / W | L / R (dodge left / right) |
| Enter | Start |
| Right Shift | Select |
| F1 | Options menu |
| Esc | Quit, or close the menu |
| P | Pause |
| M | Mute |
| Tab (hold) | Fast-forward |
| Backspace (hold) | Rewind |
| 1-9 | Choose save-state slot |
| F5 / F9 | Save / load state in the chosen slot |
| F3 | Next picture filter |
| F6 / F7 | Next gloves / shorts colour (Shift for previous) |
| F10 | Next aspect ratio (auto, 8:7, 4:3, 16:9) |
| F11 | Fullscreen |
| F12 | Screenshot |
| F2 | Turbo on / off |
| F4 | Start / stop recording a macro |
| F8 | Play (or cancel) the macro |

### Gamepad

Face buttons map by position: south is B, east is A, west is Y, north is X. The shoulder buttons dodge. Back is Select,
Start is Start, and **Home** opens the menu (so does clicking either stick). The left trigger rewinds and the right trigger
fast-forwards. Saving and loading a state is on the options menu's top level, so no pad button can do it by accident.

To rebind anything, use **F1 → CONTROLS** (A replaces a binding, Y adds one) or edit `input.cfg`.
`build/port/spo --dump-input-config` prints every name and the defaults.

### Turbo and macro

- **Turbo** makes a chosen set of buttons (`Y B`, `B`, `Y`, `A X` or all face buttons) alternate pressed and released
  while held. The speed is adjustable. Turn it on with F2 or in the menu. A `[TURBO]` tag shows in the window title.
- **Macro**: press F4, play some inputs, press F4 again to save them (up to 60 seconds, idle time at both ends trimmed).
  F8 plays them back, merged with whatever you're pressing, and F8 again cancels. The macro is stored in `turbo.cfg`.
- Both run once per emulated frame, so they stay frame-accurate in fast-forward.

## The options menu

Open it with F1, the gamepad Home button, or by clicking either stick (or the Back button on Android). The stick clicks work with the touch controls off and don't affect the game. The top level lists pages. Up and Down
choose, A opens a page, and B or Esc goes back one level (from the top level it closes the menu). Inside a page, Left and
Right change the value and A confirms. Everything is saved automatically.

| Page | Rows |
|---|---|
| Video | Aspect (auto, 8:7, 4:3, 16:9), Filter, Integer scale |
| Audio | Volume, Interpolation, Low pass, Stereo |
| Controls | Touch controls (auto, on, off), Face buttons (auto, swapped, normal), Buttons (the rebinding screen), Turbo, Turbo keys, Turbo speed, Macro |
| Gameplay | Rewind (off, 10, 20, 40 or 60 seconds), Fast forward (2x, 4x, 8x), Auto pause, Inf stamina, RAM patches |
| Colors | Gloves and Shorts (presets, or A for a custom RGB colour), Reset colors |
| Save state, Load state | On the top level: Left and Right choose the slot (1-9), A saves or loads it |
| Reset game, Quit game | Each asks yes or no first |

## Configuration files

Settings are plain `key = value` text in `~/.config/spo/` (or `$XDG_CONFIG_HOME/spo/`). The menu writes them, and you can
edit them by hand. Each one has a command-line override. Set `SPO_CONFIG_DIR` to use a different folder.

| File | Contents |
|---|---|
| `input.cfg` | Button and action bindings |
| `video.cfg` | Filter, aspect, integer scale, rewind length, fast-forward speed, auto-pause, touch controls, face buttons (an old `widescreen = on/off` line is still read) |
| `colors.cfg` | Gloves and shorts colours |
| `audio.cfg` | Volume, interpolation, low-pass, stereo width, voice mutes |
| `cheats.cfg` | Infinite stamina, custom RAM patches |
| `turbo.cfg` | Turbo set and rate, the stored macro |

Next to your ROM the game writes `<rom>.srm` (battery save), `<rom>.state` (slot 1) and `<rom>.N.state` (slots 2-9).
Screenshots go to `~/Pictures/spo`, or `./screenshots` if that folder doesn't exist.

The battery save is written when it changes (checked every few seconds), when the app goes to the background and on
quit. Every file the game writes (saves, states, settings) is written to a temporary file and then renamed into place,
so a crash or a kill can't leave a half-written one.

> Save states hold raw emulated memory, which includes game data. They are git-ignored. Don't share them. A state only
> loads in the build that wrote it (same machine layout, so not between desktop and Android); it is checked before it is
> accepted, and a damaged or foreign file is refused without touching the running game.

The desktop build checks the ROM's SHA-1 at start-up. The recompiled code only matches the USA release, so any other ROM
is refused unless you pass `--interp` (interpreter, with a warning) or `--force`.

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

## Command line

```
build/port/spo ROM [options]
```

| Option | Meaning |
|---|---|
| `--scale N` | Initial window scale |
| `--vsync` | Use the display's vertical sync |
| `--aspect auto\|8:7\|4:3\|16:9\|W:H` | Picture shape (`--par` is the old name for 4:3) |
| `--touch auto\|on\|off` | On-screen touch controls |
| `--interp` | Interpreter only, no recompiled blocks. Slower, for comparison |
| `--force` | Run a ROM whose SHA-1 isn't the expected USA release on the recompiled code anyway (normally refused, since the blocks only match that ROM; `--interp` accepts any ROM, with a warning) |
| `--widescreen [W:H]`, `--no-widescreen` | Widescreen at a ratio (16:9 by default), or the original 8:7 |
| `--filter nearest\|smooth\|sharp\|scanlines\|crt` | Picture filter |
| `--integer-scale`, `--no-integer-scale` | Whole-number scale factors only |
| `--rewind SECONDS` | History length |
| `--gloves COLOR`, `--shorts COLOR`, `--list-colors` | Player colours |
| `--state FILE` | Load a state file at start |
| `--mute` | No sound |
| `--record FILE` | Write the pad the game saw on every frame (button presses only), so a play session can be replayed and checked. See [Verification](#verification) |
| `--list-pads` | Print the detected controllers and exit |
| `--test-input` | Print SNES buttons as you press them (Esc quits), for checking bindings |
| `--dump-input-config` | Print the default bindings and exit |
| `--input-config`, `--video-config`, `--colors-config`, `--audio-config`, `--cheats-config`, `--turbo-config FILE` | Use a different config file |
| `--frames N`, `--bmp FILE` | Headless self-test: run N frames and save the last one |

Headless runs need `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`. In scripts, always pass the `--*-config` overrides,
because the menu and hotkeys save to `~/.config/spo/`.

On Android the same options can be passed for testing:
`adb shell am start -n org.superbhunchout.spo/.RomPickerActivity --es args "--frames 3000 --mute"`.

## Building

For Linux you need a C compiler and `make`, the SDL2 development files (`sdl2` on Arch and Manjaro, `libsdl2-dev` on
Debian and Ubuntu), Python 3 (the generators use only the standard library, and run with `python3 -I`), and your ROM at
`baserom/spo_usa.sfc`.

`tools/regen_port.sh` generates `port/gen/` and builds `build/port/spo`. After editing C, `make -C port -j8` is enough.
Android is covered [above](#android).

For the optional byte-for-byte check you also need `cc65` (`ca65` and `ld65`) in `tools/cc65/`. `tools/regen.sh`
generates the bank sources (`src/bank_*.s`) from your ROM and `analysis/coverage.txt`, and `make compare` reassembles
them and checks the result is identical to your ROM.

Generated and never committed: `port/gen/`, `src/bank_*.s`, `build/`, `baserom/*.sfc`, `*.srm`, `*.state`, and the
Android build output and downloaded SDL2.

## How it works

```
 your ROM --+--> tools/disasm.py ----> src/bank_XX.s     (checked byte-identical with cc65: make compare)
            |
            +--> tools/recomp.py ----> port/gen/*.c      (65816 basic blocks as C)
                                           |
        emu/ (CPU, SPC700, S-DSP, PPU) <---+--- port/runtime.c (runs recompiled blocks, falls back to the interpreter)
                       |
                       +--> port/ (SDL2 front end: window, input, menu, audio, filters, rewind, touch, ...)
```

- **Emulation core (`emu/`)**
  - `cpu.c`, `cpu_ops.h`: the 65816. It passes all 294,346 SingleStepTests vectors.
  - `spc700.c`: the sound CPU. It passes all 199,703 vectors.
  - `dsp.c`: the S-DSP, an independent rewrite that follows ares (see [Credits](#credits)).
  - `ppu.c`, `ppu_render.c`: background modes 0-3, sprites, HDMA, sub-screen, colour math and windows. Mosaic, hi-res and
    Mode 7 aren't implemented because the game doesn't use them. Widescreen and recolouring live here.
  - `snes.c`: bus, DMA and HDMA, timing, and the audio glue.
- **Static recompiler (`tools/recomp.py`)** turns the 65816 basic blocks the game actually executes
  (`analysis/coverage.txt`) into C. Recompiled and interpreted code share one cost model, so timing is identical.
- **Hybrid runtime (`port/runtime.c`)** runs the recompiled blocks and falls back to the interpreter for code in RAM,
  unknown jump targets and any guard failure.
- **Front end (`port/`)**: `main.c` (window, loop, hotkeys, states), `input.c` (bindings), `touch.c` (on-screen controls),
  `menu.c` (the F1 menu and its font), `colors.c`, `filter.c`, `settings.c`, `audio.c`, `hooks.c` (cheats), `turbo.c`,
  `rewind.c`, `png.c`, `platform.h` (where config files live).

Rules to follow when changing the code:

- **Don't change the layout of the `Snes` struct casually.** Save states are raw copies guarded by `sizeof`, so a layout
  change invalidates every saved state. Front-end options live in globals instead.
- **Defaults must leave the game exactly as it was.** New options are off or neutral by default, and the emulation hashes
  must stay identical.
- **Never commit ROM-derived data.**

## Verification

The claim is narrow: **the recompiled build behaves identically to the interpreter, frame for frame, on everything
checked so far.** It is not a claim of hardware accuracy.

`tools/lockstep.sh` runs the same input through the interpreter (`build/emu/runner`) and the recompiled build
(`build/port/runner_recomp --recomp`). On every frame it compares hashes of:

- the full machine state: work RAM, save RAM, video RAM, sprite memory, palettes, sound RAM and the DSP registers
- every audio sample produced so far
- the CPU registers, cycle count, scanline and the PPU registers that shape the picture
- the rendered picture

The default suite runs five times, 51,000 frames each side, and all five pass:

| Run | Frames | What it exercised |
|---|---|---|
| Scripted menu navigation into a bout | 3,000 | The menus, then 1,535 frames inside a bout (no punch connects) |
| Fight-fuzz, 4 seeds | 12,000 each | Random punches, dodges and movement in bouts: both boxers hurt, up to 3 knockdowns, wins and losses |

Each run prints what it covered, so a pass can be judged by what it exercised and not only by the word "pass".

The check can fail. Two deliberate negative controls were run: changing only the glove colour on one side is caught as
`picture differs` at the first fight frame, and giving one side different input is caught as `state differs` on frame 0.

Beneath that, the CPU and SPC700 pass their public test vectors, and every generated block is fuzzed against the
interpreter (`make -C port fuzz`).

**What this doesn't show**

- It isn't hardware. The reference is this project's own interpreter, validated against public test vectors. Picture and
  sound haven't been compared with captures from a real console.
- The scripted and fuzzed inputs only reach the first bout of a new game (the Minor Circuit). Later opponents, the other
  circuits, and the results and ending screens aren't covered yet.
- Only code seen executing during exploration is recompiled (`analysis/coverage.txt`). Anything else runs on the
  interpreter, which is covered by its conformance tests but not by this check.

**Check your own play.** Record a session and add it to the check:

```sh
build/port/spo baserom/spo_usa.sfc --record my-session.inp     # play, then quit
tools/lockstep.sh --replay my-session.inp
```

The recording holds only button presses. It starts from power-on, and a reset in the menu starts a fresh one. The more
varied the play (other opponents and circuits, winning, losing, the results screens), the more it covers, and a session
that finds a difference is a bug report worth having. Useful options: `--quick` for a shorter suite, `--seeds "1 2 3"`
and `--frames N` for the fuzz runs.

## Testing

| Command | What it checks |
|---|---|
| `make -C emu test` | 65816 conformance (downloads the vectors once, so it needs a network) |
| `make -C emu test-spc` | SPC700 conformance (same) |
| `make -C port fuzz` | Every recompiled block against the interpreter |
| `make -C port test-input` | Controls rebinding logic with a fake keyboard |
| `make -C port test-rewind` | 900 real frames recorded, stepped back, every state byte-identical |
| `make -C port test-audio` | Audio options, and each interpolation mode against the real emulator |
| `make -C port test-hooks` | Cheats config and infinite stamina against the real emulator |
| `make -C port test-turbo` | Turbo and macro logic |
| `make -C port test-fio` | Atomic file writes, text helpers, and the SHA-1 used to recognise the ROM |
| `make -C port test-core` | Save-state validation and the NMI flag's lifetime (no ROM needed) |
| `make -C port test-aspect` | What Auto picks for portrait, near-8:7, 4:3, 16:9 and 20:9 screens, and the fixed shapes |
| `make -C port test-touch-size` | A headless run of the front end fails if it never tells the touch controls the window size (needs the ROM) |
| `make -C port test-touch` | Touch controls with synthetic finger events (save / load act on lift, focus-loss reset, the on / off / auto setting) |
| `make -C port test-all` | All of the port's tests and the block fuzz that can run on this machine |
| `make test` | The checks CI runs: conformance vectors plus the port tests that need neither ROM nor generated code |
| `tools/lockstep.sh` | Per-frame comparison of recompiled against interpreter (see [Verification](#verification)) |

Tests that need the ROM skip themselves if `baserom/spo_usa.sfc` is missing. The Android app has no automated tests yet.

To compare the interpreter and the recompiled build by hand, run `build/emu/runner` and `build/port/runner_recomp
--recomp` with the same `--input` and `--hash 50` arguments, and compare the output. The hashes include audio. After
touching timing or PPU code, the 256-wide picture must also be unchanged. The scripted-input format
(`FRAME:MASK:HOLD,...`) and example commands are in `docs/PIPELINE.md`.

## Project layout

```
emu/            hardware core, its conformance tests, and a headless runner
port/           SDL2 front end, runtime, menu, settings, cheats, turbo, rewind, touch controls, tests
android/        Android app: Gradle project, ROM picker, CMake build (SDL2 is downloaded, not committed)
tools/          disassembler, recompiler, generators, regeneration and Android build scripts
analysis/       coverage.txt: which instructions the game executes (drives the disassembler and recompiler)
docs/           PIPELINE.md (build pipeline), RELEASING.md (publishing), ram_map.md (work-RAM addresses)
baserom/        put your ROM here (git-ignored); spo_usa.sha1 holds the expected hash
src/            converted bank sources (generated from your ROM)
LICENSE, THIRD_PARTY_NOTICES.md
```

## Roadmap

Done: widescreen, input remapping, glove and shorts colours, filters and scaling, rewind, save slots, audio options,
cheats, turbo and macro, fast-forward, reset and quit, an Android build with touch controls.

Planned:

- Training mode, difficulty presets, boss rush and time attack, a stats screen. These need more reverse engineering of the
  game's state (current opponent, circuit, round state, damage and AI tables). See `docs/ram_map.md`.
- HUD margin panels for widescreen, and a configurable message position.
- Frame pacing options, including run-ahead for lower input latency.
- Bug fixes behind an "original behaviour" toggle.
- Android: more play-testing of the touch controls, and a way to change the ROM from inside the app.

## Credits

- **ares** (ISC licence): `emu/dsp.c` follows the algorithm and documented hardware quirks of ares' S-DSP. The full
  notice is in `THIRD_PARTY_NOTICES.md`.
- **SingleStepTests** (65816 and SPC700): the conformance vectors, downloaded on demand and never committed.
- **Yoshifanatic1's Super Punch-Out!! disassembly**: its RAM map was the starting point for `docs/ram_map.md`, and every
  address listed there was re-checked in this emulator. No code was copied. See `THIRD_PARTY_NOTICES.md`.
- **cc65**: the assembler and linker for the byte-identical check.
- **SDL2**: window, input and audio, on both Linux and Android.

## Legal

*Super Punch-Out!!* is a trademark and copyrighted work of Nintendo. This is an independent, unofficial fan project,
not affiliated with or endorsed by Nintendo, and it is for educational and personal use. It exists to study how the game
works and to explore static recompilation. It isn't a way to get the game.

The repository holds original code and tooling. It contains no
ROM, game code, audio, save data or save states. The disassembly (`src/bank_*.s`) and the recompiled C (`port/gen/`) are
derived from the game, so they're generated on your machine from your own ROM and git-ignored. An Android APK built
without `--interp-only` contains that derived code too, which is why none is distributed.

Please don't open issues or pull requests that attach ROMs, save states, disassembly output or other copyrighted
material, and don't share any of those files.

The project's own code is released under the [MIT licence](LICENSE). That licence doesn't cover the game or anything
derived from it. Third-party credits and notices are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
