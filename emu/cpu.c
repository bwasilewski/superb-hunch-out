/* WDC 65C816 core. Instruction-accurate (not cycle-accurate): bus accesses
 * are counted as a rough cycle estimate. */
#include "cpu.h"
#include "optable.h"

typedef struct { uint32_t addr; bool wrap; bool imm; } EA;

static unsigned acc;   /* bus accesses during current instruction */
static bool nowrap;    /* 65816-native stack instructions don't wrap in page 1 */

static inline uint8_t rd(Cpu *c, uint32_t a) { acc++; return c->read(c->ctx, a & 0xFFFFFF); }
static inline void wr(Cpu *c, uint32_t a, uint8_t v) { acc++; c->write(c->ctx, a & 0xFFFFFF, v); }
static inline bool m8(const Cpu *c) { return c->e || (c->p & FLAG_M); }
static inline bool x8(const Cpu *c) { return c->e || (c->p & FLAG_X); }

/* address of byte following 'a'; wrap keeps the bank (direct page / stack ops) */
static inline uint32_t next(uint32_t a, bool wrap) {
    return wrap ? ((a & 0xFF0000) | ((a + 1) & 0xFFFF)) : ((a + 1) & 0xFFFFFF);
}
static uint16_t rd16(Cpu *c, uint32_t a, bool wrap) {
    uint8_t lo = rd(c, a);
    return lo | (rd(c, next(a, wrap)) << 8);
}
static void wr16(Cpu *c, uint32_t a, uint16_t v, bool wrap) {
    wr(c, a, v & 0xFF);
    wr(c, next(a, wrap), v >> 8);
}

static inline uint8_t fetch8(Cpu *c) { return rd(c, (c->pb << 16) | c->pc++); }
static inline uint16_t fetch16(Cpu *c) { uint8_t lo = fetch8(c); return lo | (fetch8(c) << 8); }

static void push8(Cpu *c, uint8_t v) {
    wr(c, c->s, v);
    c->s = (c->e && !nowrap) ? (0x100 | ((c->s - 1) & 0xFF)) : (uint16_t)(c->s - 1);
}
static uint8_t pull8(Cpu *c) {
    c->s = (c->e && !nowrap) ? (0x100 | ((c->s + 1) & 0xFF)) : (uint16_t)(c->s + 1);
    return rd(c, c->s);
}
static void push16(Cpu *c, uint16_t v) { push8(c, v >> 8); push8(c, v & 0xFF); }
static uint16_t pull16(Cpu *c) { uint8_t lo = pull8(c); return lo | (pull8(c) << 8); }

static void set_p(Cpu *c, uint8_t v) {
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
static uint32_t dpaddr(Cpu *c, uint8_t off, uint16_t idx) {
    if (c->e && (c->d & 0xFF) == 0) return (c->d & 0xFF00) | ((off + idx) & 0xFF);
    return (uint16_t)(c->d + off + idx);
}

static EA get_ea(Cpu *c, int mode) {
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
static void adc(Cpu *c, uint16_t v, bool is8) {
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

static void sbc(Cpu *c, uint16_t v, bool is8) {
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

static void cmp(Cpu *c, uint16_t reg, uint16_t v, bool is8) {
    uint32_t mask = is8 ? 0xFF : 0xFFFF;
    uint32_t r = (reg & mask) - (v & mask);
    setflag(c, FLAG_C, (reg & mask) >= (v & mask));
    nz(c, r & mask, is8);
}

static uint16_t shift_op(Cpu *c, int op, uint16_t v, bool is8) {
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

/* ------------------------------------------------------------ interrupts */
static void interrupt(Cpu *c, uint16_t vec_native, uint16_t vec_emu, bool brk) {
    if (!c->e) {
        push8(c, c->pb);
        push16(c, c->pc);
        push8(c, c->p);
    } else {
        push16(c, c->pc);
        push8(c, brk ? (c->p | 0x10) : (c->p & ~0x10));
    }
    c->p |= FLAG_I;
    c->p &= ~FLAG_D;
    c->pb = 0;
    uint16_t v = c->e ? vec_emu : vec_native;
    c->pc = rd16(c, v, true);
}

void cpu_reset(Cpu *c) {
    c->a = c->x = c->y = 0;
    c->d = 0; c->db = 0; c->pb = 0;
    c->s = 0x01FF;
    c->e = true;
    c->p = FLAG_M | FLAG_X | FLAG_I;
    c->stopped = c->waiting = false;
    c->cycles = 0;
    acc = 0;
    c->pc = rd16(c, 0xFFFC, true);
}

void cpu_nmi(Cpu *c) {
    if (c->stopped) return;
    c->waiting = false;
    acc = 0;
    interrupt(c, 0xFFEA, 0xFFFA, false);
    c->cycles += 8;
}

void cpu_irq(Cpu *c) {
    if (c->stopped) return;
    if (c->p & FLAG_I) return;      /* masked; WAI would still wake but we keep it simple */
    c->waiting = false;
    acc = 0;
    interrupt(c, 0xFFEE, 0xFFFE, false);
    c->cycles += 8;
}

/* ------------------------------------------------------------------ step */
static bool branch_taken(Cpu *c, int op) {
    switch (op) {
    case OP_BPL: return !(c->p & FLAG_N);
    case OP_BMI: return c->p & FLAG_N;
    case OP_BVC: return !(c->p & FLAG_V);
    case OP_BVS: return c->p & FLAG_V;
    case OP_BCC: return !(c->p & FLAG_C);
    case OP_BCS: return c->p & FLAG_C;
    case OP_BNE: return !(c->p & FLAG_Z);
    case OP_BEQ: return c->p & FLAG_Z;
    default: return true;   /* BRA */
    }
}

int cpu_step(Cpu *c) {
    if (c->stopped || c->waiting) { c->cycles += 2; return 2; }
    acc = 0;
    nowrap = false;
    if (c->e) c->s = 0x100 | (c->s & 0xFF);     /* S high byte is hardwired in emulation mode */
    uint32_t pc24 = (c->pb << 16) | c->pc;
    uint8_t opc = rd(c, pc24);
    if (c->on_insn) { acc = 0; c->on_insn(c, pc24, opc); acc = 1; }
    c->pc++;
    int op = optable[opc].op, mode = optable[opc].mode;
    switch (op) {
    case OP_PHD: case OP_PLD: case OP_PLB: case OP_JSL: case OP_RTL:
    case OP_PEA: case OP_PEI: case OP_PER: nowrap = true; break;
    default: break;
    }
    bool am8 = m8(c), ix8 = x8(c);
    EA ea;
    uint16_t v;

    switch (op) {
    /* ---- accumulator-size loads/ALU ---- */
    case OP_LDA: ea = get_ea(c, mode); v = load(c, ea, am8); set_a(c, v, am8); nz(c, v, am8); break;
    case OP_ORA: ea = get_ea(c, mode); v = load(c, ea, am8); set_a(c, c->a | v, am8); nz(c, c->a, am8); break;
    case OP_AND: ea = get_ea(c, mode); v = load(c, ea, am8); set_a(c, c->a & v, am8); nz(c, c->a, am8); break;
    case OP_EOR: ea = get_ea(c, mode); v = load(c, ea, am8); set_a(c, c->a ^ v, am8); nz(c, c->a, am8); break;
    case OP_ADC: ea = get_ea(c, mode); adc(c, load(c, ea, am8), am8); break;
    case OP_SBC: ea = get_ea(c, mode); sbc(c, load(c, ea, am8), am8); break;
    case OP_CMP: ea = get_ea(c, mode); cmp(c, c->a, load(c, ea, am8), am8); break;
    case OP_STA: ea = get_ea(c, mode); store(c, ea, c->a, am8); break;
    case OP_STZ: ea = get_ea(c, mode); store(c, ea, 0, am8); break;
    case OP_BIT:
        ea = get_ea(c, mode); v = load(c, ea, am8);
        setflag(c, FLAG_Z, ((c->a & v) & (am8 ? 0xFF : 0xFFFF)) == 0);
        if (mode != AM_immM) {
            setflag(c, FLAG_N, v & (am8 ? 0x80 : 0x8000));
            setflag(c, FLAG_V, v & (am8 ? 0x40 : 0x4000));
        }
        break;
    /* ---- index-size ---- */
    case OP_LDX: ea = get_ea(c, mode); v = load(c, ea, ix8); c->x = v; nz(c, v, ix8); break;
    case OP_LDY: ea = get_ea(c, mode); v = load(c, ea, ix8); c->y = v; nz(c, v, ix8); break;
    case OP_STX: ea = get_ea(c, mode); store(c, ea, c->x, ix8); break;
    case OP_STY: ea = get_ea(c, mode); store(c, ea, c->y, ix8); break;
    case OP_CPX: ea = get_ea(c, mode); cmp(c, c->x, load(c, ea, ix8), ix8); break;
    case OP_CPY: ea = get_ea(c, mode); cmp(c, c->y, load(c, ea, ix8), ix8); break;
    /* ---- read-modify-write ---- */
    case OP_ASL: case OP_LSR: case OP_ROL: case OP_ROR: case OP_INC: case OP_DEC:
        if (mode == AM_imp) {
            set_a(c, shift_op(c, op, c->a, am8), am8);
        } else {
            ea = get_ea(c, mode); v = load(c, ea, am8);
            acc++;                                   /* internal cycle */
            store(c, ea, shift_op(c, op, v, am8), am8);
        }
        break;
    case OP_TSB: case OP_TRB:
        ea = get_ea(c, mode); v = load(c, ea, am8);
        setflag(c, FLAG_Z, ((c->a & v) & (am8 ? 0xFF : 0xFFFF)) == 0);
        store(c, ea, op == OP_TSB ? (v | c->a) : (v & ~c->a), am8);
        break;
    case OP_INX: c->x = ix8 ? (uint8_t)(c->x + 1) : (uint16_t)(c->x + 1); nz(c, c->x, ix8); break;
    case OP_INY: c->y = ix8 ? (uint8_t)(c->y + 1) : (uint16_t)(c->y + 1); nz(c, c->y, ix8); break;
    case OP_DEX: c->x = ix8 ? (uint8_t)(c->x - 1) : (uint16_t)(c->x - 1); nz(c, c->x, ix8); break;
    case OP_DEY: c->y = ix8 ? (uint8_t)(c->y - 1) : (uint16_t)(c->y - 1); nz(c, c->y, ix8); break;
    /* ---- transfers ---- */
    case OP_TAX: c->x = ix8 ? (c->a & 0xFF) : c->a; nz(c, c->x, ix8); break;
    case OP_TAY: c->y = ix8 ? (c->a & 0xFF) : c->a; nz(c, c->y, ix8); break;
    case OP_TXA: set_a(c, c->x, am8); nz(c, c->x, am8); break;
    case OP_TYA: set_a(c, c->y, am8); nz(c, c->y, am8); break;
    case OP_TXY: c->y = c->x; nz(c, c->y, ix8); break;
    case OP_TYX: c->x = c->y; nz(c, c->x, ix8); break;
    case OP_TSX: c->x = ix8 ? (c->s & 0xFF) : c->s; nz(c, c->x, ix8); break;
    case OP_TXS: c->s = c->e ? (0x100 | (c->x & 0xFF)) : c->x; break;
    case OP_TCS: c->s = c->e ? (0x100 | (c->a & 0xFF)) : c->a; break;
    case OP_TSC: c->a = c->s; nz(c, c->a, false); break;
    case OP_TCD: c->d = c->a; nz(c, c->d, false); break;
    case OP_TDC: c->a = c->d; nz(c, c->a, false); break;
    case OP_XBA: c->a = (c->a >> 8) | (c->a << 8); nz(c, c->a, true); break;
    case OP_XCE: {
        bool oc = c->p & FLAG_C;
        setflag(c, FLAG_C, c->e);
        c->e = oc;
        if (c->e) { c->p |= 0x30; c->x &= 0xFF; c->y &= 0xFF; c->s = 0x100 | (c->s & 0xFF); }
    } break;
    /* ---- flags ---- */
    case OP_CLC: c->p &= ~FLAG_C; break;
    case OP_SEC: c->p |= FLAG_C; break;
    case OP_CLI: c->p &= ~FLAG_I; break;
    case OP_SEI: c->p |= FLAG_I; break;
    case OP_CLD: c->p &= ~FLAG_D; break;
    case OP_SED: c->p |= FLAG_D; break;
    case OP_CLV: c->p &= ~FLAG_V; break;
    case OP_REP: v = fetch8(c); set_p(c, c->p & ~v); break;
    case OP_SEP: v = fetch8(c); set_p(c, c->p | v); break;
    /* ---- stack ---- */
    case OP_PHA: if (am8) push8(c, c->a); else push16(c, c->a); break;
    case OP_PHX: if (ix8) push8(c, c->x); else push16(c, c->x); break;
    case OP_PHY: if (ix8) push8(c, c->y); else push16(c, c->y); break;
    case OP_PLA: if (am8) { v = pull8(c); set_a(c, v, true); nz(c, v, true); }
                 else { c->a = pull16(c); nz(c, c->a, false); } break;
    case OP_PLX: if (ix8) { c->x = pull8(c); nz(c, c->x, true); }
                 else { c->x = pull16(c); nz(c, c->x, false); } break;
    case OP_PLY: if (ix8) { c->y = pull8(c); nz(c, c->y, true); }
                 else { c->y = pull16(c); nz(c, c->y, false); } break;
    case OP_PHP: push8(c, c->p); break;
    case OP_PLP: set_p(c, pull8(c)); break;
    case OP_PHB: push8(c, c->db); break;
    case OP_PLB: c->db = pull8(c); nz(c, c->db, true); break;
    case OP_PHD: push16(c, c->d); break;
    case OP_PLD: c->d = pull16(c); nz(c, c->d, false); break;
    case OP_PHK: push8(c, c->pb); break;
    case OP_PEA: push16(c, fetch16(c)); break;
    case OP_PEI: { uint32_t t = dpaddr(c, fetch8(c), 0); push16(c, rd16(c, t, true)); } break;
    case OP_PER: { uint16_t off = fetch16(c); push16(c, (uint16_t)(c->pc + off)); } break;
    /* ---- branches / jumps ---- */
    case OP_BPL: case OP_BMI: case OP_BVC: case OP_BVS:
    case OP_BCC: case OP_BCS: case OP_BNE: case OP_BEQ: case OP_BRA: {
        int8_t off = (int8_t)fetch8(c);
        if (branch_taken(c, op)) { c->pc = (uint16_t)(c->pc + off); acc++; }
    } break;
    case OP_BRL: { uint16_t off = fetch16(c); c->pc = (uint16_t)(c->pc + off); } break;
    case OP_JMP:
        if (mode == AM_abs) c->pc = fetch16(c);
        else if (mode == AM_absind) { uint16_t p = fetch16(c); c->pc = rd16(c, p, true); }
        else { uint16_t p = (uint16_t)(fetch16(c) + c->x);
               c->pc = rd16(c, (c->pb << 16) | p, true); }
        break;
    case OP_JML:
        if (mode == AM_long) { uint16_t lo = fetch16(c); c->pb = fetch8(c); c->pc = lo; }
        else { uint16_t p = fetch16(c); uint16_t lo = rd16(c, p, true);
               c->pb = rd(c, next(next(p, true), true)); c->pc = lo; }
        break;
    case OP_JSR:
        if (mode == AM_abs) { uint16_t t = fetch16(c); push16(c, c->pc - 1); c->pc = t; }
        else { uint16_t p = (uint16_t)(fetch16(c) + c->x); push16(c, c->pc - 1);
               c->pc = rd16(c, (c->pb << 16) | p, true); }
        break;
    case OP_JSL: {
        uint16_t lo = fetch16(c); uint8_t bk = fetch8(c);
        push8(c, c->pb); push16(c, c->pc - 1);
        c->pb = bk; c->pc = lo;
    } break;
    case OP_RTS: c->pc = pull16(c) + 1; break;
    case OP_RTL: c->pc = pull16(c) + 1; c->pb = pull8(c); break;
    case OP_RTI:
        set_p(c, pull8(c));
        c->pc = pull16(c);
        if (!c->e) c->pb = pull8(c);
        break;
    case OP_BRK: fetch8(c); interrupt(c, 0xFFE6, 0xFFFE, true); break;
    case OP_COP: fetch8(c); interrupt(c, 0xFFE4, 0xFFF4, true); break;
    case OP_MVN: case OP_MVP: {
        uint8_t dst = fetch8(c), src = fetch8(c);
        c->db = dst;
        for (;;) {
            uint8_t b = rd(c, (src << 16) | c->x);
            wr(c, (dst << 16) | c->y, b);
            int d = (op == OP_MVN) ? 1 : -1;
            c->x = ix8 ? (uint8_t)(c->x + d) : (uint16_t)(c->x + d);
            c->y = ix8 ? (uint8_t)(c->y + d) : (uint16_t)(c->y + d);
            acc += 2;
            if (c->a-- == 0) break;
        }
    } break;
    case OP_WAI: c->waiting = true; break;
    case OP_STP: c->stopped = true; break;
    case OP_WDM: fetch8(c); break;
    case OP_NOP: break;
    default: break;
    }
    if (c->e) c->s = 0x100 | (c->s & 0xFF);
    int cy = acc < 2 ? 2 : (int)acc;
    c->cycles += cy;
    return cy;
}
