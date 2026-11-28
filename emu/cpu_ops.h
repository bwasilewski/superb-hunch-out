/* Shared 65816 semantics: memory/stack helpers, addressing, ALU. Included by the
 * interpreter (cpu.c) and by recompiled code, so both behave identically. */
#pragma once
#include "cpu.h"
#include "optable.h"
/* WDC 65C816 core. Instruction-accurate (not cycle-accurate): bus accesses
 * are counted as a rough cycle estimate. */

typedef struct { uint32_t addr; bool wrap; bool imm; } EA;

static bool nowrap;    /* 65816-native stack instructions don't wrap in page 1 */

static inline uint8_t rd(Cpu *c, uint32_t a) { return c->read(c->ctx, a & 0xFFFFFF); }
static inline void wr(Cpu *c, uint32_t a, uint8_t v) { c->write(c->ctx, a & 0xFFFFFF, v); }
static inline bool m8(const Cpu *c) { return c->e || (c->p & FLAG_M); }
static inline bool x8(const Cpu *c) { return c->e || (c->p & FLAG_X); }

/* address of byte following 'a'; wrap keeps the bank (direct page / stack ops) */
static inline uint32_t next(uint32_t a, bool wrap) {
    return wrap ? ((a & 0xFF0000) | ((a + 1) & 0xFFFF)) : ((a + 1) & 0xFFFFFF);
}
static inline uint16_t rd16(Cpu *c, uint32_t a, bool wrap) {
    uint8_t lo = rd(c, a);
    return lo | (rd(c, next(a, wrap)) << 8);
}
static inline void wr16(Cpu *c, uint32_t a, uint16_t v, bool wrap) {
    wr(c, a, v & 0xFF);
    wr(c, next(a, wrap), v >> 8);
}

static inline uint8_t fetch8(Cpu *c) { return rd(c, (c->pb << 16) | c->pc++); }
static inline uint16_t fetch16(Cpu *c) { uint8_t lo = fetch8(c); return lo | (fetch8(c) << 8); }

static inline void push8(Cpu *c, uint8_t v) {
    wr(c, c->s, v);
    c->s = (c->e && !nowrap) ? (0x100 | ((c->s - 1) & 0xFF)) : (uint16_t)(c->s - 1);
}
static inline uint8_t pull8(Cpu *c) {
    c->s = (c->e && !nowrap) ? (0x100 | ((c->s + 1) & 0xFF)) : (uint16_t)(c->s + 1);
    return rd(c, c->s);
}
static inline void push16(Cpu *c, uint16_t v) { push8(c, v >> 8); push8(c, v & 0xFF); }
static inline uint16_t pull16(Cpu *c) { uint8_t lo = pull8(c); return lo | (pull8(c) << 8); }

static inline void set_p(Cpu *c, uint8_t v) {
    c->p = v;
    if (c->e) c->p |= 0x30;
    if (x8(c)) { c->x &= 0xFF; c->y &= 0xFF; }
}

static inline void nz(Cpu *c, uint16_t v, bool is8) {
    c->p &= ~(FLAG_N | FLAG_Z);
    if (is8) { v &= 0xFF; c->p |= (v & 0x80) ? FLAG_N : 0; }
    else c->p |= (v & 0x8000) ? FLAG_N : 0;
    if (!v) c->p |= FLAG_Z;
}
static inline void setflag(Cpu *c, uint8_t f, bool on) { c->p = on ? (c->p | f) : (c->p & ~f); }
static inline void set_a(Cpu *c, uint16_t v, bool is8) { c->a = is8 ? ((c->a & 0xFF00) | (v & 0xFF)) : v; }

/* ------------------------------------------------------------------ EA */
static inline uint32_t dpaddr(Cpu *c, uint8_t off, uint16_t idx) {
    if (c->e && (c->d & 0xFF) == 0) return (c->d & 0xFF00) | ((off + idx) & 0xFF);
    return (uint16_t)(c->d + off + idx);
}

static inline EA get_ea(Cpu *c, int mode) {
    EA e = { 0, false, false };
    uint32_t t;
    switch (mode) {
    case AM_immM: e.imm = true; e.addr = (c->pb << 16) | c->pc; c->pc += m8(c) ? 1 : 2; break;
    case AM_immX: e.imm = true; e.addr = (c->pb << 16) | c->pc; c->pc += x8(c) ? 1 : 2; break;
    case AM_imm8: e.imm = true; e.addr = (c->pb << 16) | c->pc; c->pc += 1; break;
    case AM_dp:   e.addr = dpaddr(c, fetch8(c), 0); e.wrap = true; break;
    case AM_dpx:  e.addr = dpaddr(c, fetch8(c), c->x); e.wrap = true; break;
    case AM_dpy:  e.addr = dpaddr(c, fetch8(c), c->y); e.wrap = true; break;
    case AM_abs:  e.addr = (c->db << 16) | fetch16(c); break;
    case AM_absx: t = (c->db << 16) | fetch16(c); e.addr = (t + c->x) & 0xFFFFFF; break;
    case AM_absy: t = (c->db << 16) | fetch16(c); e.addr = (t + c->y) & 0xFFFFFF; break;
    case AM_long: { uint32_t lo = fetch16(c); e.addr = lo | (fetch8(c) << 16); } break;
    case AM_longx: { uint32_t lo = fetch16(c); t = lo | (fetch8(c) << 16); e.addr = (t + c->x) & 0xFFFFFF; } break;
    case AM_ind:  t = dpaddr(c, fetch8(c), 0); e.addr = (c->db << 16) | rd16(c, t, true); break;
    case AM_indx: t = dpaddr(c, fetch8(c), c->x); e.addr = (c->db << 16) | rd16(c, t, true); break;
    case AM_indy: t = dpaddr(c, fetch8(c), 0); t = (c->db << 16) | rd16(c, t, true);
                  e.addr = (t + c->y) & 0xFFFFFF; break;
    case AM_ldp:  t = dpaddr(c, fetch8(c), 0);
                  e.addr = rd16(c, t, true) | (rd(c, next(next(t, true), true)) << 16); break;
    case AM_ldpy: t = dpaddr(c, fetch8(c), 0);
                  t = rd16(c, t, true) | (rd(c, next(next(t, true), true)) << 16);
                  e.addr = (t + c->y) & 0xFFFFFF; break;
    case AM_sr:   e.addr = (uint16_t)(c->s + fetch8(c)); e.wrap = true; break;
    case AM_sry:  t = (uint16_t)(c->s + fetch8(c)); t = (c->db << 16) | rd16(c, t, true);
                  e.addr = (t + c->y) & 0xFFFFFF; break;
    default: break;
    }
    return e;
}

static inline uint16_t load(Cpu *c, EA e, bool is8) {
    return is8 ? rd(c, e.addr) : rd16(c, e.addr, e.wrap);
}
static inline void store(Cpu *c, EA e, uint16_t v, bool is8) {
    if (is8) wr(c, e.addr, v & 0xFF); else wr16(c, e.addr, v, e.wrap);
}

/* ------------------------------------------------------------------ ALU */
static inline void adc(Cpu *c, uint16_t v, bool is8) {
    uint32_t a = is8 ? (c->a & 0xFF) : c->a, r;
    uint32_t sign = is8 ? 0x80 : 0x8000, mask = is8 ? 0xFF : 0xFFFF;
    unsigned carry = c->p & FLAG_C;
    if (!(c->p & FLAG_D)) {
        r = a + v + carry;
        setflag(c, FLAG_V, (~(a ^ v) & (a ^ r) & sign) != 0);
        setflag(c, FLAG_C, r > mask);
    } else {
        int digits = is8 ? 2 : 4;
        r = 0;
        for (int i = 0; i < digits; i++) {
            unsigned sh = 4 * i;
            unsigned t = ((a >> sh) & 0xF) + ((v >> sh) & 0xF) + carry;
            if (i == digits - 1) {
                uint32_t rr = r | ((t & 0x1F) << sh);
                setflag(c, FLAG_V, (~(a ^ v) & (a ^ rr) & sign) != 0);
            }
            if (t > 9) t += 6;
            carry = t > 0xF;
            r |= (uint32_t)(t & 0xF) << sh;
        }
        setflag(c, FLAG_C, carry);
    }
    set_a(c, r & mask, is8);
    nz(c, r & mask, is8);
}

static inline void sbc(Cpu *c, uint16_t v, bool is8) {
    uint32_t a = is8 ? (c->a & 0xFF) : c->a, r;
    uint32_t sign = is8 ? 0x80 : 0x8000, mask = is8 ? 0xFF : 0xFFFF;
    uint32_t nv = (~v) & mask;
    unsigned carry = c->p & FLAG_C;
    if (!(c->p & FLAG_D)) {
        r = a + nv + carry;
        setflag(c, FLAG_V, (~(a ^ nv) & (a ^ r) & sign) != 0);
        setflag(c, FLAG_C, r > mask);
    } else {
        int digits = is8 ? 2 : 4;
        r = 0;
        for (int i = 0; i < digits; i++) {
            unsigned sh = 4 * i;
            int t = ((a >> sh) & 0xF) + ((nv >> sh) & 0xF) + carry;
            if (i == digits - 1) {
                uint32_t rr = r | ((uint32_t)(t & 0x1F) << sh);
                setflag(c, FLAG_V, (~(a ^ nv) & (a ^ rr) & sign) != 0);
            }
            if (t <= 0xF) t -= 6;
            carry = t > 0xF;
            r |= (uint32_t)(t & 0xF) << sh;
        }
        setflag(c, FLAG_C, carry);
    }
    set_a(c, r & mask, is8);
    nz(c, r & mask, is8);
}

static inline void cmp(Cpu *c, uint16_t reg, uint16_t v, bool is8) {
    uint32_t mask = is8 ? 0xFF : 0xFFFF;
    uint32_t r = (reg & mask) - (v & mask);
    setflag(c, FLAG_C, (reg & mask) >= (v & mask));
    nz(c, r & mask, is8);
}

static inline uint16_t shift_op(Cpu *c, int op, uint16_t v, bool is8) {
    uint32_t sign = is8 ? 0x80 : 0x8000, mask = is8 ? 0xFF : 0xFFFF;
    uint32_t r = v & mask;
    bool cin = c->p & FLAG_C;
    switch (op) {
    case OP_ASL: setflag(c, FLAG_C, r & sign); r = (r << 1) & mask; break;
    case OP_LSR: setflag(c, FLAG_C, r & 1); r >>= 1; break;
    case OP_ROL: setflag(c, FLAG_C, r & sign); r = ((r << 1) | cin) & mask; break;
    case OP_ROR: setflag(c, FLAG_C, r & 1); r = (r >> 1) | (cin ? sign : 0); break;
    case OP_INC: r = (r + 1) & mask; break;
    case OP_DEC: r = (r - 1) & mask; break;
    }
    nz(c, r, is8);
    return r;
}

/* Static per-instruction cost model, shared by the interpreter and recompiled
 * code so both advance time identically (not cycle accurate). */
static inline int insn_len(int mode, int m8, int x8) {
    switch (mode) {
    case AM_imp: return 1;
    case AM_immM: return m8 ? 2 : 3;
    case AM_immX: return x8 ? 2 : 3;
    case AM_abs: case AM_absx: case AM_absy: case AM_rel16: case AM_absind:
    case AM_absindx: case AM_absindl: case AM_blk: return 3;
    case AM_long: case AM_longx: return 4;
    default: return 2;
    }
}
static inline int insn_cost(int op, int mode, int m8, int x8) {
    int n = m8 ? 1 : 2, nx = x8 ? 1 : 2, d = 0;
    switch (op) {
    case OP_LDA: case OP_ORA: case OP_AND: case OP_EOR: case OP_ADC: case OP_SBC:
    case OP_CMP: case OP_BIT: case OP_STA: case OP_STZ: d = n; break;
    case OP_LDX: case OP_LDY: case OP_CPX: case OP_CPY: case OP_STX: case OP_STY: d = nx; break;
    case OP_ASL: case OP_LSR: case OP_ROL: case OP_ROR: case OP_INC: case OP_DEC:
        d = mode == AM_imp ? 0 : 2 * n + 1; break;
    case OP_TSB: case OP_TRB: d = 2 * n + 1; break;
    case OP_PHA: case OP_PLA: d = n; break;
    case OP_PHX: case OP_PHY: case OP_PLX: case OP_PLY: d = nx; break;
    case OP_PHP: case OP_PLP: case OP_PHB: case OP_PLB: case OP_PHK: d = 1; break;
    case OP_PHD: case OP_PLD: case OP_PEA: case OP_PER: case OP_JSR: case OP_RTS: d = 2; break;
    case OP_PEI: d = 2; break;
    case OP_JSL: case OP_RTL: d = 3; break;
    case OP_RTI: d = 4; break;
    case OP_BRK: case OP_COP: d = 6; break;
    default: break;
    }
    if (mode == AM_imm8 || mode == AM_immM || mode == AM_immX || mode == AM_imp ||
        mode == AM_rel || mode == AM_rel16 || mode == AM_sig || mode == AM_blk) {
        if (op == OP_PER) { /* keeps its pushes */ }
        else if (mode == AM_imp || mode == AM_immM || mode == AM_immX || mode == AM_imm8) {
            if (!(op == OP_PHA || op == OP_PLA || op == OP_PHX || op == OP_PHY || op == OP_PLX ||
                  op == OP_PLY || op == OP_PHP || op == OP_PLP || op == OP_PHB || op == OP_PLB ||
                  op == OP_PHK || op == OP_PHD || op == OP_PLD || op == OP_RTS || op == OP_RTL ||
                  op == OP_RTI)) d = 0;
        } else d = 0;
    }
    if (mode == AM_ind || mode == AM_indx || mode == AM_indy || mode == AM_sry) d += 2;
    if (mode == AM_ldp || mode == AM_ldpy) d += 3;
    if (mode == AM_absind || mode == AM_absindx) d += 2;
    if (mode == AM_absindl) d += 3;
    int cy = insn_len(mode, m8, x8) + d;
    return cy < 2 ? 2 : cy;
}


/* MVN/MVP: whole block move. Returns extra cost (2 per byte). */
static inline int block_move(Cpu *c, int op, uint8_t dst, uint8_t src) {
    bool ix8 = x8(c);
    int extra = 0;
    c->db = dst;
    for (;;) {
        uint8_t b = rd(c, ((uint32_t)src << 16) | c->x);
        wr(c, ((uint32_t)dst << 16) | c->y, b);
        int d = (op == OP_MVN) ? 1 : -1;
        c->x = ix8 ? (uint8_t)(c->x + d) : (uint16_t)(c->x + d);
        c->y = ix8 ? (uint8_t)(c->y + d) : (uint16_t)(c->y + d);
        extra += 2;
        if (c->a-- == 0) break;
    }
    return extra;
}
