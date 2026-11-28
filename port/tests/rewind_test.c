/* Rewind test against the real emulator: record every frame of a scripted run, step back through the
 * history, and check that each recovered machine state is byte-identical to what was recorded and that
 * re-running a rewound frame reproduces the same picture. usage: rewind_test ROM [frames] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snes.h"
#include "rewind.h"

static Snes snes, rewound;
static uint32_t fb[256 * 224];

static uint32_t crc32(const void *buf, size_t n) {
    static uint32_t t[256];
    if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
    uint32_t c = ~0u; const uint8_t *p = buf;
    while (n--) c = t[(c ^ *p++) & 255] ^ (c >> 8);
    return ~c;
}

/* press Start / A now and then, so the run goes through menus and into a fight */
static uint16_t input_for(long f) { return f < 300 ? 0 : (f / 45) % 3 ? ((f % 45) < 4 ? 0x1000 : 0) : ((f % 45) < 4 ? 0x0080 : 0); }

static void restore(const Snes *src) {                  /* copy a state in, keeping this process's host pointers */
    Snes keep = snes;
    memcpy(&snes, src, sizeof snes);
    snes.rom = keep.rom; snes.rom_size = keep.rom_size; snes.fb = keep.fb; snes.step = keep.step;
    snes.on_write = keep.on_write; snes.user = keep.user;
    snes.cpu.read = keep.cpu.read; snes.cpu.write = keep.cpu.write; snes.cpu.on_insn = keep.cpu.on_insn;
    snes.cpu.ctx = &snes;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s ROM [frames]\n", argv[0]); return 2; }
    long F = argc > 2 ? atol(argv[2]) : 900;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("ROM %s not found: skipping\n", argv[1]); return 0; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *rom = malloc(n); if (fread(rom, 1, n, f) != (size_t)n) return 2; fclose(f);
    snes_init(&snes, rom, n);
    snes.fb = fb;

    rewind_init(sizeof snes);
    rewind_configure(60);
    uint32_t *state_crc = malloc(F * 4), *pic_crc = malloc(F * 4);
    uint16_t *joy = malloc(F * 2);
    for (long fr = 0; fr < F; fr++) {
        joy[fr] = input_for(fr);
        snes.joy[0] = joy[fr];
        state_crc[fr] = crc32(&snes, sizeof snes);
        rewind_record(&snes);
        snes_run_frame(&snes);
        pic_crc[fr] = crc32(fb, sizeof fb);
        snes.audio_n = 0;
    }
    printf("recorded %ld frames: %d in history, %.1f MB (%.1f KB/frame; one state is %.0f KB)\n", F, rewind_frames_available(),
           rewind_bytes_used() / 1048576.0, rewind_bytes_used() / 1024.0 / rewind_frames_available(), sizeof snes / 1024.0);

    int bad = 0;
    long fr = F - 1;                                         /* the newest recorded state is the one before frame F-1 */
    int steps = 0;
    while (rewind_step(&rewound, 1)) {
        fr--; steps++;
        if (crc32(&rewound, sizeof rewound) != state_crc[fr]) { printf("FAIL: state of frame %ld differs after rewinding\n", fr); bad++; break; }
        if (steps % 37 == 0) {                              /* re-run a sample of the rewound frames and compare pictures */
            restore(&rewound);
            snes.joy[0] = joy[fr];
            snes_run_frame(&snes);
            if (crc32(fb, sizeof fb) != pic_crc[fr]) { printf("FAIL: picture of frame %ld differs when re-run\n", fr); bad++; break; }
        }
    }
    printf("rewound %d frames (expected %d)\n", steps, F > 3600 ? 3600 : (int)F - 1);
    if (steps != (F > 3600 ? 3600 : F - 1)) bad++;

    /* going back by several frames at once lands on the same states; configuring smaller keeps the newest */
    snes_init(&snes, rom, n); snes.fb = fb;
    rewind_reset(); rewind_configure(60);
    for (long k = 0; k < 200; k++) { snes.joy[0] = input_for(k); state_crc[k] = crc32(&snes, sizeof snes); rewind_record(&snes); snes_run_frame(&snes); snes.audio_n = 0; }
    rewind_configure(1);                                     /* 60 frames */
    printf("after shrinking to 1 second: %d frames kept\n", rewind_frames_available());
    if (rewind_frames_available() != 60) bad++;
    int got = rewind_step(&rewound, 5);                      /* the newest recorded state is frame 199's, so 5 back is 194 */
    if (got != 5 || crc32(&rewound, sizeof rewound) != state_crc[194]) { printf("FAIL: multi-frame step\n"); bad++; }
    printf(bad ? "FAILED\n" : "ALL OK\n");
    return bad != 0;
}
