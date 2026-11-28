/* Cheats / hooks test against the real emulator. Checks that
 *   - with everything off, hooks_frame changes nothing (the whole machine state matches a run without hooks);
 *   - without the cheat the player loses stamina in a scripted bout, with infinite_stamina it never does;
 *   - the cheat only acts during a bout (not on menus before it);
 *   - 'ram' lines are parsed, bad lines are rejected, and the file round-trips.
 * usage: hooks_test ROM [frames]   (the emulator part skips if the ROM is missing) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "snes.h"
#include "hooks.h"

static Snes snes;
static uint32_t fb[256 * 224];
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint16_t input_for(long f) { return f < 300 ? 0 : (f / 45) % 3 ? ((f % 45) < 4 ? 0x1000 : 0) : ((f % 45) < 4 ? 0x0080 : 0); }
static uint32_t fnv(const void *b, size_t n) { uint32_t h = 2166136261u; const uint8_t *p = b; while (n--) h = (h ^ *p++) * 16777619u; return h; }

static uint8_t *rom; static long rom_n;
/* run F frames; returns the lowest player stamina seen in a bout; *state gets a hash of RAM + VRAM + CGRAM */
static int run(long F, int use_hooks, uint32_t *state, int *ever_wrote_outside_fight) {
    memset(&snes, 0, sizeof snes);
    snes_init(&snes, rom, rom_n);
    snes.fb = fb;
    int minp = 255; *ever_wrote_outside_fight = 0;
    for (long f = 0; f < F; f++) {
        snes.joy[0] = input_for(f);
        snes_run_frame(&snes);
        snes.audio_n = 0;
        int fight_before = hooks_in_fight(snes.wram, snes.ppu.bgmode);
        uint8_t before = snes.wram[RAM_PLAYER_STAMINA];
        if (use_hooks) hooks_frame(snes.wram, snes.ppu.bgmode);
        if (!fight_before && snes.wram[RAM_PLAYER_STAMINA] != before) *ever_wrote_outside_fight = 1;
        if (hooks_in_fight(snes.wram, snes.ppu.bgmode) && snes.wram[RAM_PLAYER_STAMINA] < minp) minp = snes.wram[RAM_PLAYER_STAMINA];
    }
    *state = fnv(snes.wram, sizeof snes.wram) ^ fnv(snes.ppu.vram, sizeof snes.ppu.vram) ^ fnv(snes.ppu.cgram, sizeof snes.ppu.cgram);
    return minp;
}

static void config_tests(void) {
    char path[] = "/tmp/spo_hooks_test_XXXXXX";
    int fd = mkstemp(path); if (fd < 0) { printf("FAIL: mkstemp\n"); fails++; return; }
    const char *txt = "infinite_stamina = on\ncustom_ram = on\nram = 0B01:80\nram = 1ffff:7\nram = zz:12\nram = 0B01:100\nram = 20000:00\nram = nocolon\n";
    if (write(fd, txt, strlen(txt)) < 0) fails++;
    close(fd);
    hooks_init(path);
    CHECK(cheats.infinite_stamina == 1 && cheats.custom_ram == 1, "flags not read");
    CHECK(hooks_custom_count() == 2, "expected 2 valid ram lines, got %d", hooks_custom_count());
    uint8_t *w = calloc(1, 0x20000);
    hooks_frame(w, 0);                                  /* not in a bout: only the ram lines act */
    CHECK(w[0x0B01] == 0x80 && w[0x1FFFF] == 0x07, "ram lines were not applied");
    CHECK(w[RAM_PLAYER_STAMINA] == 0, "stamina cheat acted outside a bout");
    cheats.custom_ram = 0; w[0x0B01] = 0; hooks_frame(w, 0);
    CHECK(w[0x0B01] == 0, "ram lines applied while custom_ram is off");
    hooks_save();
    cheats.infinite_stamina = 0; cheats.custom_ram = 0;
    hooks_init(path);
    CHECK(cheats.infinite_stamina == 1 && cheats.custom_ram == 0 && hooks_custom_count() == 2, "config did not round-trip");
    CHECK(hooks_assisted(), "should count as assisted");
    unlink(path);
    hooks_init("/nonexistent/cheats.cfg");
    CHECK(!hooks_assisted(), "defaults must not be assisted");
    free(w);
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s ROM [frames]\n", argv[0]); return 2; }
    long F = argc > 2 ? atol(argv[2]) : 2600;
    config_tests();
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("ROM %s not found: skipping the emulator part\n", argv[1]); return fails ? 1 : 0; }
    fseek(f, 0, SEEK_END); rom_n = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_n); if (fread(rom, 1, rom_n, f) != (size_t)rom_n) return 2; fclose(f);

    uint32_t h_plain, h_off, h_on; int w1, w2, w3;
    hooks_init("/nonexistent/cheats.cfg");
    int min_plain = run(F, 0, &h_plain, &w1);
    int min_off = run(F, 1, &h_off, &w2);
    CHECK(h_plain == h_off, "hooks with everything off changed the machine state");
    CHECK(min_plain < STAMINA_FULL, "the scripted bout never hurt the player (min %02x): the test proves nothing", min_plain);
    cheats.infinite_stamina = 1;
    int min_on = run(F, 1, &h_on, &w3);
    CHECK(min_on == STAMINA_FULL, "infinite stamina: player still dropped to %02x", min_on);
    CHECK(!w3, "infinite stamina wrote stamina outside a bout");
    printf("lowest player stamina: plain %02x, hooks off %02x, infinite %02x\n", min_plain, min_off, min_on);
    printf(fails ? "hooks test: %d FAILED\n" : "hooks test: ok\n", fails);
    return fails ? 1 : 0;
}
