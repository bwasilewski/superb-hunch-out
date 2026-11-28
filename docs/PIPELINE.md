# Build pipeline

All of this needs your own ROM at `baserom/spo_usa.sfc` (SHA-1 in `baserom/spo_usa.sha1`).
Nothing derived from the ROM's graphics/audio is committed; `port/gen/` is gitignored.

| Step | Command | Result |
|---|---|---|
| Byte-identical ROM from source | `make compare` | `build/spo.sfc` matches the SHA-1 |
| Regenerate bank source | `tools/regen.sh` | `src/bank_XX.s` from `analysis/coverage.txt` |
| Headless emulator | `make -C emu` | `build/emu/runner` |
| CPU conformance (294k vectors) | `make -C emu test` | needs network once |
| Recompile to C + build | `tools/regen_port.sh` | `build/port/runner_recomp` |
| Block-vs-interpreter fuzz | `make -C port fuzz` | every block vs. validated interpreter |
| Whole-game equivalence | run both runners with `--hash 50` and diff | identical state hashes |

Runner examples:

    build/emu/runner baserom/spo_usa.sfc out.txt --frames 1100 --input "620:1000:5" --shot 1050 shot.png
    build/port/runner_recomp baserom/spo_usa.sfc out.txt --recomp --frames 15000 --fuzz 3 --hash 50

Input format `FRAME:MASK:HOLD,...` (SNES pad bits: B=8000 Y=4000 Sel=2000 Start=1000
Up=0800 Down=0400 Left=0200 Right=0100 A=0080 X=0040 L=0020 R=0010).

`analysis/coverage.txt` holds executed instruction addresses and M/X flags found by
exploration (`--explore`); more coverage means more code is recognised.
