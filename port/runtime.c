#include "runtime.h"
#include "recomp.h"
#include <stdio.h>

#ifdef SPO_NO_GEN
/* Interpreter-only build: no recompiled blocks are linked in, every instruction runs on the interpreter. */
static void gen_register_all(RegFn reg) { (void)reg; }
#else
void gen_register_all(RegFn reg);
#endif

#define TABLE_BITS 21                 /* 64 banks x 32 KiB */
static BlockFn table[1u << TABLE_BITS];
static uint16_t cost_pre[1u << TABLE_BITS];   /* cost of all but the block's last instruction */
unsigned long long recomp_blocks_run, recomp_interp_steps;
int recomp_trace;

static void reg(uint32_t addr, BlockFn fn, int ninsn, int nbytes, int pre) {
    (void)ninsn; (void)nbytes;
    uint32_t k = ((addr >> 16) & 0x3F) << 15 | (addr & 0x7FFF);
    table[k] = fn; cost_pre[k] = pre;
}

void recomp_init(void) { gen_register_all(reg); }

static inline int lookup(uint32_t pc, BlockFn *fn) {
    if (!(pc & 0x8000)) return -1;
    uint32_t bank = (pc >> 16) & 0xFF;
    if ((bank & 0x7F) >= 0x40) return -1;
    uint32_t k = ((bank & 0x3F) << 15) | (pc & 0x7FFF);
    *fn = table[k];
    return *fn ? cost_pre[k] : -1;
}

int recomp_step(Snes *s) {
    Cpu *c = &s->cpu;
    if (c->stopped || c->waiting) { c->cycles += 2; return 2; }
    uint32_t pc = ((uint32_t)c->pb << 16) | c->pc;
    BlockFn f = 0;
    int pre = lookup(pc, &f);
    /* Only run the whole block if the interpreter would also have started its last
     * instruction within this scanline's budget: keeps timing identical. */
    if (recomp_trace && f && pre < s->step_budget)
        printf("%06X blk sl=%d ls=%llu cyc=%llu\n", pc, s->scanline, (unsigned long long)s->line_start, (unsigned long long)c->cycles);
    if (f && pre < s->step_budget) {
        uint32_t n = f(c);
        if (n != GUARD_FAIL) {
            c->pb = n >> 16; c->pc = (uint16_t)n;
            recomp_blocks_run++;
            return 0;
        }
    }
    recomp_interp_steps++;
    cpu_step(c);
    return 0;
}
