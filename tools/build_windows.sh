#!/bin/sh
# Cross-compile the Windows (64-bit) build from Linux with MinGW-w64. The result is INTERPRETER-ONLY: it contains no code derived
# from the game (the recompiled blocks in port/gen are never used), so it is safe to publish. Each user supplies their own ROM.
#
#   tools/build_windows.sh                 builds build/windows/spo.exe (+ SDL2.dll), for testing
#   VERSION=1.2.3 tools/build_windows.sh --release
#                                          also packs dist/superb-hunch-out-VERSION-windows-x64.zip and its SHA-256 file
#
# Needs: x86_64-w64-mingw32-gcc (Arch: mingw-w64-gcc; Debian/Ubuntu: gcc-mingw-w64-x86-64), curl, and network access for SDL2.
set -e
cd "$(dirname "$0")/.." || exit 1

SDL_VER=2.32.10
SDL_SHA256=83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2
SDL_URL="https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-devel-$SDL_VER-mingw.tar.gz"
CC="${CC:-x86_64-w64-mingw32-gcc}"
TRIPLE=x86_64-w64-mingw32

release=
for a in "$@"; do
    case "$a" in
        --release) release=1 ;;
        *) echo "unknown option: $a" >&2; exit 2 ;;
    esac
done
command -v "$CC" >/dev/null || { echo "$CC not found (install MinGW-w64)" >&2; exit 1; }
if [ -n "$release" ]; then
    VERSION="${VERSION:-0.1.0}"
    case "$VERSION" in [0-9]*.[0-9]*.[0-9]*) ;; *) echo "VERSION must look like 1.2.3 (got '$VERSION')" >&2; exit 2 ;; esac
fi

# 1. SDL2 development files (zlib licence), checked and kept out of git
SDL=windows/third_party/SDL2
if [ ! -f "$SDL/$TRIPLE/include/SDL2/SDL.h" ]; then
    tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
    curl -fsSL -o "$tmp/sdl.tgz" "$SDL_URL"
    echo "$SDL_SHA256  $tmp/sdl.tgz" | sha256sum -c - >/dev/null || { echo "SDL2 download does not match the pinned checksum" >&2; exit 1; }
    mkdir -p "$SDL"
    tar xzf "$tmp/sdl.tgz" -C "$SDL" --strip-components=1
fi
SDLX="$SDL/$TRIPLE"

# 2. Compile. Core + front end only: no port/gen, and SPO_NO_GEN keeps the runtime from looking for it.
out=build/windows
rm -rf "$out"; mkdir -p "$out"
SRCS="emu/cpu.c emu/spc700.c emu/dsp.c emu/snes.c emu/ppu.c emu/ppu_render.c
      port/main.c port/input.c port/colors.c port/menu.c port/settings.c port/audio.c port/hooks.c port/turbo.c
      port/fio.c port/sha1.c port/filter.c port/rewind.c port/png.c port/touch.c port/aspect.c port/runtime.c"
# shellcheck disable=SC2086
"$CC" -O2 -Wall -Wno-unused-function -Wno-unused-parameter -DSPO_NO_GEN=1 -Iemu -Iport -I"$SDLX/include/SDL2" \
    -o "$out/spo.exe" $SRCS -L"$SDLX/lib" -lmingw32 -lSDL2main -lSDL2 -lm -static-libgcc -mconsole
cp "$SDLX/bin/SDL2.dll" "$out/"

# 3. Safety net: no recompiled-block symbols (blk_XXXXXX) in the binary. The real guarantee is that port/gen is not compiled above.
if strings -a "$out/spo.exe" | grep -qE 'blk_[0-9a-fA-F]{6}'; then
    echo "refusing: spo.exe contains recompiled game code" >&2; exit 1
fi
echo "built $out/spo.exe"
[ -n "$release" ] || exit 0

# 4. Pack
name="superb-hunch-out-$VERSION-windows-x64"
stage="build/$name"
rm -rf "$stage"; mkdir -p "$stage" dist
cp "$out/spo.exe" "$out/SDL2.dll" LICENSE THIRD_PARTY_NOTICES.md "$stage/"
cp "$SDL/LICENSE.txt" "$stage/SDL2-LICENSE.txt"
cat > "$stage/README.txt" <<EOF
Superb Hunch Out $VERSION for Windows (64-bit)

This package does not contain the game. You need your own copy of the Super Punch-Out!! (USA) ROM.

Run it by dragging the ROM file onto spo.exe, or from a terminal:   spo.exe path\\to\\rom.sfc
This is the interpreter-only build: it accepts the USA ROM and runs it without any game-derived code.
Settings are saved in %APPDATA%\\spo\\. Command-line options are listed in the project README.
EOF
rm -f "dist/$name.zip"
(cd build && python3 -c "
import sys,zipfile,os
n=sys.argv[1]
with zipfile.ZipFile('../dist/'+n+'.zip','w',zipfile.ZIP_DEFLATED) as z:
    for f in sorted(os.listdir(n)): z.write(os.path.join(n,f), n+'/'+f)
" "$name")
(cd dist && sha256sum "$name.zip" > "$name.zip.sha256")
echo "Release zip: $(pwd)/dist/$name.zip"
