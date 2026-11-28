/* Helper API for recompiled 65816 blocks (see tools/recomp.py).
 *
 * Every block is `uint32_t blk_XXXXXX(Cpu *c)`: it executes straight-line code
 * and returns the 24-bit address to continue at, or GUARD_FAIL (before doing
 * anything) if the CPU's M/X/E state differs from what the block was
 * translated for. All semantics come from emu/cpu_ops.h, shared with the
 * interpreter. */
#pragma once
#include "../emu/cpu_ops.h"

typedef uint32_t (*BlockFn)(Cpu *c);
typedef void (*RegFn)(uint32_t addr, BlockFn fn, int ninsn, int nbytes, int cost_pre);
#define PBK ((uint32_t)c->pb << 16)
#define GUARD_FAIL 0xFFFFFFFFu

#define GUARD(expect_mx) do { if (c->e || (c->p & (FLAG_M | FLAG_X)) != (expect_mx)) return GUARD_FAIL; } while (0)
#define CY(op, mode, m, x) insn_cost(OP_##op, AM_##mode, m, x)

/* ---- effective addresses (same rules as the interpreter's get_ea) ---- */
static inline EA ea_dp(Cpu *c, uint8_t o)  { EA e = { dpaddr(c, o, 0), true, false }; return e; }
static inline EA ea_dpx(Cpu *c, uint8_t o) { EA e = { dpaddr(c, o, c->x), true, false }; return e; }
static inline EA ea_dpy(Cpu *c, uint8_t o) { EA e = { dpaddr(c, o, c->y), true, false }; return e; }
static inline EA ea_abs(Cpu *c, uint16_t v)  { EA e = { ((uint32_t)c->db << 16) | v, false, false }; return e; }
static inline EA ea_absx(Cpu *c, uint16_t v) { EA e = { ((((uint32_t)c->db << 16) | v) + c->x) & 0xFFFFFF, false, false }; return e; }
static inline EA ea_absy(Cpu *c, uint16_t v) { EA e = { ((((uint32_t)c->db << 16) | v) + c->y) & 0xFFFFFF, false, false }; return e; }
static inline EA ea_long(uint32_t v)         { EA e = { v, false, false }; return e; }
static inline EA ea_longx(Cpu *c, uint32_t v) { EA e = { (v + c->x) & 0xFFFFFF, false, false }; return e; }
static inline EA ea_ind(Cpu *c, uint8_t o) {
    uint32_t t = dpaddr(c, o, 0);
    EA e = { ((uint32_t)c->db << 16) | rd16(c, t, true), false, false }; return e;
}
static inline EA ea_indx(Cpu *c, uint8_t o) {
    uint32_t t = dpaddr(c, o, c->x);
    EA e = { ((uint32_t)c->db << 16) | rd16(c, t, true), false, false }; return e;
}
static inline EA ea_indy(Cpu *c, uint8_t o) {
    uint32_t t = dpaddr(c, o, 0);
    t = ((uint32_t)c->db << 16) | rd16(c, t, true);
    EA e = { (t + c->y) & 0xFFFFFF, false, false }; return e;
}
static inline uint32_t ptr24(Cpu *c, uint32_t t) {
    return rd16(c, t, true) | ((uint32_t)rd(c, next(next(t, true), true)) << 16);
}
static inline EA ea_ldp(Cpu *c, uint8_t o)  { EA e = { ptr24(c, dpaddr(c, o, 0)), false, false }; return e; }
static inline EA ea_ldpy(Cpu *c, uint8_t o) { EA e = { (ptr24(c, dpaddr(c, o, 0)) + c->y) & 0xFFFFFF, false, false }; return e; }
static inline EA ea_sr(Cpu *c, uint8_t o)   { EA e = { (uint16_t)(c->s + o), true, false }; return e; }
static inline EA ea_sry(Cpu *c, uint8_t o) {
    uint32_t t = (uint16_t)(c->s + o);
    t = ((uint32_t)c->db << 16) | rd16(c, t, true);
    EA e = { (t + c->y) & 0xFFFFFF, false, false }; return e;
}

/* ---- memory ---- */
static inline uint16_t ld(Cpu *c, EA e, bool is8) { return load(c, e, is8); }
static inline void st(Cpu *c, EA e, uint16_t v, bool is8) { store(c, e, v, is8); }

/* ---- ALU / loads on an already-fetched value ---- */
static inline void op_lda(Cpu *c, uint16_t v, bool is8) { set_a(c, v, is8); nz(c, v, is8); }
static inline void op_ora(Cpu *c, uint16_t v, bool is8) { set_a(c, c->a | v, is8); nz(c, c->a, is8); }
static inline void op_and(Cpu *c, uint16_t v, bool is8) { set_a(c, c->a & v, is8); nz(c, c->a, is8); }
static inline void op_eor(Cpu *c, uint16_t v, bool is8) { set_a(c, c->a ^ v, is8); nz(c, c->a, is8); }
static inline void op_adc(Cpu *c, uint16_t v, bool is8) { adc(c, v, is8); }
static inline void op_sbc(Cpu *c, uint16_t v, bool is8) { sbc(c, v, is8); }
static inline void op_cmp(Cpu *c, uint16_t v, bool is8) { cmp(c, c->a, v, is8); }
static inline void op_cpx(Cpu *c, uint16_t v, bool is8) { cmp(c, c->x, v, is8); }
static inline void op_cpy(Cpu *c, uint16_t v, bool is8) { cmp(c, c->y, v, is8); }
static inline void op_ldx(Cpu *c, uint16_t v, bool is8) { c->x = v; nz(c, v, is8); }
static inline void op_ldy(Cpu *c, uint16_t v, bool is8) { c->y = v; nz(c, v, is8); }
static inline void op_bit(Cpu *c, uint16_t v, bool is8) {
    setflag(c, FLAG_Z, ((c->a & v) & (is8 ? 0xFF : 0xFFFF)) == 0);
    setflag(c, FLAG_N, v & (is8 ? 0x80 : 0x8000));
    setflag(c, FLAG_V, v & (is8 ? 0x40 : 0x4000));
}
static inline void op_bit_imm(Cpu *c, uint16_t v, bool is8) {
    setflag(c, FLAG_Z, ((c->a & v) & (is8 ? 0xFF : 0xFFFF)) == 0);
}
static inline void op_rmw(Cpu *c, int op, EA e, bool is8) {
    uint16_t v = load(c, e, is8);
    store(c, e, shift_op(c, op, v, is8), is8);
}
static inline void op_acc(Cpu *c, int op, bool is8) { set_a(c, shift_op(c, op, c->a, is8), is8); }
static inline void op_tsb(Cpu *c, EA e, bool is8) {
    uint16_t v = load(c, e, is8);
    setflag(c, FLAG_Z, ((c->a & v) & (is8 ? 0xFF : 0xFFFF)) == 0);
    store(c, e, v | c->a, is8);
}
static inline void op_trb(Cpu *c, EA e, bool is8) {
    uint16_t v = load(c, e, is8);
    setflag(c, FLAG_Z, ((c->a & v) & (is8 ? 0xFF : 0xFFFF)) == 0);
    store(c, e, v & ~c->a, is8);
}

/* ---- index registers / transfers ---- */
static inline void op_inx(Cpu *c, bool x8_) { c->x = x8_ ? (uint8_t)(c->x + 1) : (uint16_t)(c->x + 1); nz(c, c->x, x8_); }
static inline void op_iny(Cpu *c, bool x8_) { c->y = x8_ ? (uint8_t)(c->y + 1) : (uint16_t)(c->y + 1); nz(c, c->y, x8_); }
static inline void op_dex(Cpu *c, bool x8_) { c->x = x8_ ? (uint8_t)(c->x - 1) : (uint16_t)(c->x - 1); nz(c, c->x, x8_); }
static inline void op_dey(Cpu *c, bool x8_) { c->y = x8_ ? (uint8_t)(c->y - 1) : (uint16_t)(c->y - 1); nz(c, c->y, x8_); }
static inline void op_tax(Cpu *c, bool x8_) { c->x = x8_ ? (c->a & 0xFF) : c->a; nz(c, c->x, x8_); }
static inline void op_tay(Cpu *c, bool x8_) { c->y = x8_ ? (c->a & 0xFF) : c->a; nz(c, c->y, x8_); }
static inline void op_txa(Cpu *c, bool m8_) { set_a(c, c->x, m8_); nz(c, c->x, m8_); }
static inline void op_tya(Cpu *c, bool m8_) { set_a(c, c->y, m8_); nz(c, c->y, m8_); }
static inline void op_txy(Cpu *c, bool x8_) { c->y = c->x; nz(c, c->y, x8_); }
static inline void op_tyx(Cpu *c, bool x8_) { c->x = c->y; nz(c, c->x, x8_); }
static inline void op_tsx(Cpu *c, bool x8_) { c->x = x8_ ? (c->s & 0xFF) : c->s; nz(c, c->x, x8_); }
static inline void op_txs(Cpu *c) { c->s = c->x; }
static inline void op_tcs(Cpu *c) { c->s = c->a; }
static inline void op_tsc(Cpu *c) { c->a = c->s; nz(c, c->a, false); }
static inline void op_tcd(Cpu *c) { c->d = c->a; nz(c, c->d, false); }
static inline void op_tdc(Cpu *c) { c->a = c->d; nz(c, c->a, false); }
static inline void op_xba(Cpu *c) { c->a = (c->a >> 8) | (c->a << 8); nz(c, c->a, true); }
static inline void op_xce(Cpu *c) {
    bool oc = c->p & FLAG_C;
    setflag(c, FLAG_C, c->e);
    c->e = oc;
    if (c->e) { c->p |= 0x30; c->x &= 0xFF; c->y &= 0xFF; c->s = 0x100 | (c->s & 0xFF); }
}

/* ---- stack ---- */
static inline void op_pha(Cpu *c, bool m8_) { if (m8_) push8(c, c->a); else push16(c, c->a); }
static inline void op_phx(Cpu *c, bool x8_) { if (x8_) push8(c, c->x); else push16(c, c->x); }
static inline void op_phy(Cpu *c, bool x8_) { if (x8_) push8(c, c->y); else push16(c, c->y); }
static inline void op_pla(Cpu *c, bool m8_) {
    if (m8_) { uint16_t v = pull8(c); set_a(c, v, true); nz(c, v, true); }
    else { c->a = pull16(c); nz(c, c->a, false); }
}
static inline void op_plx(Cpu *c, bool x8_) {
    if (x8_) { c->x = pull8(c); nz(c, c->x, true); } else { c->x = pull16(c); nz(c, c->x, false); }
}
static inline void op_ply(Cpu *c, bool x8_) {
    if (x8_) { c->y = pull8(c); nz(c, c->y, true); } else { c->y = pull16(c); nz(c, c->y, false); }
}
static inline void op_plb(Cpu *c) { c->db = pull8(c); nz(c, c->db, true); }
static inline void op_pld(Cpu *c) { c->d = pull16(c); nz(c, c->d, false); }
static inline void op_pei(Cpu *c, uint8_t o) { uint32_t t = dpaddr(c, o, 0); push16(c, rd16(c, t, true)); }

/* ---- block-ending control flow (return the next 24-bit address) ---- */
static inline uint32_t op_rts(Cpu *c) { uint16_t p = pull16(c); return ((uint32_t)c->pb << 16) | (uint16_t)(p + 1); }
static inline uint32_t op_rtl(Cpu *c) { uint16_t p = pull16(c); uint8_t b = pull8(c); return ((uint32_t)b << 16) | (uint16_t)(p + 1); }
static inline uint32_t op_rti(Cpu *c) {
    set_p(c, pull8(c));
    uint16_t p = pull16(c);
    uint8_t b = c->e ? c->pb : pull8(c);
    return ((uint32_t)b << 16) | p;
}
static inline uint32_t op_jmp_ind(Cpu *c, uint16_t ptr) { return ((uint32_t)c->pb << 16) | rd16(c, ptr, true); }
static inline uint32_t op_jmp_indx(Cpu *c, uint16_t ptr) {
    uint16_t p = (uint16_t)(ptr + c->x);
    return ((uint32_t)c->pb << 16) | rd16(c, ((uint32_t)c->pb << 16) | p, true);
}
static inline uint32_t op_jml_ind(Cpu *c, uint16_t ptr) {
    uint16_t lo = rd16(c, ptr, true);
    uint8_t b = rd(c, next(next(ptr, true), true));
    return ((uint32_t)b << 16) | lo;
}
static inline uint32_t op_brk(Cpu *c, uint16_t next_lo, int cop) {
    c->pc = next_lo;
    cpu_software_int(c, cop);
    return ((uint32_t)c->pb << 16) | c->pc;
}
