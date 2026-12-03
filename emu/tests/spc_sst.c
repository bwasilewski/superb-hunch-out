/* Runs the SPC700 core against SingleStepTests/spc700 vectors (see tools/fetch_spc_sst.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../spc700.h"

static uint8_t mem[65536];
static uint8_t rd(void *c, uint16_t a) { return mem[a]; }
static void wr(void *c, uint16_t a, uint8_t v) { mem[a] = v; }
static void set_ram(const char *s) { char *e; for (;;) { unsigned long a = strtoul(s, &e, 10); if (e == s) break; s = e; unsigned long v = strtoul(s, &e, 10); s = e; mem[a] = v; } }

int main(int argc, char **argv) {
    static char line[1 << 16], name[128];
    int total = 0, failed = 0, bad_files = 0;
    for (int fi = 1; fi < argc; fi++) {
        FILE *f = fopen(argv[fi], "r"); if (!f) continue;
        int n = 0, fails = 0; char first[400] = "";
        Spc s; memset(&s, 0, sizeof s); s.read = rd; s.write = wr;
        while (fgets(line, sizeof line, f)) {
            if (line[0] != 'T') continue;
            snprintf(name, sizeof name, "%.*s", (int)strcspn(line + 2, "\n"), line + 2);
            unsigned pc, a, x, y, sp, psw;
            if (!fgets(line, sizeof line, f)) break;
            sscanf(line + 2, "%u %u %u %u %u %u", &pc, &a, &x, &y, &sp, &psw);
            memset(mem, 0, sizeof mem);
            if (!fgets(line, sizeof line, f)) break;
            set_ram(line + 2);
            s.pc = pc; s.a = a; s.x = x; s.y = y; s.sp = sp; s.psw = psw; s.stopped = s.sleeping = false; s.cycles = 0;
            int cy = spc_step(&s);
            unsigned fpc, fa, fx, fy, fsp, fpsw;
            if (!fgets(line, sizeof line, f)) break;
            sscanf(line + 2, "%u %u %u %u %u %u", &fpc, &fa, &fx, &fy, &fsp, &fpsw);
            if (!fgets(line, sizeof line, f)) break;
            char ramline[1 << 14]; snprintf(ramline, sizeof ramline, "%.*s", (int)sizeof ramline - 1, line + 2);
            unsigned want_cy = 0;
            if (!fgets(line, sizeof line, f)) break;
            sscanf(line + 2, "%u", &want_cy);
            int ok = s.pc == fpc && s.a == fa && s.x == fx && s.y == fy && s.sp == fsp && s.psw == fpsw && (unsigned)cy == want_cy;
            char why[200] = "";
            if (!ok) snprintf(why, sizeof why, "pc %04X/%04X a %02X/%02X x %02X/%02X y %02X/%02X sp %02X/%02X psw %02X/%02X cyc %d/%u",
                              s.pc, fpc, s.a, fa, s.x, fx, s.y, fy, s.sp, fsp, s.psw, fpsw, cy, want_cy);
            const char *q = ramline; char *en;
            for (;;) { unsigned long ad = strtoul(q, &en, 10); if (en == q) break; q = en; unsigned long v = strtoul(q, &en, 10); q = en;
                if (mem[ad] != v) { ok = 0; if (!why[0]) snprintf(why, sizeof why, "mem[%04lX]=%02X want %02lX", ad, mem[ad], v); } }
            n++; if (!ok) { fails++; if (!first[0]) snprintf(first, sizeof first, "%s: %s", name, why); }
        }
        fclose(f); total += n; failed += fails;
        if (fails) { bad_files++; printf("%-8s %3d/%3d fail  e.g. %s\n", strrchr(argv[fi], '/') + 1, fails, n, first); }
    }
    printf("TOTAL %d tests, %d failed, %d files with failures\n", total, failed, bad_files);
    return failed != 0;
}
