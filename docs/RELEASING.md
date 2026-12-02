# Releasing

Only the **Android app, interpreter-only build**, is published. It contains no code derived from the game: the app asks each
user for their own ROM, checks its SHA-1, and keeps a private copy. The recompiled build (the default `tools/build_android.sh`
output, and everything under `port/gen/`) is derived from the game and must never be published or attached to a release.

## One-time setup

1. Make a release key and keep it safe. **An app signed with a different key cannot update an installed one**, and a lost key
   cannot be recovered:

       keytool -genkeypair -keystore release.jks -alias spo -keyalg RSA -keysize 4096 -validity 10000

   Store `release.jks` and its passwords somewhere that is backed up and outside this checkout (`*.jks` and `*.keystore` are
   git-ignored as a safety net, but don't rely on that).
2. In the GitHub repository, add these Actions secrets: `ANDROID_KEYSTORE_BASE64` (`base64 -w0 release.jks`),
   `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, and optionally `ANDROID_KEY_PASSWORD`.

## Making a release

1. Make sure `main` is green (the CI workflow) and play-test the build you are about to publish on a real device.
2. Tag and push (the version is the tag without the `v`; the Android `versionCode` is derived from it, 1.2.3 becomes 10203, so
   it must only ever go up):

       git tag v0.2.0 && git push origin v0.2.0

3. `.github/workflows/release.yml` runs the offline tests, builds the APK with `tools/build_android.sh --release`, and publishes
   a GitHub release with the APK and its `.sha256`. Versions starting with `0.` or containing `-` are marked as pre-releases.

## Building locally

    VERSION=0.2.0 SPO_KEYSTORE=/path/release.jks SPO_KEYSTORE_PASSWORD=... SPO_KEY_ALIAS=spo \
        tools/build_android.sh --release

The result is `dist/superb-hunch-out-VERSION-android.apk` plus a SHA-256 file. The script forces the interpreter-only build, cleans
first, and refuses to finish if the APK is signed with the debug key, fails signature verification, or has generated-block
function names (`blk_XXXXXX`) in a native library. That last check is a safety net, not a proof: it looks for symbol names, so the
real guarantee is that `--release` always builds with `-PspoInterpOnly=1` from a clean tree. Never edit that out.

For a throwaway test, a key made with `keytool -genkeypair ... -validity 30` is enough; the signature check only rejects the
debug key.

## Not covered yet

- Windows and Linux binaries (Windows has no build yet; see the README).
- Only `arm64-v8a` is built. Set `ABIS=arm64-v8a,x86_64` for an emulator build; do not publish that to replace the arm64 one without
  testing it.
- The workflow itself has not been run on GitHub; the first tag will be its first run, so use a pre-release version (`v0.x`).
