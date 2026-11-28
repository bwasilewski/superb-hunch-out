#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { FLAG_C = 0x01, FLAG_Z = 0x02, FLAG_I = 0x04, FLAG_D = 0x08,
       FLAG_X = 0x10, FLAG_M = 0x20, FLAG_V = 0x40, FLAG_N = 0x80 };

typedef struct Cpu Cpu;
struct Cpu {
    uint16_t a, x, y, s, d, pc;
    uint8_t db, pb, p;
    bool e;                 /* emulation flag */
    bool stopped;           /* STP executed */
    bool waiting;           /* WAI executed, waiting for interrupt */
    uint64_t cycles;        /* rough count, not cycle accurate */

    /* bus callbacks */
    uint8_t (*read)(void *ctx, uint32_t addr);
    void (*write)(void *ctx, uint32_t addr, uint8_t val);
    void *ctx;
    /* optional: called before every instruction executes */
    void (*on_insn)(Cpu *cpu, uint32_t addr, uint8_t opcode);
};

void cpu_reset(Cpu *c);
/* Execute one instruction (or idle one step if waiting/stopped). Returns cycles used. */
int cpu_step(Cpu *c);
void cpu_nmi(Cpu *c);
void cpu_irq(Cpu *c);   /* honours the I flag */
/* BRK (cop=0) / COP (cop=1) entry; PB:PC must already point past the 2-byte instruction. */
void cpu_software_int(Cpu *c, int cop);
