#!/bin/sh
# Build the Android app (debug-signed APK, for sideloading) from your own ROM.
#
#   tools/build_android.sh                 recompiled build: generates port/gen from baserom/spo_usa.sfc (fast, ROM-derived)
#   tools/build_android.sh --interp-only   no generated code at all; the app runs everything on the interpreter
#   ABIS=arm64-v8a,x86_64 tools/build_android.sh     other CPU architectures (default: arm64-v8a)
#
# Needs: a JDK 17 (JAVA_HOME), the Android SDK with platform 34, build-tools, CMake 3.22.1 and NDK 26.3.11579264
# (ANDROID_HOME, default ~/Android/Sdk), python3, curl and network access for SDL2 and Gradle.
# The APK of the recompiled build contains code derived from the game: keep it to yourself, never publish it.
set -e
cd "$(dirname "$0")/.." || exit 1

SDL_VER=2.32.10
SDL_SHA256=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
SDL_URL="https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-$SDL_VER.tar.gz"

interp=
for a in "$@"; do
    case "$a" in
        --interp-only) interp=1 ;;
        *) echo "unknown option: $a" >&2; exit 2 ;;
    esac
done

[ -n "$JAVA_HOME" ] || { [ -x "$HOME/.local/jdk/bin/java" ] && JAVA_HOME="$HOME/.local/jdk"; }
[ -n "$JAVA_HOME" ] || { echo "set JAVA_HOME to a JDK 17" >&2; exit 1; }
ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
[ -d "$ANDROID_HOME/ndk/26.3.11579264" ] || { echo "Android NDK 26.3.11579264 not found under $ANDROID_HOME (set ANDROID_HOME)" >&2; exit 1; }
export JAVA_HOME ANDROID_HOME

# 1. SDL2 source (zlib licence), checked and kept out of git
if [ ! -f android/third_party/SDL2/CMakeLists.txt ]; then
    tmp=$(mktemp -d)
    curl -fsSL -o "$tmp/sdl.tgz" "$SDL_URL"
    echo "$SDL_SHA256  $tmp/sdl.tgz" | sha256sum -c - >/dev/null || { echo "SDL2 download does not match the pinned checksum" >&2; exit 1; }
    mkdir -p android/third_party/SDL2
    tar xzf "$tmp/sdl.tgz" -C android/third_party/SDL2 --strip-components=1
    rm -rf "$tmp"
fi

# 2. the recompiled blocks, unless this is the interpreter-only build
if [ -z "$interp" ]; then
    want=$(cut -d' ' -f1 baserom/spo_usa.sha1)
    [ -f baserom/spo_usa.sfc ] || { echo "baserom/spo_usa.sfc is missing (see README), or use --interp-only" >&2; exit 1; }
    [ "$(sha1sum baserom/spo_usa.sfc | cut -d' ' -f1)" = "$want" ] || { echo "baserom/spo_usa.sfc has the wrong SHA-1" >&2; exit 1; }
    python3 -I tools/recomp.py baserom/spo_usa.sfc port/gen analysis/coverage.txt --banks "${BANKS:-00,01,08,0D}"
fi

# 3. the app
cd android
./gradlew --no-daemon assembleDebug \
    -PspoAbis="${ABIS:-arm64-v8a}" ${interp:+-PspoInterpOnly=1}
echo
echo "APK: $(pwd)/app/build/outputs/apk/debug/app-debug.apk"
