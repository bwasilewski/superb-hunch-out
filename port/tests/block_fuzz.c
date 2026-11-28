/* Differential test: every recompiled block vs. the interpreter, from random
 * CPU states over a hash-backed memory. Compares registers, next PC, cycles,
 * and the exact sequence of (non-code) memory reads and all writes.
 * usage: block_fuzz ROM [trials_per_mx_combo=40] [seed] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../recomp.h"

void gen_register_all(RegFn reg);

typedef struct { uint32_t addr; BlockFn fn; int ninsn, nbytes; } Blk;
static Blk *blks; static size_t nblks, capblks;
static void reg(uint32_t addr, BlockFn fn, int ninsn, int nbytes, int pre) {
    if (nblks == capblks) { capblks = capblks ? capblks * 2 : 1024; blks = realloc(blks, capblks * sizeof *blks); }
    blks[nblks++] = (Blk){ addr, fn, ninsn, nbytes };
}

static uint8_t *rom; static size_t rom_size;
static uint32_t salt;
typedef struct { uint32_t a; uint8_t v; } W;
static W ovr[1 << 18]; static int novr;
static W wlog[1 << 18]; static int nw;
static uint32_t rlog[1 << 18]; static uint8_t rval[1 << 18]; static int nr;
static uint32_t code_lo, code_hi;      /* current block's code range: reads here aren't logged */

static uint8_t hashbyte(uint32_t a) { uint32_t h = (a ^ salt) * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; return (uint8_t)h; }
static int is_rom(uint32_t a) { return (a & 0xFFFF) >= 0x8000 && ((a >> 16) & 0x7F) < 0x40; }
static uint8_t mrd(void *ctx, uint32_t a) {
    a &= 0xFFFFFF;
    uint8_t v = 0; int found = 0;
    if (a >= code_lo && a < code_hi)       /* code bytes are immutable ROM: the block never re-reads them */
        return rom[(((a >> 16) & 0x7F) << 15 | (a & 0x7FFF)) % rom_size];
    for (int i = novr - 1; i >= 0; i--) if (ovr[i].a == a) { v = ovr[i].v; found = 1; break; }
    if (!found) v = is_rom(a) ? rom[(((a >> 16) & 0x7F) << 15 | (a & 0x7FFF)) % rom_size] : hashbyte(a);
    if (nr < (1 << 18)) { rlog[nr] = a; rval[nr++] = v; }
    return v;
}
static void mwr(void *ctx, uint32_t a, uint8_t v) {
    a &= 0xFFFFFF;
    if (nw < (1 << 18)) wlog[nw++] = (W){ a, v };
    if (novr < (1 << 18)) ovr[novr++] = (W){ a, v };
}
static uint32_t rng;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    int trials = argc > 2 ? atoi(argv[2]) : 40;
    rng = (argc > 3 ? atoi(argv[3]) : 12345) | 1;
    FILE *f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size); if (fread(rom, 1, rom_size, f) != rom_size) return 1; fclose(f);
    gen_register_all(reg);
    printf("%zu blocks\n", nblks);
    long total = 0, fails = 0, skipped_blocks = 0; int shown = 0;
    for (size_t bi = 0; bi < nblks; bi++) {
        Blk *b = &blks[bi];
        code_lo = b->addr; code_hi = b->addr + b->nbytes;
        int ran = 0;
        for (int combo = 0; combo < 4; combo++) {
            for (int t = 0; t < trials; t++) {
                Cpu base; memset(&base, 0, sizeof base);
                base.a = rnd(); base.x = rnd(); base.y = rnd(); base.s = rnd(); base.d = rnd();
                base.db = rnd(); base.pb = b->addr >> 16; base.pc = b->addr; base.e = false;
                uint8_t p = rnd();
                p &= ~(FLAG_M | FLAG_X | FLAG_D);
                if (combo & 1) p |= FLAG_M;
                if (combo & 2) p |= FLAG_X;
                if ((rnd() & 3) == 0) p |= FLAG_D;
                base.p = p;
                if (p & FLAG_X) { base.x &= 0xFF; base.y &= 0xFF; }
                if (t & 1) { base.s = 0x1000 + (rnd() & 0x1FF); }       /* keep stack in a sane place half the time */
                salt = rnd();
                Cpu A = base, B = base;
                A.read = B.read = mrd; A.write = B.write = mwr;
                novr = nw = nr = 0;
                uint32_t next = b->fn(&A);
                if (next == GUARD_FAIL) goto nextcombo;
                int nwA = nw, nrA = nr; static W wA[1 << 18]; static uint32_t rA[1 << 18]; static uint8_t rvA[1 << 18];
                memcpy(wA, wlog, nwA * sizeof(W)); memcpy(rA, rlog, nrA * 4); memcpy(rvA, rval, nrA);
                novr = nw = nr = 0;
                for (int k = 0; k < b->ninsn; k++) cpu_step(&B);
                uint32_t nextB = ((uint32_t)B.pb << 16) | B.pc;
                int ok = next == nextB && A.a == B.a && A.x == B.x && A.y == B.y && A.s == B.s && A.d == B.d &&
                         A.db == B.db && A.p == B.p && A.e == B.e && A.waiting == B.waiting &&
                         A.stopped == B.stopped && A.cycles == B.cycles && nwA == nw && nrA == nr;
                for (int i = 0; ok && i < nw; i++) ok = wA[i].a == wlog[i].a && wA[i].v == wlog[i].v;
                for (int i = 0; ok && i < nr; i++) ok = rA[i] == rlog[i];
                ran++; total++;
                if (!ok) {
                    fails++;
                    if (shown++ < 12) {
                        printf("MISMATCH blk %06X (m=%d x=%d d=%d): next %06X/%06X a %04X/%04X x %04X/%04X y %04X/%04X s %04X/%04X d %04X/%04X db %02X/%02X p %02X/%02X cyc %llu/%llu writes %d/%d reads %d/%d\n",
                               b->addr, !!(p & FLAG_M), !!(p & FLAG_X), !!(p & FLAG_D), next, nextB, A.a, B.a, A.x, B.x, A.y, B.y, A.s, B.s, A.d, B.d, A.db, B.db, A.p, B.p,
                               (unsigned long long)A.cycles, (unsigned long long)B.cycles, nwA, nw, nrA, nr);
                    }
                }
            }
            nextcombo:;
        }
        if (!ran) skipped_blocks++;
    }
    printf("TOTAL %ld runs, %ld mismatches; %ld blocks never reachable by a guard combo\n", total, fails, skipped_blocks);
    return fails != 0;
}
