#!/bin/sh
# Build the Android app (debug-signed APK, for sideloading) from your own ROM.
#
#   tools/build_android.sh                 recompiled build: generates port/gen from baserom/spo_usa.sfc (fast, ROM-derived)
#   tools/build_android.sh --interp-only   no generated code at all; the app runs everything on the interpreter
#   ABIS=arm64-v8a,x86_64 tools/build_android.sh     other CPU architectures (default: arm64-v8a)
#   VERSION=1.2.3 SPO_KEYSTORE=... SPO_KEYSTORE_PASSWORD=... SPO_KEY_ALIAS=... tools/build_android.sh --release
#                                          the publishable build: interpreter-only (no game-derived code), signed with YOUR
#                                          release key, written to dist/ with a SHA-256 file. Refuses to run without a key.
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
release=
for a in "$@"; do
    case "$a" in
        --interp-only) interp=1 ;;
        --release) release=1; interp=1 ;;      # a published APK must never contain code derived from the game
        *) echo "unknown option: $a" >&2; exit 2 ;;
    esac
done

[ -n "$JAVA_HOME" ] || { [ -x "$HOME/.local/jdk/bin/java" ] && JAVA_HOME="$HOME/.local/jdk"; }
[ -n "$JAVA_HOME" ] || { echo "set JAVA_HOME to a JDK 17" >&2; exit 1; }
ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
[ -d "$ANDROID_HOME/ndk/26.3.11579264" ] || { echo "Android NDK 26.3.11579264 not found under $ANDROID_HOME (set ANDROID_HOME)" >&2; exit 1; }
export JAVA_HOME ANDROID_HOME
PATH="$JAVA_HOME/bin:$PATH"; export PATH      # apksigner and gradle find java here

if [ -n "$release" ]; then
    VERSION="${VERSION:-0.1.0}"
    case "$VERSION" in [0-9]*.[0-9]*.[0-9]*) ;; *) echo "VERSION must look like 1.2.3 (got '$VERSION')" >&2; exit 2 ;; esac
    for v in SPO_KEYSTORE SPO_KEYSTORE_PASSWORD SPO_KEY_ALIAS; do
        eval "[ -n \"\${$v}\" ]" || { echo "--release needs $v (your release signing key; it is never stored in this repository)" >&2; exit 1; }
    done
    [ -f "$SPO_KEYSTORE" ] || { echo "keystore $SPO_KEYSTORE not found" >&2; exit 1; }
    case "$SPO_KEYSTORE" in /*) ;; *) SPO_KEYSTORE="$PWD/$SPO_KEYSTORE" ;; esac
    export SPO_KEYSTORE SPO_KEYSTORE_PASSWORD SPO_KEY_ALIAS SPO_KEY_PASSWORD
    # versionCode from the version, so it grows with every release: 1.2.3 -> 10203
    IFS=. read -r vmaj vmin vpat <<EOF
${VERSION%%[-+]*}
EOF
    VCODE=$((vmaj * 10000 + vmin * 100 + vpat))
fi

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
if [ -n "$release" ]; then
    # clean first, so no stale native objects (for example from an earlier recompiled build) can end up in the APK
    ./gradlew --no-daemon clean assembleRelease \
        -PspoAbis="${ABIS:-arm64-v8a}" -PspoInterpOnly=1 -PspoVersionName="$VERSION" -PspoVersionCode="$VCODE"
    apk=app/build/outputs/apk/release/app-release.apk
    [ -f "$apk" ] || { echo "release APK was not produced" >&2; exit 1; }
    # the published APK must hold no game-derived code: no generated block functions (blk_XXXXXX) in any native library
    if python3 -I - "$apk" <<'PY'
import re, sys, zipfile
bad = [n for n in zipfile.ZipFile(sys.argv[1]).namelist() if n.endswith('.so') and re.search(rb'blk_[0-9A-Fa-f]{6}', zipfile.ZipFile(sys.argv[1]).read(n))]
if bad: print('generated blocks found in', bad, file=sys.stderr); sys.exit(1)
PY
    then :; else echo "refusing to publish: the APK contains recompiled game code" >&2; exit 1; fi
    # and it must be signed with the release key, not the debug one
    apksigner="$(ls "$ANDROID_HOME"/build-tools/*/apksigner 2>/dev/null | sort -V | tail -1)"
    if [ -n "$apksigner" ]; then
        certs=$("$apksigner" verify --print-certs "$apk") || { echo "APK signature does not verify" >&2; exit 1; }
        case "$certs" in *"Android Debug"*) echo "APK is signed with the debug key" >&2; exit 1 ;; esac
        echo "$certs" | grep -E "Signer #1 certificate (DN|SHA-256)" | sed 's/^/  /'
    else
        echo "warning: apksigner not found, signature not checked" >&2
    fi
    mkdir -p ../dist
    out="../dist/superb-hunch-out-$VERSION-android.apk"
    cp "$apk" "$out"
    (cd ../dist && sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
    echo
    echo "Release APK: $(cd .. && pwd)/dist/$(basename "$out")"
    exit 0
fi
./gradlew --no-daemon assembleDebug \
    -PspoAbis="${ABIS:-arm64-v8a}" ${interp:+-PspoInterpOnly=1}
echo
echo "APK: $(pwd)/app/build/outputs/apk/debug/app-debug.apk"
