#!/bin/sh
# Lockstep check: run the same input through the interpreter (build/emu/runner) and the recompiled build
# (build/port/runner_recomp --recomp) and compare, on EVERY frame, hashes of
#   state    work RAM, save RAM, video RAM, sprite memory, palettes, sound RAM, DSP registers
#   audio    every sample produced so far
#   regs     CPU registers, cycle count, scanline, PPU registers that shape the picture
#   picture  the rendered frame
# and report the first frame where they differ. Each run also prints what it exercised (frames spent in a bout, frames
# where either boxer was hurt, knockdowns, wins and losses), so a pass can be judged by what it covered.
#
#   tools/lockstep.sh                     the default suite (a scripted run into a bout, plus fight-fuzz seeds)
#   tools/lockstep.sh --quick             a shorter suite
#   tools/lockstep.sh --replay FILE       also check a recording made with  spo --record FILE  (repeatable)
#   tools/lockstep.sh --seeds "1 2 3"     fight-fuzz seeds to use
#   tools/lockstep.sh --frames N          frames per fuzz run (default 12000; scripted run: 3000)
#
# LOCKSTEP_RECOMP_ARGS="..." adds runner options on the recompiled side only; used to check that the script really fails on a difference.
#
# Needs your ROM at baserom/spo_usa.sfc and both runners built (make -C emu; make -C port).
cd "$(dirname "$0")/.." || exit 1
ROM=baserom/spo_usa.sfc
INTERP=build/emu/runner
RECOMP=build/port/runner_recomp
SEEDS="1 2 3 4"; FRAMES=12000; SCRIPTED=3000; REPLAYS=""
while [ $# -gt 0 ]; do
    case "$1" in
        --quick) SEEDS="1 2"; FRAMES=4000; SCRIPTED=2500 ;;
        --replay) REPLAYS="$REPLAYS $2"; shift ;;
        --seeds) SEEDS="$2"; shift ;;
        --frames) FRAMES="$2"; shift ;;
        -h|--help) sed -n '2,19p' "$0"; exit 0 ;;
        *) echo "unknown option $1" >&2; exit 2 ;;
    esac
    shift
done
[ -f "$ROM" ] || { echo "missing $ROM" >&2; exit 2; }
[ -x "$INTERP" ] && [ -x "$RECOMP" ] || { echo "build first: make -C emu && make -C port" >&2; exit 2; }
TMP=$(mktemp -d) || exit 1
trap 'rm -rf "$TMP"' EXIT
FAILS=0; RUNS=0

# the menu navigation up to a bout, then Start / A presses until the bout is under way (the same script the other tests use)
# (Start presses every 40 frames from 300 to 700 reach the title and mode select, then A at 850 and Start at 900 pick the
# first mode; after that Start / A alternate every 45 frames until the bout is under way.)
MENU=$(python3 -I -c "
runs = ['%d:1000:3' % f for f in range(300, 701, 40)] + ['850:0080:4', '900:1000:4']
runs += ['%d:%x:4' % (f, 0x1000 if (f // 45) % 3 else 0x0080) for f in range(1000, 2150, 45)]
print(','.join(runs))")

# check NAME FRAMES  [runner options...]   (the input options follow)
check() {
    name=$1; frames=$2; shift 2
    RUNS=$((RUNS + 1))
    "$INTERP" "$ROM" "$TMP/o" --frames "$frames" --lockstep "$@" > "$TMP/i.txt" 2> "$TMP/i.err"
    # shellcheck disable=SC2086   (LOCKSTEP_RECOMP_ARGS is deliberately word-split: it exists only to prove this script can fail)
    "$RECOMP" "$ROM" "$TMP/o" --recomp --frames "$frames" --lockstep "$@" $LOCKSTEP_RECOMP_ARGS > "$TMP/r.txt" 2> "$TMP/r.err"
    n=$(wc -l < "$TMP/i.txt")
    cov=$(grep '^coverage:' "$TMP/i.err" | sed 's/^coverage: //')
    bad=$(paste -d' ' "$TMP/i.txt" "$TMP/r.txt" | awk '
        { split("state audio regs picture", nm, " ")
          for (k = 2; k <= 5; k++) if ($k != $(k + 5)) { printf "frame %s: %s differs", $1, nm[k - 1]; for (j = k + 1; j <= 5; j++) if ($j != $(j + 5)) printf ", %s", nm[j - 1]; exit } }')
    nr=$(wc -l < "$TMP/r.txt")
    if [ "$n" -ne "$nr" ] || [ "$n" -eq 0 ]; then bad="line counts differ ($n vs $nr) or no output"; fi
    if [ -z "$bad" ]; then
        printf 'PASS  %-24s %6d frames identical (state, audio, regs, picture)\n' "$name" "$n"
    else
        printf 'FAIL  %-24s %s\n' "$name" "$bad"; FAILS=$((FAILS + 1))
    fi
    printf '        covered: %s\n' "$cov"
}

check "scripted into a bout" "$SCRIPTED" --input "$MENU"
for s in $SEEDS; do
    check "fight-fuzz seed $s" "$FRAMES" --input "$MENU" --fuzz-fight 2150 "$s"
done
for r in $REPLAYS; do
    total=$(sed -n 's/^# total frames: //p' "$r" | tail -1)
    check "replay $(basename "$r")" "${total:-$FRAMES}" --input "@$r"
done

echo
if [ "$FAILS" -eq 0 ]; then echo "lockstep: all $RUNS runs identical on every frame"; else echo "lockstep: $FAILS of $RUNS runs DIFFER"; exit 1; fi
