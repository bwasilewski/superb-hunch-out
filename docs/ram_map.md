# Work-RAM map (USA ROM)

Addresses are offsets into the 128 KiB work RAM (`snes.wram[]`), i.e. `$7E:xxxx` for xxxx below `$10000`.
The starting list came from the community disassembly by Yoshifanatic1
(<https://github.com/Yoshifanatic1/Super-Punch-Out-Disassembly>, `SPO/RAM_Map_SPO.asm`). Each entry below was
re-checked in this emulator with a scripted run: Start presses every 40 frames from frame 300 to 700, then A at 850 and
Start at 900 to reach the first mode, then Start / A presses until a bout starts (around frame 1200; the first
opponent attacks from about frame 2000). `tools/lockstep.sh` builds the same script. "Verified" says how.

| Address | Meaning | Status |
|---|---|---|
| `$089F` | Player stamina, `$50` when full, drops in steps as opponent punches land (`50 -> 49 -> 42 -> 3B -> 34`) | Verified: read during a bout; writing `$50` every frame keeps the player at full stamina (`port/tests/hooks_test.c`) |
| `$099F` | Opponent stamina, `$50` when full | Verified: reads `$50` at bout start. Not verified under damage (my scripted punches never connected) |
| `$0B14` / `$0B1A` | Stamina as displayed (player / opponent); equal to the real value while idle | Verified: track `$089F` / `$099F` exactly |
| `$0B01` | "Disable damage" flag; the game itself toggles `$80` in and out | Partly verified: forcing `$80` every frame stopped the player losing stamina. Whether it also protects the opponent is unknown, so it is not used by any cheat |
| `$0B26` `$0B27` `$0B28` `$0B29` `$0B2A` | Bout clock digits: centiseconds ones, centiseconds tens, seconds ones, seconds tens, minutes ones | Probable: `$0B26`/`$0B27` count up in step with real time, the rest not yet followed past the first seconds |
| `$089C` | Star / super-meter charge | Unverified (stayed `00`: no punch connected) |
| `$089D` / `$099D` | Knockdown count (player / opponent) | Unverified (stayed `00`) |
| `$0922` / `$092B` | Opponent becomes dizzy flag / dizziness level | Unverified |
| `$0609` / `$060A` | Win / loss counts | Unverified (no bout finished) |
| `$0B64` | Increases steadily during a bout (named "power level" in the community map) | Unclear; not used |

## Detecting a bout

`hooks_in_fight()` in `port/hooks.c`: PPU BG mode is `$29` (menus use `$09`) **and** both `$089F` and `$0B14` are
non-zero. BG mode alone is not enough, because it is also `$29` for a few frames around the intro and results.

## Still unknown (needed for opponent select, training and boss rush)

- Which opponent and circuit is current, and where the game stores the next-opponent index.
- The round and bout state machine (intro, fighting, knocked down, count, result).
- Where a bout's start snapshot is a safe restore point.

Finding these needs a scripted run that gets past the first bout and into Time Attack opponent select. The Time
Attack screen reads the circuit and opponent from the cursor index in `$07E3` (menu item) per the Special Edition
hack's notes (<https://github.com/gallaux/super-punch-out-special-edition>); that is also unverified here.

## How to check an address yourself

- `build/emu/runner ROM out --input "300:1000:3,340:1000:3,380:1000:3,420:1000:3,460:1000:3,500:1000:3,540:1000:3,580:1000:3,620:1000:3,660:1000:3,700:1000:3,850:0080:4,900:1000:4" --frames N --watch 089F`
  prints each write to that address with the frame and PC. (`--input` takes the script text, or `@FILE` to read it from a
  file; the format is `FRAME:HEXMASK:HOLD`, comma separated.)
- `port/tests/hooks_test.c` shows the pattern: run frames, read `snes.wram[...]`, optionally write after each frame.
