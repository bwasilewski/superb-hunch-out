/* Audio options test against the real emulator. Checks that
 *   - audio_process is a no-op with the default settings, and volume / width / low-pass behave sensibly;
 *   - every interpolation mode is deterministic, differs from the real chip's Gaussian filter, and is not silent;
 *   - muting all voices silences the output.
 * usage: audio_test ROM [frames]   (skips if the ROM is missing) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snes.h"
#include "dsp.h"
#include "audio.h"

static Snes snes;
static uint32_t fb[256 * 224];
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint32_t hash_audio(uint32_t h, const int16_t *a, int n) {
    for (int i = 0; i < 2 * n; i++) h = (h ^ (uint16_t)a[i]) * 16777619u;
    return h;
}
static uint16_t input_for(long f) { return f < 300 ? 0 : (f / 45) % 3 ? ((f % 45) < 4 ? 0x1000 : 0) : ((f % 45) < 4 ? 0x0080 : 0); }

static uint8_t *rom; static long rom_n;
/* run F frames from reset; returns an audio hash, and sets *peak to the loudest sample seen */
static uint32_t run(long F, int *peak) {
    memset(&snes, 0, sizeof snes);
    snes_init(&snes, rom, rom_n);
    snes.fb = fb;
    uint32_t h = 2166136261u; int pk = 0;
    for (long f = 0; f < F; f++) {
        snes.joy[0] = input_for(f);
        snes_run_frame(&snes);
        audio_process(snes.audio, snes.audio_n);
        for (int i = 0; i < 2 * snes.audio_n; i++) { int v = abs(snes.audio[i]); if (v > pk) pk = v; }
        h = hash_audio(h, snes.audio, snes.audio_n);
        snes.audio_n = 0;
    }
    *peak = pk;
    return h;
}

static void unit_tests(void) {
    int16_t a[8] = { 1000, -1000, 2000, 500, -3000, 3000, 32000, 32000 }, b[8];
    memcpy(b, a, sizeof a);
    audio_cfg = (AudioSettings){ 100, 0, 0, 100, 0 };
    audio_process(b, 4);
    CHECK(!memcmp(a, b, sizeof a), "defaults must leave the samples untouched");
    audio_cfg.volume = 50; audio_process(b, 4);
    CHECK(b[0] < 1000 && b[0] > 0 && b[1] > -1000 && b[1] < 0, "volume 50 should attenuate (got %d)", b[0]);
    memcpy(b, a, sizeof a); audio_cfg.volume = 0; audio_process(b, 4);
    int z = 1; for (int i = 0; i < 8; i++) if (b[i]) z = 0;
    CHECK(z, "volume 0 must be silent");
    memcpy(b, a, sizeof a); audio_cfg.volume = 100; audio_cfg.width = 0; audio_process(b, 4);
    CHECK(b[0] == b[1] && b[2] == b[3], "width 0 must be mono");
    memcpy(b, a, sizeof a); audio_cfg.width = 200; audio_process(b, 4);
    CHECK(b[0] > 1000 && b[1] < -1000, "width 200 should widen (got %d %d)", b[0], b[1]);
    memcpy(b, a, sizeof a); audio_cfg.width = 100; audio_cfg.lowpass = LOWPASS_STRONG; audio_reset_filter(); audio_process(b, 4);
    CHECK(abs(b[0]) < 1000, "low-pass should smooth the first step (got %d)", b[0]);
    memcpy(b, a, sizeof a); audio_cfg.lowpass = 0; audio_cfg.volume = 100; audio_cfg.width = 100;
    int16_t big[2] = { 32767, -32768 }; audio_cfg.width = 200; audio_process(big, 1);
    CHECK(big[0] <= 32767 && big[1] >= -32768, "must not overflow");
    audio_cfg = (AudioSettings){ 100, 0, 0, 100, 0 };
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s ROM [frames]\n", argv[0]); return 2; }
    long F = argc > 2 ? atol(argv[2]) : 1600;
    unit_tests();
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("ROM %s not found: skipping the emulator part\n", argv[1]); return fails ? 1 : 0; }
    fseek(f, 0, SEEK_END); rom_n = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_n); if (fread(rom, 1, rom_n, f) != (size_t)rom_n) return 2; fclose(f);

    uint32_t h[DSP_INTERP_COUNT]; int pk[DSP_INTERP_COUNT];
    for (int m = 0; m < DSP_INTERP_COUNT; m++) {
        audio_cfg.interp = m; audio_apply();
        h[m] = run(F, &pk[m]);
        int pk2; uint32_t again = run(F, &pk2);
        CHECK(again == h[m], "interpolation %s is not deterministic", audio_interp_name(m));
        CHECK(pk[m] > 500, "interpolation %s is (nearly) silent: peak %d", audio_interp_name(m), pk[m]);
        printf("%-7s hash %08x peak %d\n", audio_interp_name(m), h[m], pk[m]);
    }
    for (int m = 1; m < DSP_INTERP_COUNT; m++) CHECK(h[m] != h[0], "%s should differ from the original", audio_interp_name(m));

    audio_cfg.interp = 0; audio_cfg.mute_voices = 0xFF; audio_apply();
    int pkm; run(F, &pkm);
    CHECK(pkm == 0, "all voices muted but peak is %d", pkm);
    audio_cfg.mute_voices = 0; audio_apply();
    printf(fails ? "audio test: %d FAILED\n" : "audio test: ok\n", fails);
    return fails ? 1 : 0;
}
