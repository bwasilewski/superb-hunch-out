#include "ppu.h"
#include <string.h>

static uint16_t vram_index(const Ppu *p) {
    uint16_t a = p->vmadd;
    switch ((p->vmain >> 2) & 3) {
    case 1: a = (a & 0xFF00) | ((a & 0x1F) << 3) | ((a >> 5) & 7); break;
    case 2: a = (a & 0xFE00) | ((a & 0x3F) << 3) | ((a >> 6) & 7); break;
    case 3: a = (a & 0xFC00) | ((a & 0x7F) << 3) | ((a >> 7) & 7); break;
    }
    return a;
}
static void vram_inc(Ppu *p) {
    static const uint16_t step[4] = {1, 32, 128, 128};
    p->vmadd += step[p->vmain & 3];
}
static void vram_prefetch(Ppu *p) {
    uint16_t i = vram_index(p) * 2;
    p->vram_prefetch = p->vram[i] | (p->vram[(uint16_t)(i + 1)] << 8);
}

void ppu_write(Ppu *p, uint16_t reg, uint8_t v) {
    if (v && reg >= 0x2100 && reg < 0x2140) p->reg_nonzero[reg - 0x2100]++;
    switch (reg) {
    case 0x2100: p->inidisp = v; break;
    case 0x2101: p->obsel = v; break;
    case 0x2102: p->oamadd = (p->oamadd & 0x200) | (v << 1); p->oamadd_reload = p->oamadd; break;
    case 0x2103: p->oamadd = (p->oamadd & 0x1FE) | ((v & 1) << 9); p->oam_priority = v & 0x80;
                 p->oamadd_reload = p->oamadd; break;
    case 0x2104: {
        uint16_t a = p->oamadd & 0x3FF;
        if (a & 0x200) p->oam[0x200 | (a & 0x1F)] = v;
        else if (!(a & 1)) p->oam_latch = v;
        else { p->oam[a - 1] = p->oam_latch; p->oam[a] = v; }
        p->oamadd = (p->oamadd + 1) & 0x3FF;
    } break;
    case 0x2105: p->bgmode = v; p->mode_writes[v & 7]++; break;
    case 0x2106: p->mosaic = v; break;
    case 0x2107: case 0x2108: case 0x2109: case 0x210A: p->bgsc[reg - 0x2107] = v; break;
    case 0x210B: p->bgnba[0] = v; break;
    case 0x210C: p->bgnba[1] = v; break;
    case 0x210D: case 0x210F: case 0x2111: case 0x2113: {
        int n = (reg - 0x210D) >> 1;
        /* bits 3-9 follow the shared BG-scroll latch, bits 0-2 the previous byte written to any BGnHOFS */
        p->hofs[n] = ((v << 8) | (p->scroll_latch & ~7) | (p->hscroll_latch & 7)) & 0x3FF;
        p->scroll_latch = v;
        p->hscroll_latch = v;
    } break;
    case 0x210E: case 0x2110: case 0x2112: case 0x2114: {
        int n = (reg - 0x210E) >> 1;
        p->vofs[n] = ((v << 8) | p->scroll_latch) & 0x3FF;
        p->scroll_latch = v;
    } break;
    case 0x2115: p->vmain = v; break;
    case 0x2116: p->vmadd = (p->vmadd & 0xFF00) | v; vram_prefetch(p); break;
    case 0x2117: p->vmadd = (p->vmadd & 0x00FF) | (v << 8); vram_prefetch(p); break;
    case 0x2118: p->vram[(vram_index(p) * 2) & 0xFFFF] = v; if (!(p->vmain & 0x80)) vram_inc(p); break;
    case 0x2119: p->vram[(vram_index(p) * 2 + 1) & 0xFFFF] = v; if (p->vmain & 0x80) vram_inc(p); break;
    case 0x211A: p->m7sel = v; break;
    case 0x211B: case 0x211C: case 0x211D: case 0x211E: case 0x211F: case 0x2120:
        p->m7[reg - 0x211B] = (int16_t)((v << 8) | p->m7_latch); p->m7_latch = v; break;
    case 0x2121: p->cgadd = v; p->cg_flip = 0; break;
    case 0x2122:
        if (!p->cg_flip) p->cg_latch = v;
        else { p->cgram[p->cgadd] = ((v & 0x7F) << 8) | p->cg_latch; p->cgadd++; }
        p->cg_flip ^= 1; break;
    case 0x2123: p->w12sel = v; break;
    case 0x2124: p->w34sel = v; break;
    case 0x2125: p->wobjsel = v; break;
    case 0x2126: case 0x2127: case 0x2128: case 0x2129: p->wh[reg - 0x2126] = v; break;
    case 0x212A: p->wbglog = v; break;
    case 0x212B: p->wobjlog = v; break;
    case 0x212C: p->tm = v; break;
    case 0x212D: p->ts = v; break;
    case 0x212E: p->tmw = v; break;
    case 0x212F: p->tsw = v; break;
    case 0x2130: p->cgwsel = v; break;
    case 0x2131: p->cgadsub = v; break;
    case 0x2132:
        if (v & 0x20) p->coldata_r = v & 0x1F;
        if (v & 0x40) p->coldata_g = v & 0x1F;
        if (v & 0x80) p->coldata_b = v & 0x1F;
        break;
    case 0x2133: p->setini = v; break;
    default: break;
    }
}

uint8_t ppu_read(Ppu *p, uint16_t reg, uint8_t open_bus) {
    switch (reg) {
    case 0x2138: {
        uint16_t a = p->oamadd & 0x3FF;
        uint8_t v = (a & 0x200) ? p->oam[0x200 | (a & 0x1F)] : p->oam[a];
        p->oamadd = (p->oamadd + 1) & 0x3FF;
        return v;
    }
    case 0x2139: {
        uint8_t v = p->vram_prefetch & 0xFF;
        if (!(p->vmain & 0x80)) { vram_prefetch(p); vram_inc(p); }
        return v;
    }
    case 0x213A: {
        uint8_t v = p->vram_prefetch >> 8;
        if (p->vmain & 0x80) { vram_prefetch(p); vram_inc(p); }
        return v;
    }
    case 0x213B: {
        uint16_t c = p->cgram[p->cgadd];
        uint8_t v;
        if (!p->cg_flip) v = c & 0xFF;
        else { v = c >> 8; p->cgadd++; }
        p->cg_flip ^= 1;
        return v;
    }
    default: return open_bus;
    }
}
