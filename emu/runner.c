/* Headless runner: executes the ROM and records every distinct instruction
 * executed (address, M/X flags, first bytes). Output feeds the disassembler.
 *
 * usage: runner ROM OUTFILE [--frames N] [--fuzz SEED] [--explore ITERS SEED]
 *               [--verbose]
 *   --fuzz     random button mashing for N frames
 *   --lockstep print, for every frame, hashes of the full machine state, the CPU and PPU registers, the audio and the
 *              rendered picture, and a coverage summary at the end (use it to diff the interpreter against the recompiled build)
 *   --input    scripted pad: "FRAME:MASK:HOLD,..." (hex mask), or "@FILE" to read it from a file (# comments allowed)
 *   --fuzz-fight FRAME SEED   from FRAME on, mash punches/dodges/directions (never Start/Select); pair with --input for the menus
 *   --explore  coverage-guided: snapshot states that reach new code and keep
 *              branching from them with random input
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snes.h"
#ifdef USE_RECOMP
#include "../port/runtime.h"
#endif

#define HT_BITS 20
typedef struct { uint32_t addr; uint8_t b[4]; uint8_t mx; uint8_t used; } Rec;
static Rec *table;                 /* executed code outside ROM (WRAM overlays, ...) */
static uint8_t *seen_rom;          /* per ROM byte: bitmask of seen M/X combos */
static size_t nrec;
static Snes snes;
static const uint8_t *g_rom;
static size_t g_rom_size;

static void on_insn(Cpu *c, uint32_t addr, uint8_t op) {
    (void)op;
    uint8_t mx = (c->e ? 3 : ((c->p >> 4) & 3));       /* bit0 = X8, bit1 = M8 */
    uint8_t bank = addr >> 16;
    uint16_t off = addr & 0xFFFF;
    if (bank != 0x7E && bank != 0x7F && off >= 0x8000) {
        uint32_t o = (((bank & 0x7F)) << 15 | (off & 0x7FFF)) % g_rom_size;
        uint8_t bit = 1 << mx;
        if (seen_rom[o] & bit) return;
        seen_rom[o] |= bit;
        nrec++;
        return;
    }
    uint8_t b[4];
    Snes *s = c->ctx;
    uint8_t saved_mdr = s->mdr;                       /* tracing must not disturb open bus */
    for (int i = 0; i < 4; i++) b[i] = snes_read(s, addr + i);
    s->mdr = saved_mdr;
    uint32_t h = (addr * 2654435761u) ^ ((b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24) * 40503u) ^ mx;
    h &= (1u << HT_BITS) - 1;
    for (;;) {
        Rec *r = &table[h];
        if (!r->used) {
            r->used = 1; r->addr = addr; memcpy(r->b, b, 4); r->mx = mx; nrec++;
            return;
        }
        if (r->addr == addr && !memcmp(r->b, b, 4) && r->mx == mx) return;
        h = (h + 1) & ((1u << HT_BITS) - 1);
    }
}


static uint32_t crc_table[256];
static uint32_t crc32_upd(uint32_t crc, const uint8_t *d, size_t n) {
    if (!crc_table[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t x = i; for (int k = 0; k < 8; k++) x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1; crc_table[i] = x; }
    crc = ~crc; while (n--) crc = crc_table[(crc ^ *d++) & 0xFF] ^ (crc >> 8); return ~crc;
}
static void png_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n) {
    uint8_t h[8] = { n >> 24, n >> 16, n >> 8, n, type[0], type[1], type[2], type[3] };
    fwrite(h, 1, 8, f); if (n) fwrite(d, 1, n, f);
    uint32_t crc = crc32_upd(0, h + 4, 4); crc = n ? crc32_upd(crc, d, n) : crc;
    uint8_t t[4] = { crc >> 24, crc >> 16, crc >> 8, crc }; fwrite(t, 1, 4, f);
}
/* writes an RGB PNG using stored (uncompressed) deflate blocks, scaled by 'scale' */
static void write_png(const char *path, const uint32_t *fb, int w, int h, int scale) {
    int W = w * scale, H = h * scale;
    size_t rowb = 1 + (size_t)W * 3, raw = rowb * H;
    uint8_t *img = malloc(raw);
    for (int y = 0; y < H; y++) {
        uint8_t *r = img + y * rowb; *r++ = 0;
        for (int x = 0; x < W; x++) { uint32_t p = fb[(y / scale) * w + x / scale]; *r++ = p >> 16; *r++ = p >> 8; *r++ = p; }
    }
    size_t nblk = (raw + 65534) / 65535, zl = 2 + raw + nblk * 5 + 4;
    uint8_t *z = malloc(zl), *q = z; *q++ = 0x78; *q++ = 1;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw; i++) { a = (a + img[i]) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw; off += 65535) {
        size_t n = raw - off < 65535 ? raw - off : 65535;
        *q++ = off + n >= raw; *q++ = n; *q++ = n >> 8; *q++ = ~n; *q++ = (~n) >> 8;
        memcpy(q, img + off, n); q += n;
    }
    *q++ = b >> 8; *q++ = b; *q++ = a >> 8; *q++ = a;
    FILE *f = fopen(path, "wb");
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ih[13] = { W >> 24, W >> 16, W >> 8, W, H >> 24, H >> 16, H >> 8, H, 8, 2, 0, 0, 0 };
    png_chunk(f, "IHDR", ih, 13); png_chunk(f, "IDAT", z, q - z); png_chunk(f, "IEND", NULL, 0);
    fclose(f); free(img); free(z);
}

static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p; while (n--) { h ^= *b++; h *= 1099511628211ull; } return h;
}
static uint64_t state_hash(const Snes *s) {
    uint64_t h = 1469598103934665603ull;
    h = fnv(h, s->wram, sizeof s->wram); h = fnv(h, s->sram, sizeof s->sram);
    h = fnv(h, s->ppu.vram, sizeof s->ppu.vram); h = fnv(h, s->ppu.oam, sizeof s->ppu.oam);
    h = fnv(h, s->ppu.cgram, sizeof s->ppu.cgram);
    h = fnv(h, s->apu_ram, sizeof s->apu_ram); h = fnv(h, s->dsp.registers, sizeof s->dsp.registers);
    return h;
}

static uint32_t g_watch = 0xFFFFFFFF;
static void on_write_watch(Snes *s, uint32_t a, uint8_t v) {
    if ((a & 0xFFFFFF) == g_watch || ((a & 0xFFFF) == (g_watch & 0xFFFF) && (a >> 16) == 0))
        fprintf(stderr, "frame %llu pc=%02X:%04X write %06X <- %02X\n", (unsigned long long)s->frame, s->cpu.pb, s->cpu.pc, a, v);
}

static void on_insn_print(Cpu *c, uint32_t addr, uint8_t op) {
    Snes *s = c->ctx;
    printf("%06X op=%02X a=%04X x=%04X y=%04X s=%04X p=%02X mdr=%02X sl=%d ls=%llu cyc=%llu\n", addr, op, c->a, c->x, c->y, c->s, c->p, s->mdr, s->scanline, (unsigned long long)s->line_start, (unsigned long long)c->cycles);
}

static int16_t *wav_buf; static size_t wav_n, wav_cap;
static void wav_collect(Snes *s) {
    if (wav_n + s->audio_n > wav_cap) { wav_cap = (wav_cap + s->audio_n) * 2; wav_buf = realloc(wav_buf, wav_cap * 4); }
    memcpy(wav_buf + wav_n * 2, s->audio, (size_t)s->audio_n * 4);
    wav_n += s->audio_n; s->audio_n = 0;
}
static uint64_t audio_hash = 1469598103934665603ull;
static void wav_write(const char *path) {
    FILE *f = fopen(path, "wb");
    uint32_t data = (uint32_t)(wav_n * 4), rate = 32000, byte_rate = rate * 4, riff = 36 + data;
    uint16_t fmt = 1, ch = 2, align = 4, bits = 16; uint32_t fmtlen = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmtlen, 4, 1, f);
    fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&byte_rate, 4, 1, f);
    fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    fwrite(wav_buf, 4, wav_n, f); fclose(f);
}

static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* Pad for fight fuzzing: punches, dodges and directions only, never Start or Select (those pause the game / leave the bout). */
static uint16_t random_fight_pad(void) {
    static const uint16_t btn[] = { 0x8000, 0x4000, 0x0080, 0x0040, 0x0020, 0x0010, 0x0800, 0x0400, 0x0200, 0x0100 };
    uint16_t pad = 0;
    if (rnd() % 5) pad |= btn[rnd() % 10];
    if (rnd() % 4 == 0) pad |= btn[rnd() % 10];
    return pad;
}

static uint16_t random_pad(void) {
    static const uint16_t btn[] = { 0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400,
                                    0x0200, 0x0100, 0x0080, 0x0040, 0x0020, 0x0010 };
    uint16_t pad = 0;
    if (rnd() % 4) pad |= btn[rnd() % 12];
    if (rnd() % 3 == 0) pad |= 0x1000;                 /* Start */
    if (rnd() % 3 == 0) pad |= 0x0080;                 /* A */
    if (rnd() % 4 == 0) pad |= btn[rnd() % 12];
    return pad;
}

static void run_random(long frames) {
    uint16_t pad = 0; long hold = 0;
    for (long fr = 0; fr < frames && !snes.cpu.stopped; fr++) {
        if (hold-- <= 0) { pad = random_pad(); hold = 1 + rnd() % 20; }
        snes.joy[0] = pad;
        snes_run_frame(&snes);
    }
}

static void restore(const Snes *src) {
    memcpy(&snes, src, sizeof snes);
    snes.cpu.ctx = &snes;
    snes.user = NULL;
}

static void dump(const char *path) {
    FILE *o = fopen(path, "w");
    /* ROM-resident code */
    for (size_t i = 0; i < g_rom_size; i++) {
        if (!seen_rom[i]) continue;
        uint32_t addr = (uint32_t)(((i >> 15) << 16) | 0x8000 | (i & 0x7FFF));
        for (int mx = 0; mx < 4; mx++)
            if (seen_rom[i] & (1 << mx))
                fprintf(o, "%06X %d%d %02X %02X %02X %02X\n", addr, (mx >> 1) & 1, mx & 1,
                        g_rom[i], g_rom[(i + 1) % g_rom_size], g_rom[(i + 2) % g_rom_size],
                        g_rom[(i + 3) % g_rom_size]);
    }
    /* other (RAM) code */
    for (size_t i = 0; i < ((size_t)1 << HT_BITS); i++) {
        Rec *r = &table[i];
        if (!r->used) continue;
        fprintf(o, "%06X %d%d %02X %02X %02X %02X\n", r->addr, (r->mx >> 1) & 1, r->mx & 1,
                r->b[0], r->b[1], r->b[2], r->b[3]);
    }
    fclose(o);
}

/* "@FILE": read a pad script from a file. Whitespace and '#' comments are dropped, runs may be separated by newlines or commas. */
static char *load_input_file(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); exit(1); }
    char *out = malloc(1 << 22); size_t n = 0; int c, comment = 0;
    while ((c = fgetc(f)) != EOF && n < (1 << 22) - 2) {
        if (c == '#') comment = 1;
        if (c == '\n') { comment = 0; if (n && out[n - 1] != ',') out[n++] = ','; continue; }
        if (comment || c == ' ' || c == '\t' || c == '\r') continue;
        out[n++] = (char)c;
    }
    fclose(f);
    while (n && out[n - 1] == ',') n--;
    out[n] = 0;
    return out;
}

/* A hash of everything that is not in the big memories: CPU registers, cycle count, the PPU registers that shape the picture. */
static uint64_t regs_hash(const Snes *s) {
    uint64_t h = 1469598103934665603ull;
    const Cpu *c = &s->cpu;
    uint64_t v[] = { c->a, c->x, c->y, c->s, c->d, c->db, c->pb, c->pc, c->p, c->e, c->cycles, (uint64_t)s->scanline, s->nmitimen,
                     (uint64_t)s->apu_state, s->ppu.inidisp, s->ppu.obsel, s->ppu.bgmode, s->ppu.tm, s->ppu.ts, s->ppu.bgsc[0], s->ppu.bgsc[1],
                     s->ppu.bgsc[2], s->ppu.bgsc[3], s->ppu.bgnba[0], s->ppu.bgnba[1], (uint64_t)s->ppu.hofs[0], (uint64_t)s->ppu.hofs[1],
                     (uint64_t)s->ppu.hofs[2], (uint64_t)s->ppu.hofs[3], (uint64_t)s->ppu.vofs[0], (uint64_t)s->ppu.vofs[1], (uint64_t)s->ppu.vofs[2],
                     (uint64_t)s->ppu.vofs[3] };
    for (unsigned i = 0; i < sizeof v / sizeof *v; i++) h = fnv(h, &v[i], sizeof v[i]);
    return h;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s ROM OUT [--frames N] [--fuzz SEED] [--explore ITERS SEED] [--verbose]\n", argv[0]); return 1; }
    bool use_recomp = false; const char *wav_path = NULL; uint32_t watch_addr = 0xFFFFFFFF; long itrace = -1; long regs_from = -1, regs_to = -1; long hash_every = 0, dump_frame = -1; const char *dump_path = NULL; long frames = 600, iters = 0, shot_frame = -1; const char *shot_path = NULL, *input_spec = NULL; bool fuzz = false, verbose = false, lockstep = false; long fuzz_from = -1;
    long savest_frame = -1; const char *savest_path = NULL;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "--fuzz") && i + 1 < argc) { fuzz = true; rng = atoi(argv[++i]) | 1; }
        else if (!strcmp(argv[i], "--explore") && i + 2 < argc) { iters = atol(argv[++i]); rng = atoi(argv[++i]) | 1; }
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc) { shot_frame = atol(argv[++i]); shot_path = argv[++i]; }
        else if (!strcmp(argv[i], "--input") && i + 1 < argc) { input_spec = argv[++i]; if (input_spec[0] == '@') input_spec = load_input_file(input_spec + 1); }
        else if (!strcmp(argv[i], "--lockstep")) lockstep = true;
        else if (!strcmp(argv[i], "--fuzz-fight") && i + 2 < argc) { fuzz_from = atol(argv[++i]); rng = (unsigned)atoi(argv[++i]) * 2 + 1; }   /* FRAME SEED: from FRAME on, mash punches and dodges (no Start/Select) */
        else if (!strcmp(argv[i], "--dump") && i + 2 < argc) { dump_frame = atol(argv[++i]); dump_path = argv[++i]; }
        else if (!strcmp(argv[i], "--watch") && i + 1 < argc) watch_addr = strtoul(argv[++i], NULL, 16);
        else if (!strcmp(argv[i], "--regs") && i + 2 < argc) { regs_from = atol(argv[++i]); regs_to = atol(argv[++i]); }
        else if (!strcmp(argv[i], "--itrace") && i + 1 < argc) itrace = atol(argv[++i]);
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav_path = argv[++i];
        else if (!strcmp(argv[i], "--hash") && i + 1 < argc) hash_every = atol(argv[++i]);
        else if (!strcmp(argv[i], "--recomp")) use_recomp = true;
        else if (!strcmp(argv[i], "--wide") && i + 1 < argc) ppu_wide_extra = atoi(argv[++i]);   /* extra columns per side */
        else if (!strcmp(argv[i], "--wide-fill") && i + 1 < argc) { ++i; ppu_wide_fill = !strcmp(argv[i], "mirror") ? WIDE_MIRROR : !strcmp(argv[i], "edge") ? WIDE_EDGE : !strcmp(argv[i], "wrap") ? WIDE_WRAP : !strcmp(argv[i], "clip") ? WIDE_CLIP : WIDE_PAN; }
        else if (!strcmp(argv[i], "--savestate") && i + 2 < argc) { savest_frame = atol(argv[++i]); savest_path = argv[++i]; }   /* port-format .state at FRAME */
        else if (!strcmp(argv[i], "--gloves") && i + 1 < argc) ppu_gloves_color = (int)strtol(argv[++i], NULL, 16);   /* RGB555 hex, for tests */
        else if (!strcmp(argv[i], "--shorts") && i + 1 < argc) ppu_shorts_color = (int)strtol(argv[++i], NULL, 16);
        else if (!strcmp(argv[i], "--verbose")) verbose = true;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); size_t n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *rom = malloc(n);
    if (fread(rom, 1, n, f) != n) { fprintf(stderr, "short read\n"); return 1; }
    fclose(f);
    g_rom = rom; g_rom_size = n;

    table = calloc((size_t)1 << HT_BITS, sizeof(Rec));
    seen_rom = calloc(n, 1);
    snes_init(&snes, rom, n);
    snes.cpu.on_insn = on_insn;
    if (watch_addr != 0xFFFFFFFF) { g_watch = watch_addr; snes.on_write = on_write_watch; }
#ifdef USE_RECOMP
    if (use_recomp) { recomp_init(); snes.step = recomp_step; snes.cpu.on_insn = NULL; }
#else
    if (use_recomp) { fprintf(stderr, "built without recompiler support\n"); return 1; }
#endif
    static uint32_t fbuf[(256 + 2 * PPU_MAX_EXTRA) * 224];
    if (shot_path || lockstep) snes.fb = fbuf;
    /* coverage of the run, reported with --lockstep so a pass can be judged by what it actually exercised */
    long cv_fight = 0, cv_opp_hurt = 0, cv_player_hurt = 0; int cv_mode_seen = 0; int cv_kd_p = 0, cv_kd_o = 0;

    if (iters) {
        enum { MAXC = 400 };
        static Snes *corpus[MAXC];
        int nc = 0;
        for (long fr = 0; fr < (input_spec ? frames : 300); fr++) {      /* boot / scripted prefix */
            if (input_spec) {
                uint16_t m = 0; const char *q = input_spec;
                while (*q) {
                    long f0, hold; unsigned mask; int used = 0;
                    if (sscanf(q, "%ld:%x:%ld%n", &f0, &mask, &hold, &used) < 3) break;
                    if (fr >= f0 && fr < f0 + hold) m |= mask;
                    q += used; if (*q == ',') q++;
                }
                snes.joy[0] = m;
            }
            snes_run_frame(&snes);
        }
        snes.joy[0] = 0;
        corpus[nc] = malloc(sizeof(Snes)); memcpy(corpus[nc++], &snes, sizeof(Snes));
        for (long it = 0; it < iters; it++) {
            int idx = (rnd() % 2) ? (int)(rnd() % nc) : nc - 1 - (int)(rnd() % (nc < 10 ? nc : 10));
            restore(corpus[idx]);
            size_t before = nrec;
            run_random(30 + rnd() % 300);
            if (nrec > before) {
                int slot = nc < MAXC ? nc++ : 1 + (int)(rnd() % (MAXC - 1));
                if (!corpus[slot]) corpus[slot] = malloc(sizeof(Snes));
                memcpy(corpus[slot], &snes, sizeof(Snes));
            }
            if (verbose && it % 200 == 0)
                fprintf(stderr, "iter %ld corpus=%d unique=%zu\n", it, nc, nrec);
        }
        fprintf(stderr, "explore done: corpus=%d unique_insns=%zu\n", nc, nrec);
        if (shot_path) {                       /* --shot DIR_PREFIX: screenshot every saved state */
            for (int i = 0; i < nc; i++) {
                restore(corpus[i]); snes.fb = fbuf;
                snes_run_frame(&snes); snes_run_frame(&snes);
                char pth[512]; snprintf(pth, sizeof pth, "%s%03d.png", shot_path, i);
                write_png(pth, fbuf, ppu_line_width(), 224, 1);
            }
        }
    } else {
        for (long fr = 0; fr < frames && !snes.cpu.stopped; fr++) {
            if (input_spec) {
                uint16_t m = 0; const char *q = input_spec;
                while (*q) {
                    long f0, hold; unsigned mask; int used = 0;
                    if (sscanf(q, "%ld:%x:%ld%n", &f0, &mask, &hold, &used) < 3) break;
                    if (fr >= f0 && fr < f0 + hold) m |= mask;
                    q += used; if (*q == ',') q++;
                }
                snes.joy[0] = m;
            }
            if (fuzz) { static uint16_t pad; static long hold; if (hold-- <= 0) { pad = random_pad(); hold = 1 + rnd() % 20; } snes.joy[0] |= pad; }
            if (fuzz_from >= 0 && fr >= fuzz_from) { static uint16_t fpad; static long fhold; if (fhold-- <= 0) { fpad = random_fight_pad(); fhold = 1 + rnd() % 12; } snes.joy[0] = fpad; }
            if (fr == itrace) { snes.cpu.on_insn = on_insn_print;
#ifdef USE_RECOMP
                recomp_trace = use_recomp;
#endif
            }
            snes_run_frame(&snes);
            audio_hash = fnv(audio_hash, snes.audio, (size_t)snes.audio_n * 4);
            if (wav_path) wav_collect(&snes); else snes.audio_n = 0;
            if (fr == itrace) {
                snes.cpu.on_insn = NULL;
#ifdef USE_RECOMP
                recomp_trace = 0;
#endif
            }
            if (fr >= regs_from && fr <= regs_to)
                printf("f%ld pc=%02X:%04X a=%04X x=%04X y=%04X s=%04X d=%04X db=%02X p=%02X e=%d cyc=%llu\n", fr, snes.cpu.pb, snes.cpu.pc,
                       snes.cpu.a, snes.cpu.x, snes.cpu.y, snes.cpu.s, snes.cpu.d, snes.cpu.db, snes.cpu.p, snes.cpu.e, (unsigned long long)snes.cpu.cycles);
            if (lockstep) {
                uint64_t pic = 1469598103934665603ull;
                pic = fnv(pic, fbuf, (size_t)ppu_line_width() * 224 * 4);
                printf("%ld %016llx %016llx %016llx %016llx\n", fr, (unsigned long long)state_hash(&snes), (unsigned long long)audio_hash,
                       (unsigned long long)regs_hash(&snes), (unsigned long long)pic);
                const uint8_t *w = snes.wram;
                if (snes.ppu.bgmode == 0x29 && w[0x89F] && w[0xB14]) {            /* in a bout (see docs/ram_map.md) */
                    cv_fight++;
                    if (w[0x99F] < 0x50) cv_opp_hurt++;
                    if (w[0x89F] < 0x50) cv_player_hurt++;
                }
                if (w[0x89D] > cv_kd_p) cv_kd_p = w[0x89D];
                if (w[0x99D] > cv_kd_o) cv_kd_o = w[0x99D];
                cv_mode_seen |= (snes.ppu.bgmode & 0x20) ? 2 : 1;          /* bit 0: a menu mode (0x09) was shown, bit 1: a bout mode (0x29) */
            } else if (hash_every && fr % hash_every == 0) printf("%ld %016llx %016llx\n", fr, (unsigned long long)state_hash(&snes), (unsigned long long)audio_hash);
            if (dump_path && fr == dump_frame) { FILE *d = fopen(dump_path, "wb"); fwrite(snes.wram, 1, sizeof snes.wram, d); fwrite(snes.ppu.vram, 1, 0x10000, d); fclose(d); }
            if (savest_path && fr == savest_frame) {
                FILE *sf = fopen(savest_path, "wb"); uint32_t sz = sizeof snes;
                fwrite("SPOSTATE", 1, 8, sf); fwrite(&sz, 4, 1, sf); fwrite(&snes, sizeof snes, 1, sf); fclose(sf);
            }
            if (shot_path && fr == shot_frame) write_png(shot_path, fbuf, ppu_line_width(), 224, 2);
            if (shot_path && fr == shot_frame) {
                const Ppu *q = &snes.ppu;
                fprintf(stderr, "ppu f%ld: mode=%02x tm=%02x ts=%02x obsel=%02x sc=%02x,%02x,%02x,%02x nba=%02x,%02x hofs=%d,%d,%d,%d vofs=%d,%d,%d,%d\n", fr,
                        q->bgmode, q->tm, q->ts, q->obsel, q->bgsc[0], q->bgsc[1], q->bgsc[2], q->bgsc[3], q->bgnba[0], q->bgnba[1],
                        q->hofs[0], q->hofs[1], q->hofs[2], q->hofs[3], q->vofs[0], q->vofs[1], q->vofs[2], q->vofs[3]);
            }
            if (verbose && fr % 60 == 0)
                fprintf(stderr, "frame %ld pc=%02X:%04X a=%04X e=%d p=%02X nmitimen=%02X apu=%d "
                        "in=%02X%02X%02X%02X out=%02X%02X%02X%02X unique=%zu\n",
                        fr, snes.cpu.pb, snes.cpu.pc, snes.cpu.a, snes.cpu.e, snes.cpu.p,
                        snes.nmitimen, snes.apu_state, snes.apu_in[0], snes.apu_in[1],
                        snes.apu_in[2], snes.apu_in[3], snes.apu_out[0], snes.apu_out[1],
                        snes.apu_out[2], snes.apu_out[3], nrec);
        }
        fprintf(stderr, "frames=%llu pc=%02X:%04X stopped=%d unique_insns=%zu apu_state=%d\n",
                (unsigned long long)snes.frame, snes.cpu.pb, snes.cpu.pc, snes.cpu.stopped, nrec,
                snes.apu_state);
        if (lockstep)
            fprintf(stderr, "coverage: fight_frames=%ld opponent_hurt_frames=%ld player_hurt_frames=%ld max_knockdowns(player,opponent)=%d,%d bgmodes_seen=0x%02x wins=%d losses=%d\n",
                    cv_fight, cv_opp_hurt, cv_player_hurt, cv_kd_p, cv_kd_o, cv_mode_seen, snes.wram[0x609], snes.wram[0x60A]);
    }
    {
        Ppu *p = &snes.ppu;
        fprintf(stderr, "PPU: bgmode=%02X inidisp=%02X tm=%02X ts=%02X obsel=%02X setini=%02X bgsc=%02X,%02X,%02X,%02X nba=%02X,%02X\n",
                p->bgmode, p->inidisp, p->tm, p->ts, p->obsel, p->setini,
                p->bgsc[0], p->bgsc[1], p->bgsc[2], p->bgsc[3], p->bgnba[0], p->bgnba[1]);
        fprintf(stderr, "non-zero writes:");
        for (int i = 0x23; i <= 0x33; i++) fprintf(stderr, " %04X:%u", 0x2100 + i, p->reg_nonzero[i]);
        fprintf(stderr, " 2106:%u\n", p->reg_nonzero[6]);
        fprintf(stderr, "BGMODE writes by mode:");
        for (int i = 0; i < 8; i++) fprintf(stderr, " %d:%u", i, p->mode_writes[i]);
        fprintf(stderr, "\n");
    }
#ifdef USE_RECOMP
    if (use_recomp) fprintf(stderr, "recomp: blocks=%llu interp_steps=%llu\n", recomp_blocks_run, recomp_interp_steps);
#endif
    if (verbose) {
        Spc *c = &snes.spc;
        fprintf(stderr, "SPC pc=%04X a=%02X x=%02X y=%02X sp=%02X psw=%02X cycles=%llu stopped=%d sleeping=%d ctrl=%02X\n",
                c->pc, c->a, c->x, c->y, c->sp, c->psw, (unsigned long long)c->cycles, c->stopped, c->sleeping, snes.apu_ctrl);
        fprintf(stderr, "ports in=%02X%02X%02X%02X out=%02X%02X%02X%02X\n", snes.apu_in[0], snes.apu_in[1], snes.apu_in[2], snes.apu_in[3],
                snes.apu_out[0], snes.apu_out[1], snes.apu_out[2], snes.apu_out[3]);
        fprintf(stderr, "DSP regs:");
        for (int i = 0; i < 128; i++) { if (i % 16 == 0) fprintf(stderr, "\n %02X:", i); fprintf(stderr, " %02X", snes.dsp.registers[i]); }
        fprintf(stderr, "\ntimers: en=%d t0=%d/%d t1=%d/%d t2=%d/%d\n", snes.apu_en, snes.tmr[0].target, snes.tmr[0].stage2, snes.tmr[1].target, snes.tmr[1].stage2, snes.tmr[2].target, snes.tmr[2].stage2);
    }
    if (wav_path) { wav_write(wav_path); fprintf(stderr, "wav: %zu samples (%.1fs)\n", wav_n, wav_n / 32000.0); }
    dump(argv[2]);
    return 0;
}
