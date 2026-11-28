#pragma once
#include "../emu/snes.h"

/* Hybrid executor: runs recompiled blocks where available, falls back to the
 * interpreter for WRAM code, unknown jump targets and M/X/E guard failures. */
void recomp_init(void);
int recomp_step(Snes *s);
extern int recomp_trace;
extern unsigned long long recomp_blocks_run, recomp_interp_steps;
