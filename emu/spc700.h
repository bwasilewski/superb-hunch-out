#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Sony SPC700 core (the SNES audio CPU). Instruction-level with per-opcode
 * cycle counts; memory accesses go through the callbacks. */
typedef struct Spc Spc;
struct Spc {
    uint16_t pc;
    uint8_t a, x, y, sp, psw;
    bool stopped, sleeping;
    uint64_t cycles;
    uint8_t (*read)(void *ctx, uint16_t addr);
    void (*write)(void *ctx, uint16_t addr, uint8_t val);
    void *ctx;
};

enum { SPC_C = 0x01, SPC_Z = 0x02, SPC_I = 0x04, SPC_H = 0x08, SPC_B = 0x10, SPC_P = 0x20, SPC_V = 0x40, SPC_N = 0x80 };

/* Executes one instruction; returns the number of SPC cycles it took (2 if halted). */
int spc_step(Spc *s);
