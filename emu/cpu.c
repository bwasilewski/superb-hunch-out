#include "cpu_ops.h"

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
    c->pc = rd16(c, 0xFFFC, true);
}

void cpu_software_int(Cpu *c, int cop) {
    if (cop) interrupt(c, 0xFFE4, 0xFFF4, true);
    else interrupt(c, 0xFFE6, 0xFFFE, true);
}

void cpu_nmi(Cpu *c) {
    if (c->stopped) return;
    c->waiting = false;
    interrupt(c, 0xFFEA, 0xFFFA, false);
    c->cycles += 8;
}

void cpu_irq(Cpu *c) {
    if (c->stopped) return;
    if (c->p & FLAG_I) return;      /* masked; WAI would still wake but we keep it simple */
    c->waiting = false;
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
    nowrap = false;
    if (c->e) c->s = 0x100 | (c->s & 0xFF);     /* S high byte is hardwired in emulation mode */
    uint32_t pc24 = (c->pb << 16) | c->pc;
    uint8_t opc = rd(c, pc24);
    if (c->on_insn) c->on_insn(c, pc24, opc);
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
    int extra = 0;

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
        if (branch_taken(c, op)) { c->pc = (uint16_t)(c->pc + off); extra++; }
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
        extra += block_move(c, op, dst, src);
    } break;
    case OP_WAI: c->waiting = true; break;
    case OP_STP: c->stopped = true; break;
    case OP_WDM: fetch8(c); break;
    case OP_NOP: break;
    default: break;
    }
    if (c->e) c->s = 0x100 | (c->s & 0xFF);
    int cy = insn_cost(op, mode, am8, ix8) + extra;
    c->cycles += cy;
    return cy;
}
