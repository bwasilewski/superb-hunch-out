/* Runs the CPU core against SingleStepTests/65816 vectors converted to text
 * (see tools/fetch_sst.py). usage: cpu_sst FILE... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../cpu.h"

static uint8_t mem[1 << 24];
static uint32_t touched[4096]; static int ntouched;
static uint8_t rd(void *c, uint32_t a) { return mem[a & 0xFFFFFF]; }
static void wr(void *c, uint32_t a, uint8_t v) { a &= 0xFFFFFF; mem[a] = v; }

static void set_ram(const char *s, int record) {
    char *e; for (;;) {
        unsigned long a = strtoul(s, &e, 10); if (e == s) break; s = e;
        unsigned long v = strtoul(s, &e, 10); s = e;
        mem[a] = v; if (record && ntouched < 4096) touched[ntouched++] = a;
    }
}

int main(int argc, char **argv) {
    static char line[1 << 16], name[128];
    int total_fail = 0, total = 0, files_bad = 0;
    for (int fi = 1; fi < argc; fi++) {
        FILE *f = fopen(argv[fi], "r"); if (!f) continue;
        int fails = 0, n = 0; char first[512] = "";
        Cpu c; memset(&c, 0, sizeof c);
        c.read = rd; c.write = wr;
        while (fgets(line, sizeof line, f)) {
            if (line[0] != 'T') continue;
            snprintf(name, sizeof name, "%.*s", (int)sizeof name - 1, line + 2); name[strcspn(name, "\n")] = 0;
            unsigned pc, s, p, a, x, y, db, d, pb, e;
            if (!fgets(line, sizeof line, f)) break;
            if (sscanf(line + 2, "%u %u %u %u %u %u %u %u %u %u", &pc, &s, &p, &a, &x, &y, &db, &d, &pb, &e) != 10) break;
            for (int i = 0; i < ntouched; i++) mem[touched[i]] = 0;
            ntouched = 0;
            if (!fgets(line, sizeof line, f)) break;
            set_ram(line + 2, 1);
            c.pc = pc; c.s = s; c.p = p; c.a = a; c.x = x; c.y = y; c.db = db; c.d = d; c.pb = pb; c.e = e;
            c.stopped = c.waiting = false;
            cpu_step(&c);
            unsigned fpc, fs, fp, fa, fx, fy, fdb, fd, fpb, fe;
            if (!fgets(line, sizeof line, f)) break;
            if (sscanf(line + 2, "%u %u %u %u %u %u %u %u %u %u", &fpc, &fs, &fp, &fa, &fx, &fy, &fdb, &fd, &fpb, &fe) != 10) break;
            if (!fgets(line, sizeof line, f)) break;
            int ok = c.pc == fpc && c.s == fs && c.p == fp && c.a == fa && c.x == fx && c.y == fy &&
                     c.db == fdb && c.d == fd && c.pb == fpb && c.e == fe;
            char why[200] = "";
            if (!ok) snprintf(why, sizeof why, "pc %04X/%04X s %04X/%04X p %02X/%02X a %04X/%04X x %04X/%04X y %04X/%04X db %02X/%02X d %04X/%04X pb %02X/%02X e %d/%d",
                c.pc, fpc, c.s, fs, c.p, fp, c.a, fa, c.x, fx, c.y, fy, c.db, fdb, c.d, fd, c.pb, fpb, c.e, fe);
            const char *q = line + 2; char *en;
            for (;;) {
                unsigned long ad = strtoul(q, &en, 10); if (en == q) break; q = en;
                unsigned long v = strtoul(q, &en, 10); q = en;
                if (mem[ad] != v) { ok = 0; if (!why[0]) snprintf(why, sizeof why, "mem[%06lX]=%02X want %02lX", ad, mem[ad], v); }
            }
            n++;
            if (!ok) { fails++; if (!first[0]) snprintf(first, sizeof first, "%s: %s", name, why); }
        }
        fclose(f);
        total += n; total_fail += fails;
        if (fails) { files_bad++; printf("%-24s %3d/%3d fail  e.g. %s\n", strrchr(argv[fi], '/') + 1, fails, n, first); }
    }
    printf("TOTAL %d tests, %d failed, %d files with failures\n", total, total_fail, files_bad);
    return total_fail != 0;
}
