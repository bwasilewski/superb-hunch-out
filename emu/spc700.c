#include "spc700.h"

static const uint8_t cyc[256] = {
    2,8,4,5,3,4,3,6,2,6,5,4,5,4,6,8,   2,8,4,5,4,5,5,6,5,5,6,5,2,2,4,6,
    2,8,4,5,3,4,3,6,2,6,5,4,5,4,5,4,   2,8,4,5,4,5,5,6,5,5,6,5,2,2,3,8,
    2,8,4,5,3,4,3,6,2,6,4,4,5,4,6,6,   2,8,4,5,4,5,5,6,5,5,4,5,2,2,4,3,
    2,8,4,5,3,4,3,6,2,6,4,4,5,4,5,5,   2,8,4,5,4,5,5,6,5,5,5,5,2,2,3,6,
    2,8,4,5,3,4,3,6,2,6,5,4,5,2,4,5,   2,8,4,5,4,5,5,6,5,5,5,5,2,2,12,5,
    3,8,4,5,3,4,3,6,2,6,4,4,5,2,4,4,   2,8,4,5,4,5,5,6,5,5,5,5,2,2,3,4,
    3,8,4,5,4,5,4,7,2,5,6,4,5,2,4,9,   2,8,4,5,5,6,6,7,4,5,5,5,2,2,6,3,
    2,8,4,5,3,4,3,6,2,4,5,3,4,3,4,7,   2,8,4,5,4,5,5,6,3,4,5,4,2,2,4,7,
};

#define RD(a) s->read(s->ctx, (uint16_t)(a))
#define WR(a, v) s->write(s->ctx, (uint16_t)(a), (uint8_t)(v))

static inline uint8_t fetch(Spc *s) { return RD(s->pc++); }
static inline uint16_t fetch16(Spc *s) { uint8_t lo = fetch(s); return lo | (fetch(s) << 8); }
static inline uint16_t dpa(const Spc *s, uint8_t o) { return (s->psw & SPC_P ? 0x100 : 0) | o; }
static inline void push(Spc *s, uint8_t v) { WR(0x100 + s->sp, v); s->sp--; }
static inline uint8_t pop(Spc *s) { s->sp++; return RD(0x100 + s->sp); }
static inline void setf(Spc *s, uint8_t f, bool on) { s->psw = on ? (s->psw | f) : (s->psw & ~f); }
static inline void nz(Spc *s, uint8_t v) { setf(s, SPC_N, v & 0x80); setf(s, SPC_Z, !v); }
static inline uint16_t rd16dp(Spc *s, uint8_t o) { uint8_t lo = RD(dpa(s, o)); return lo | (RD(dpa(s, (uint8_t)(o + 1))) << 8); }

/* 8-bit ALU families: 0 OR, 1 AND, 2 EOR, 3 CMP, 4 ADC, 5 SBC */
static uint8_t alu(Spc *s, int f, uint8_t a, uint8_t b) {
    unsigned r;
    switch (f) {
    case 0: r = a | b; nz(s, r); return r;
    case 1: r = a & b; nz(s, r); return r;
    case 2: r = a ^ b; nz(s, r); return r;
    case 3: r = a - b; setf(s, SPC_C, a >= b); nz(s, r); return a;
    case 4: {
        unsigned c = s->psw & SPC_C;
        r = a + b + c;
        setf(s, SPC_H, ((a & 15) + (b & 15) + c) > 15);
        setf(s, SPC_V, (~(a ^ b) & (a ^ r) & 0x80) != 0);
        setf(s, SPC_C, r > 0xFF);
        nz(s, r); return r;
    }
    default: {
        int c = s->psw & SPC_C;
        int rr = (int)a - (int)b - (1 - c);
        setf(s, SPC_H, ((int)(a & 15) - (int)(b & 15) - (1 - c)) >= 0);
        setf(s, SPC_V, ((a ^ b) & (a ^ rr) & 0x80) != 0);
        setf(s, SPC_C, rr >= 0);
        nz(s, (uint8_t)rr); return (uint8_t)rr;
    }
    }
}

static uint8_t shift(Spc *s, int op, uint8_t v) {   /* 0 ASL, 1 ROL, 2 LSR, 3 ROR */
    unsigned c = s->psw & SPC_C, r;
    switch (op) {
    case 0: setf(s, SPC_C, v & 0x80); r = (v << 1) & 0xFF; break;
    case 1: setf(s, SPC_C, v & 0x80); r = ((v << 1) | c) & 0xFF; break;
    case 2: setf(s, SPC_C, v & 1); r = v >> 1; break;
    default: setf(s, SPC_C, v & 1); r = (v >> 1) | (c << 7); break;
    }
    nz(s, r);
    return r;
}

static inline bool getbit(Spc *s, uint16_t operand, int *bit, uint16_t *addr) {
    *addr = operand & 0x1FFF; *bit = operand >> 13;
    return (RD(*addr) >> *bit) & 1;
}

int spc_step(Spc *s) {
    if (s->stopped || s->sleeping) { s->cycles += 2; return 2; }
    uint8_t op = fetch(s);
    int cy = cyc[op];
    int f = op >> 5, lo = op & 0x1F;
    uint16_t a16;
    uint8_t v, w;

    if (f <= 5 && (lo == 0x04 || lo == 0x05 || lo == 0x06 || lo == 0x07 || lo == 0x08 ||
                   lo == 0x14 || lo == 0x15 || lo == 0x16 || lo == 0x17)) {
        switch (lo) {
        case 0x04: v = RD(dpa(s, fetch(s))); break;
        case 0x05: v = RD(fetch16(s)); break;
        case 0x06: v = RD(dpa(s, s->x)); break;
        case 0x07: a16 = rd16dp(s, (uint8_t)(fetch(s) + s->x)); v = RD(a16); break;
        case 0x08: v = fetch(s); break;
        case 0x14: v = RD(dpa(s, (uint8_t)(fetch(s) + s->x))); break;
        case 0x15: v = RD((uint16_t)(fetch16(s) + s->x)); break;
        case 0x16: v = RD((uint16_t)(fetch16(s) + s->y)); break;
        default:   a16 = rd16dp(s, fetch(s)); v = RD((uint16_t)(a16 + s->y)); break;
        }
        s->a = alu(s, f, s->a, v);
        s->cycles += cy; return cy;
    }
    if (f <= 5 && (lo == 0x09 || lo == 0x18 || lo == 0x19)) {
        uint16_t da; uint8_t src;
        if (lo == 0x09) { src = RD(dpa(s, fetch(s))); da = dpa(s, fetch(s)); }
        else if (lo == 0x18) { src = fetch(s); da = dpa(s, fetch(s)); }
        else { src = RD(dpa(s, s->y)); da = dpa(s, s->x); }
        uint8_t d = RD(da);
        uint8_t r = alu(s, f, d, src);
        if (f != 3) WR(da, r);
        s->cycles += cy; return cy;
    }

    switch (op) {
    case 0x00: break;                                                   /* NOP */
    case 0xEF: s->sleeping = true; break;                               /* SLEEP */
    case 0xFF: s->stopped = true; break;                                /* STOP */
    /* ---- TCALL / BRK / PCALL / CALL / RET ---- */
    case 0x01: case 0x11: case 0x21: case 0x31: case 0x41: case 0x51: case 0x61: case 0x71:
    case 0x81: case 0x91: case 0xA1: case 0xB1: case 0xC1: case 0xD1: case 0xE1: case 0xF1: {
        int n = op >> 4;
        push(s, s->pc >> 8); push(s, s->pc & 0xFF);
        uint16_t vec = 0xFFDE - 2 * n;
        s->pc = RD(vec) | (RD(vec + 1) << 8);
    } break;
    case 0x0F:
        push(s, s->pc >> 8); push(s, s->pc & 0xFF); push(s, s->psw);
        setf(s, SPC_B, true); setf(s, SPC_I, false);
        s->pc = RD(0xFFDE) | (RD(0xFFDF) << 8);
        break;
    case 0x4F: v = fetch(s); push(s, s->pc >> 8); push(s, s->pc & 0xFF); s->pc = 0xFF00 | v; break;
    case 0x3F: a16 = fetch16(s); push(s, s->pc >> 8); push(s, s->pc & 0xFF); s->pc = a16; break;
    case 0x6F: v = pop(s); s->pc = v | (pop(s) << 8); break;
    case 0x7F: s->psw = pop(s); v = pop(s); s->pc = v | (pop(s) << 8); break;
    /* ---- jumps / branches ---- */
    case 0x5F: s->pc = fetch16(s); break;
    case 0x1F: a16 = (uint16_t)(fetch16(s) + s->x); s->pc = RD(a16) | (RD((uint16_t)(a16 + 1)) << 8); break;
    case 0x2F: { int8_t r = (int8_t)fetch(s); s->pc += r; } break;
    case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xB0: case 0xD0: case 0xF0: {
        int8_t r = (int8_t)fetch(s);
        bool t;
        switch (op) {
        case 0x10: t = !(s->psw & SPC_N); break;
        case 0x30: t = s->psw & SPC_N; break;
        case 0x50: t = !(s->psw & SPC_V); break;
        case 0x70: t = s->psw & SPC_V; break;
        case 0x90: t = !(s->psw & SPC_C); break;
        case 0xB0: t = s->psw & SPC_C; break;
        case 0xD0: t = !(s->psw & SPC_Z); break;
        default:   t = s->psw & SPC_Z; break;
        }
        if (t) { s->pc += r; cy += 2; }
    } break;
    case 0x03: case 0x23: case 0x43: case 0x63: case 0x83: case 0xA3: case 0xC3: case 0xE3:   /* BBS */
    case 0x13: case 0x33: case 0x53: case 0x73: case 0x93: case 0xB3: case 0xD3: case 0xF3: { /* BBC */
        v = RD(dpa(s, fetch(s))); int8_t r = (int8_t)fetch(s);
        bool bit = (v >> (op >> 5)) & 1;
        if ((op & 0x10) ? !bit : bit) { s->pc += r; cy += 2; }
    } break;
    case 0x2E: v = RD(dpa(s, fetch(s))); { int8_t r = (int8_t)fetch(s); if (s->a != v) { s->pc += r; cy += 2; } } break;
    case 0xDE: v = RD(dpa(s, (uint8_t)(fetch(s) + s->x))); { int8_t r = (int8_t)fetch(s); if (s->a != v) { s->pc += r; cy += 2; } } break;
    case 0x6E: a16 = dpa(s, fetch(s)); v = RD(a16) - 1; WR(a16, v); { int8_t r = (int8_t)fetch(s); if (v) { s->pc += r; cy += 2; } } break;
    case 0xFE: s->y--; { int8_t r = (int8_t)fetch(s); if (s->y) { s->pc += r; cy += 2; } } break;
    /* ---- SET1 / CLR1 ---- */
    case 0x02: case 0x22: case 0x42: case 0x62: case 0x82: case 0xA2: case 0xC2: case 0xE2:
        a16 = dpa(s, fetch(s)); WR(a16, RD(a16) | (1 << (op >> 5))); break;
    case 0x12: case 0x32: case 0x52: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
        a16 = dpa(s, fetch(s)); WR(a16, RD(a16) & ~(1 << (op >> 5))); break;
    /* ---- flag ops ---- */
    case 0x20: setf(s, SPC_P, false); break;
    case 0x40: setf(s, SPC_P, true); break;
    case 0x60: setf(s, SPC_C, false); break;
    case 0x80: setf(s, SPC_C, true); break;
    case 0xA0: setf(s, SPC_I, true); break;
    case 0xC0: setf(s, SPC_I, false); break;
    case 0xE0: setf(s, SPC_V, false); setf(s, SPC_H, false); break;
    case 0xED: setf(s, SPC_C, !(s->psw & SPC_C)); break;
    /* ---- push / pop ---- */
    case 0x0D: push(s, s->psw); break;
    case 0x2D: push(s, s->a); break;
    case 0x4D: push(s, s->x); break;
    case 0x6D: push(s, s->y); break;
    case 0x8E: s->psw = pop(s); break;
    case 0xAE: s->a = pop(s); break;
    case 0xCE: s->x = pop(s); break;
    case 0xEE: s->y = pop(s); break;
    /* ---- shifts / inc / dec ---- */
    case 0x1C: s->a = shift(s, 0, s->a); break;
    case 0x3C: s->a = shift(s, 1, s->a); break;
    case 0x5C: s->a = shift(s, 2, s->a); break;
    case 0x7C: s->a = shift(s, 3, s->a); break;
    case 0x0B: case 0x2B: case 0x4B: case 0x6B: a16 = dpa(s, fetch(s)); WR(a16, shift(s, (op >> 5), RD(a16))); break;
    case 0x1B: case 0x3B: case 0x5B: case 0x7B: a16 = dpa(s, (uint8_t)(fetch(s) + s->x)); WR(a16, shift(s, (op >> 5), RD(a16))); break;
    case 0x0C: case 0x2C: case 0x4C: case 0x6C: a16 = fetch16(s); WR(a16, shift(s, (op >> 5), RD(a16))); break;
    case 0xAB: a16 = dpa(s, fetch(s)); v = RD(a16) + 1; WR(a16, v); nz(s, v); break;
    case 0xBB: a16 = dpa(s, (uint8_t)(fetch(s) + s->x)); v = RD(a16) + 1; WR(a16, v); nz(s, v); break;
    case 0xAC: a16 = fetch16(s); v = RD(a16) + 1; WR(a16, v); nz(s, v); break;
    case 0x8B: a16 = dpa(s, fetch(s)); v = RD(a16) - 1; WR(a16, v); nz(s, v); break;
    case 0x9B: a16 = dpa(s, (uint8_t)(fetch(s) + s->x)); v = RD(a16) - 1; WR(a16, v); nz(s, v); break;
    case 0x8C: a16 = fetch16(s); v = RD(a16) - 1; WR(a16, v); nz(s, v); break;
    case 0xBC: s->a++; nz(s, s->a); break;
    case 0x9C: s->a--; nz(s, s->a); break;
    case 0x3D: s->x++; nz(s, s->x); break;
    case 0x1D: s->x--; nz(s, s->x); break;
    case 0xFC: s->y++; nz(s, s->y); break;
    case 0xDC: s->y--; nz(s, s->y); break;
    /* ---- 16-bit ---- */
    case 0x3A: case 0x1A: {                                             /* INCW / DECW */
        uint8_t o = fetch(s);
        uint16_t val = rd16dp(s, o);
        val += (op == 0x3A) ? 1 : -1;
        WR(dpa(s, o), val & 0xFF); WR(dpa(s, (uint8_t)(o + 1)), val >> 8);
        setf(s, SPC_N, val & 0x8000); setf(s, SPC_Z, !val);
    } break;
    case 0x7A: case 0x9A: case 0x5A: {                                  /* ADDW / SUBW / CMPW */
        uint8_t o = fetch(s);
        uint16_t m = rd16dp(s, o);
        uint16_t ya = s->a | (s->y << 8);
        if (op == 0x5A) {
            uint32_t r = (uint32_t)ya - m;
            setf(s, SPC_C, ya >= m); setf(s, SPC_N, r & 0x8000); setf(s, SPC_Z, !(r & 0xFFFF));
        } else if (op == 0x7A) {
            setf(s, SPC_C, false);
            uint8_t l = alu(s, 4, s->a, m & 0xFF), h = alu(s, 4, s->y, m >> 8);
            s->a = l; s->y = h; setf(s, SPC_Z, !(l | h));
        } else {
            setf(s, SPC_C, true);
            uint8_t l = alu(s, 5, s->a, m & 0xFF), h = alu(s, 5, s->y, m >> 8);
            s->a = l; s->y = h; setf(s, SPC_Z, !(l | h));
        }
    } break;
    case 0xBA: { uint8_t o = fetch(s); uint16_t m = rd16dp(s, o); s->a = m & 0xFF; s->y = m >> 8; setf(s, SPC_N, m & 0x8000); setf(s, SPC_Z, !m); } break;
    case 0xDA: { uint8_t o = fetch(s); (void)RD(dpa(s, o)); WR(dpa(s, o), s->a); WR(dpa(s, (uint8_t)(o + 1)), s->y); } break;
    case 0xCF: { uint16_t r = s->y * s->a; s->a = r & 0xFF; s->y = r >> 8; nz(s, s->y); } break;
    case 0x9E: {
        uint16_t ya = s->a | (s->y << 8);
        setf(s, SPC_H, (s->y & 15) >= (s->x & 15));
        setf(s, SPC_V, s->y >= s->x);
        if (s->y < (s->x << 1)) { s->a = ya / s->x; s->y = ya % s->x; }
        else {
            s->a = 255 - (ya - (s->x << 9)) / (256 - s->x);
            s->y = s->x + (ya - (s->x << 9)) % (256 - s->x);
        }
        nz(s, s->a);
    } break;
    case 0xDF:
        if ((s->psw & SPC_C) || s->a > 0x99) { s->a += 0x60; setf(s, SPC_C, true); }
        if ((s->psw & SPC_H) || (s->a & 15) > 9) s->a += 6;
        nz(s, s->a); break;
    case 0xBE:
        if (!(s->psw & SPC_C) || s->a > 0x99) { s->a -= 0x60; setf(s, SPC_C, false); }
        if (!(s->psw & SPC_H) || (s->a & 15) > 9) s->a -= 6;
        nz(s, s->a); break;
    case 0x9F: s->a = (s->a >> 4) | (s->a << 4); nz(s, s->a); break;
    /* ---- compare X / Y ---- */
    case 0xC8: v = fetch(s); setf(s, SPC_C, s->x >= v); nz(s, s->x - v); break;
    case 0x3E: v = RD(dpa(s, fetch(s))); setf(s, SPC_C, s->x >= v); nz(s, s->x - v); break;
    case 0x1E: v = RD(fetch16(s)); setf(s, SPC_C, s->x >= v); nz(s, s->x - v); break;
    case 0xAD: v = fetch(s); setf(s, SPC_C, s->y >= v); nz(s, s->y - v); break;
    case 0x7E: v = RD(dpa(s, fetch(s))); setf(s, SPC_C, s->y >= v); nz(s, s->y - v); break;
    case 0x5E: v = RD(fetch16(s)); setf(s, SPC_C, s->y >= v); nz(s, s->y - v); break;
    /* ---- TSET1 / TCLR1 ---- */
    case 0x0E: case 0x4E:
        a16 = fetch16(s); v = RD(a16); nz(s, s->a - v);
        WR(a16, op == 0x0E ? (v | s->a) : (v & ~s->a)); break;
    /* ---- MOV loads ---- */
    case 0xE8: s->a = fetch(s); nz(s, s->a); break;
    case 0xE6: s->a = RD(dpa(s, s->x)); nz(s, s->a); break;
    case 0xBF: s->a = RD(dpa(s, s->x)); s->x++; nz(s, s->a); break;
    case 0xE4: s->a = RD(dpa(s, fetch(s))); nz(s, s->a); break;
    case 0xF4: s->a = RD(dpa(s, (uint8_t)(fetch(s) + s->x))); nz(s, s->a); break;
    case 0xE5: s->a = RD(fetch16(s)); nz(s, s->a); break;
    case 0xF5: s->a = RD((uint16_t)(fetch16(s) + s->x)); nz(s, s->a); break;
    case 0xF6: s->a = RD((uint16_t)(fetch16(s) + s->y)); nz(s, s->a); break;
    case 0xE7: a16 = rd16dp(s, (uint8_t)(fetch(s) + s->x)); s->a = RD(a16); nz(s, s->a); break;
    case 0xF7: a16 = rd16dp(s, fetch(s)); s->a = RD((uint16_t)(a16 + s->y)); nz(s, s->a); break;
    case 0xCD: s->x = fetch(s); nz(s, s->x); break;
    case 0xF8: s->x = RD(dpa(s, fetch(s))); nz(s, s->x); break;
    case 0xF9: s->x = RD(dpa(s, (uint8_t)(fetch(s) + s->y))); nz(s, s->x); break;
    case 0xE9: s->x = RD(fetch16(s)); nz(s, s->x); break;
    case 0x8D: s->y = fetch(s); nz(s, s->y); break;
    case 0xEB: s->y = RD(dpa(s, fetch(s))); nz(s, s->y); break;
    case 0xFB: s->y = RD(dpa(s, (uint8_t)(fetch(s) + s->x))); nz(s, s->y); break;
    case 0xEC: s->y = RD(fetch16(s)); nz(s, s->y); break;
    case 0x7D: s->a = s->x; nz(s, s->a); break;
    case 0xDD: s->a = s->y; nz(s, s->a); break;
    case 0x5D: s->x = s->a; nz(s, s->x); break;
    case 0xFD: s->y = s->a; nz(s, s->y); break;
    case 0x9D: s->x = s->sp; nz(s, s->x); break;
    case 0xBD: s->sp = s->x; break;
    /* ---- MOV stores ---- */
    case 0xC6: WR(dpa(s, s->x), s->a); break;
    case 0xAF: WR(dpa(s, s->x), s->a); s->x++; break;
    case 0xC4: a16 = dpa(s, fetch(s)); (void)RD(a16); WR(a16, s->a); break;
    case 0xD4: a16 = dpa(s, (uint8_t)(fetch(s) + s->x)); (void)RD(a16); WR(a16, s->a); break;
    case 0xC5: a16 = fetch16(s); (void)RD(a16); WR(a16, s->a); break;
    case 0xD5: a16 = (uint16_t)(fetch16(s) + s->x); (void)RD(a16); WR(a16, s->a); break;
    case 0xD6: a16 = (uint16_t)(fetch16(s) + s->y); (void)RD(a16); WR(a16, s->a); break;
    case 0xC7: a16 = rd16dp(s, (uint8_t)(fetch(s) + s->x)); (void)RD(a16); WR(a16, s->a); break;
    case 0xD7: a16 = rd16dp(s, fetch(s)); a16 += s->y; (void)RD(a16); WR(a16, s->a); break;
    case 0xD8: a16 = dpa(s, fetch(s)); (void)RD(a16); WR(a16, s->x); break;
    case 0xD9: a16 = dpa(s, (uint8_t)(fetch(s) + s->y)); (void)RD(a16); WR(a16, s->x); break;
    case 0xC9: a16 = fetch16(s); (void)RD(a16); WR(a16, s->x); break;
    case 0xCB: a16 = dpa(s, fetch(s)); (void)RD(a16); WR(a16, s->y); break;
    case 0xDB: a16 = dpa(s, (uint8_t)(fetch(s) + s->x)); (void)RD(a16); WR(a16, s->y); break;
    case 0xCC: a16 = fetch16(s); (void)RD(a16); WR(a16, s->y); break;
    case 0x8F: v = fetch(s); a16 = dpa(s, fetch(s)); (void)RD(a16); WR(a16, v); break;
    case 0xFA: v = RD(dpa(s, fetch(s))); a16 = dpa(s, fetch(s)); WR(a16, v); break;
    /* ---- single-bit operations on a 13-bit address + bit index ---- */
    case 0x0A: { int b; uint16_t ad; bool bit = getbit(s, fetch16(s), &b, &ad); if (bit) setf(s, SPC_C, true); } break;
    case 0x2A: { int b; uint16_t ad; bool bit = getbit(s, fetch16(s), &b, &ad); if (!bit) setf(s, SPC_C, true); } break;
    case 0x4A: { int b; uint16_t ad; bool bit = getbit(s, fetch16(s), &b, &ad); if (!bit) setf(s, SPC_C, false); } break;
    case 0x6A: { int b; uint16_t ad; bool bit = getbit(s, fetch16(s), &b, &ad); if (bit) setf(s, SPC_C, false); } break;
    case 0x8A: { int b; uint16_t ad; bool bit = getbit(s, fetch16(s), &b, &ad); setf(s, SPC_C, (s->psw & SPC_C) ^ bit); } break;
    case 0xAA: { int b; uint16_t ad; bool bit = getbit(s, fetch16(s), &b, &ad); setf(s, SPC_C, bit); } break;
    case 0xCA: { int b; uint16_t ad; (void)getbit(s, fetch16(s), &b, &ad);
                 w = RD(ad); w = (w & ~(1 << b)) | ((s->psw & SPC_C) ? (1 << b) : 0); WR(ad, w); } break;
    case 0xEA: { int b; uint16_t ad; (void)getbit(s, fetch16(s), &b, &ad); WR(ad, RD(ad) ^ (1 << b)); } break;
    default: break;
    }
    s->cycles += cy;
    return cy;
}
