#include "snes.h"
#include <string.h>

#define CYCLES_PER_LINE 170     /* ~1364 master clocks / 8 (SlowROM) */
#define LINES_PER_FRAME 262
#define VBLANK_LINE 225

static uint8_t cpu_read(void *ctx, uint32_t a) { return snes_read(ctx, a); }
static void cpu_write(void *ctx, uint32_t a, uint8_t v) { snes_write(ctx, a, v); }

void snes_init(Snes *s, const uint8_t *rom, size_t size) {
    memset(s, 0, sizeof *s);
    s->rom = rom;
    s->rom_size = size;
    s->cpu.read = cpu_read;
    s->cpu.write = cpu_write;
    s->cpu.ctx = s;
    memset(s->wram, 0, sizeof s->wram);
    s->apu_out[0] = 0xAA; s->apu_out[1] = 0xBB;
    cpu_reset(&s->cpu);
}

/* ------------------------------------------------------------------ APU */
static void apu_write(Snes *s, int port, uint8_t v) {
    s->apu_in[port] = v;
    if (s->apu_state == 2) { s->apu_out[port] = v; return; }   /* echo */
    if (port != 0) return;
    if (s->apu_state == 0) {
        if (v == 0xCC) {
            s->apu_addr = s->apu_in[2] | (s->apu_in[3] << 8);
            s->apu_out[0] = 0xCC; s->apu_state = 1; s->apu_expect = 0;
        }
        return;
    }
    /* transfer state */
    if (v == s->apu_expect) {
        s->apu_ram[s->apu_addr++] = s->apu_in[1];
        s->apu_out[0] = v;
        s->apu_expect++;
    } else {
        s->apu_out[0] = v;
        if (s->apu_in[1] == 0) {            /* execute */
            s->apu_state = 2;
            s->apu_out[1] = s->apu_out[2] = s->apu_out[3] = 0;   /* out[0] keeps the echo */
        } else {                            /* new block */
            s->apu_addr = s->apu_in[2] | (s->apu_in[3] << 8);
            s->apu_expect = 0;
        }
    }
}

/* ------------------------------------------------------------------ DMA */
static void dma_run(Snes *s, uint8_t mask) {
    static const uint8_t pat[8][4] = {
        {0,0,0,0}, {0,1,0,1}, {0,0,0,0}, {0,0,1,1},
        {0,1,2,3}, {0,1,0,1}, {0,0,0,0}, {0,0,1,1} };
    static const uint8_t plen[8] = {1, 2, 2, 4, 4, 4, 2, 4};
    for (int ch = 0; ch < 8; ch++) {
        if (!(mask & (1 << ch))) continue;
        uint8_t *r = s->dmar[ch];
        int mode = r[0] & 7;
        bool b2a = r[0] & 0x80;
        int step = (r[0] & 0x08) ? 0 : ((r[0] & 0x10) ? -1 : 1);
        uint32_t a = r[2] | (r[3] << 8) | (r[4] << 16);
        uint32_t n = r[5] | (r[6] << 8);
        if (!n) n = 0x10000;
        uint32_t total = n;
        int i = 0;
        while (n) {
            uint16_t b = 0x2100 + r[1] + pat[mode][i % plen[mode]];
            if (b2a) snes_write(s, a, snes_read(s, b));
            else snes_write(s, b, snes_read(s, a));
            a = (a & 0xFF0000) | ((a + step) & 0xFFFF);
            i++; n--;
        }
        r[2] = a & 0xFF; r[3] = (a >> 8) & 0xFF;
        r[5] = r[6] = 0;
        s->cpu.cycles += total + 8;
    }
}

/* ------------------------------------------------------------------ bus */
static uint8_t rom_read(Snes *s, uint32_t a) {
    uint32_t o = (((a >> 16) & 0x7F) << 15) | (a & 0x7FFF);
    return s->rom[o % s->rom_size];
}

static uint8_t reg_read(Snes *s, uint16_t off) {
    uint8_t v = s->mdr;
    if (off >= 0x2100 && off < 0x2140) {
        int32_t prod = (int32_t)s->ppu.m7[0] * (int8_t)(s->ppu.m7[1] >> 8);
        switch (off) {
        case 0x2134: v = prod & 0xFF; break;
        case 0x2135: v = (prod >> 8) & 0xFF; break;
        case 0x2136: v = (prod >> 16) & 0xFF; break;
        case 0x2137: {                       /* latch H/V counters (value read is open bus) */
            int h = (int)(s->cpu.cycles - s->line_start) * 2;
            s->ophct = h > 339 ? 339 : h; s->opvct = s->scanline; break;
        }
        case 0x213C: v = s->hv_flip_h ? ((s->ophct >> 8) & 1) : (s->ophct & 0xFF); s->hv_flip_h ^= 1; break;
        case 0x213D: v = s->hv_flip_v ? ((s->opvct >> 8) & 1) : (s->opvct & 0xFF); s->hv_flip_v ^= 1; break;
        case 0x213E: v = 0x01; break;
        case 0x213F: v = 0x03; s->hv_flip_h = s->hv_flip_v = 0; break;
        default: v = ppu_read(&s->ppu, off, s->mdr); break;
        }
    } else if (off >= 0x2140 && off < 0x2180) {
        v = s->apu_out[off & 3];
    } else if (off == 0x2180) {
        uint32_t a = s->wmadd_l | (s->wmadd_m << 8) | ((s->wmadd_h & 1) << 16);
        v = s->wram[a & 0x1FFFF];
        a = (a + 1) & 0x1FFFF;
        s->wmadd_l = a & 0xFF; s->wmadd_m = (a >> 8) & 0xFF; s->wmadd_h = a >> 16;
    } else if (off == 0x4016 || off == 0x4017) {
        int p = off & 1;
        v = (s->mdr & 0xFC) | ((s->joy_shift[p] >> 15) & 1);
        s->joy_shift[p] = (s->joy_shift[p] << 1) | 1;
    } else if (off == 0x4210) {
        v = (s->nmi_flag ? 0x80 : 0) | 0x02;
        s->nmi_flag = false;
    } else if (off == 0x4211) {
        v = s->irq_flag ? 0x80 : 0;
        s->irq_flag = false;
    } else if (off == 0x4212) {
        v = 0;
        if (s->scanline >= VBLANK_LINE) v |= 0x80;
        if (s->scanline >= VBLANK_LINE && s->scanline < VBLANK_LINE + 3) v |= 0x01;
        if ((int)(s->cpu.cycles - s->line_start) > CYCLES_PER_LINE * 4 / 5) v |= 0x40;
    } else if (off == 0x4213) {
        v = 0xFF;
    } else if (off >= 0x4214 && off <= 0x4217) {
        v = (&s->rddivl)[off - 0x4214];
    } else if (off >= 0x4218 && off <= 0x421F) {
        if (off < 0x421C) {
            int q = (off - 0x4218) >> 1;
            v = (off & 1) ? s->joy[q] >> 8 : s->joy[q] & 0xFF;
        } else v = 0;                     /* joypads 3/4 */
    } else if (off >= 0x4300 && off < 0x4380) {
        v = s->dmar[(off >> 4) & 7][off & 15];
    }
    return v;
}

static void reg_write(Snes *s, uint16_t off, uint8_t v) {
    if (off >= 0x2100 && off < 0x2140) {
        ppu_write(&s->ppu, off, v);
    } else if (off >= 0x2140 && off < 0x2180) {
        apu_write(s, off & 3, v);
    } else if (off == 0x2180) {
        uint32_t a = s->wmadd_l | (s->wmadd_m << 8) | ((s->wmadd_h & 1) << 16);
        s->wram[a & 0x1FFFF] = v;
        a = (a + 1) & 0x1FFFF;
        s->wmadd_l = a & 0xFF; s->wmadd_m = (a >> 8) & 0xFF; s->wmadd_h = a >> 16;
    } else if (off == 0x2181) s->wmadd_l = v;
    else if (off == 0x2182) s->wmadd_m = v;
    else if (off == 0x2183) s->wmadd_h = v & 1;
    else if (off == 0x4016) {
        if (s->joy_strobe && !(v & 1)) { s->joy_shift[0] = s->joy[0]; s->joy_shift[1] = s->joy[1]; }
        s->joy_strobe = v & 1;
    } else if (off == 0x4200) s->nmitimen = v;
    else if (off == 0x4201) s->wrio = v;
    else if (off == 0x4202) s->mpyl = v;
    else if (off == 0x4203) {
        uint16_t r = s->mpyl * v;
        s->rdmpyl = r & 0xFF; s->rdmpyh = r >> 8;
        s->rddivl = v; s->rddivh = 0;   /* real HW leaves quotient regs holding stale data */
    } else if (off == 0x4204) s->wrdivl = v;
    else if (off == 0x4205) s->wrdivh = v;
    else if (off == 0x4206) {
        uint16_t dd = s->wrdivl | (s->wrdivh << 8), q, r;
        if (v) { q = dd / v; r = dd % v; } else { q = 0xFFFF; r = dd; }
        s->rddivl = q & 0xFF; s->rddivh = q >> 8;
        s->rdmpyl = r & 0xFF; s->rdmpyh = r >> 8;
    } else if (off == 0x4207) s->htime = (s->htime & 0x100) | v;
    else if (off == 0x4208) s->htime = (s->htime & 0xFF) | ((v & 1) << 8);
    else if (off == 0x4209) s->vtime = (s->vtime & 0x100) | v;
    else if (off == 0x420A) s->vtime = (s->vtime & 0xFF) | ((v & 1) << 8);
    else if (off == 0x420B) dma_run(s, v);
    else if (off == 0x420C) s->hdmaen = v;
    else if (off == 0x420D) s->memsel = v;
    else if (off >= 0x4300 && off < 0x4380) s->dmar[(off >> 4) & 7][off & 15] = v;
}

uint8_t snes_read(Snes *s, uint32_t a) {
    uint8_t bank = a >> 16;
    uint16_t off = a & 0xFFFF;
    uint8_t v = s->mdr;
    if (bank == 0x7E) v = s->wram[off];
    else if (bank == 0x7F) v = s->wram[0x10000 + off];
    else if ((bank & 0x7F) < 0x40) {
        if (off < 0x2000) v = s->wram[off];
        else if (off < 0x6000) v = reg_read(s, off);
        else if (off >= 0x8000) v = rom_read(s, a);
    } else if (bank >= 0x70 && bank < 0x7E && off < 0x8000) v = s->sram[off & 0x1FFF];
    else if (bank >= 0xF0 && off < 0x8000) v = s->sram[off & 0x1FFF];
    else v = rom_read(s, a | 0x8000);
    s->mdr = v;
    return v;
}

void snes_write(Snes *s, uint32_t a, uint8_t v) {
    uint8_t bank = a >> 16;
    uint16_t off = a & 0xFFFF;
    s->mdr = v;
    if (s->on_write) s->on_write(s, a, v);
    if (bank == 0x7E) s->wram[off] = v;
    else if (bank == 0x7F) s->wram[0x10000 + off] = v;
    else if ((bank & 0x7F) < 0x40) {
        if (off < 0x2000) s->wram[off] = v;
        else if (off < 0x6000) reg_write(s, off, v);
    } else if (bank >= 0x70 && bank < 0x7E && off < 0x8000) s->sram[off & 0x1FFF] = v;
    else if (bank >= 0xF0 && off < 0x8000) s->sram[off & 0x1FFF] = v;
}

/* ----------------------------------------------------------------- HDMA */
static const uint8_t hd_pat[8][4] = {
    {0,0,0,0}, {0,1,0,1}, {0,0,0,0}, {0,0,1,1}, {0,1,2,3}, {0,1,0,1}, {0,0,0,0}, {0,0,1,1} };
static const uint8_t hd_len[8] = {1, 2, 2, 4, 4, 4, 2, 4};

static void hdma_load_counter(Snes *s, int ch) {
    uint8_t *r = s->dmar[ch];
    uint8_t b = snes_read(s, s->hd[ch].table);
    s->hd[ch].table = (s->hd[ch].table & 0xFF0000) | ((s->hd[ch].table + 1) & 0xFFFF);
    if (!b) { s->hd[ch].active = false; return; }
    s->hd[ch].counter = b & 0x7F;
    s->hd[ch].repeat = b & 0x80;
    s->hd[ch].xfer = true;
    if (r[0] & 0x40) {                          /* indirect */
        uint32_t t = s->hd[ch].table;
        uint8_t lo = snes_read(s, t);
        t = (t & 0xFF0000) | ((t + 1) & 0xFFFF);
        uint8_t hi = snes_read(s, t);
        s->hd[ch].table = (t & 0xFF0000) | ((t + 1) & 0xFFFF);
        s->hd[ch].ind = (r[7] << 16) | (hi << 8) | lo;
    }
}

static void hdma_init(Snes *s) {
    for (int ch = 0; ch < 8; ch++) {
        s->hd[ch].active = false;
        if (!(s->hdmaen & (1 << ch))) continue;
        s->hd[ch].table = (s->dmar[ch][4] << 16) | s->dmar[ch][2] | (s->dmar[ch][3] << 8);
        s->hd[ch].active = true;
        hdma_load_counter(s, ch);
    }
}

static void hdma_line(Snes *s) {
    for (int ch = 0; ch < 8; ch++) {
        if (!(s->hdmaen & (1 << ch)) || !s->hd[ch].active) continue;
        uint8_t *r = s->dmar[ch];
        if (s->hd[ch].xfer) {
            int mode = r[0] & 7;
            for (int i = 0; i < hd_len[mode]; i++) {
                uint8_t v;
                if (r[0] & 0x40) { v = snes_read(s, s->hd[ch].ind); s->hd[ch].ind = (s->hd[ch].ind & 0xFF0000) | ((s->hd[ch].ind + 1) & 0xFFFF); }
                else { v = snes_read(s, s->hd[ch].table); s->hd[ch].table = (s->hd[ch].table & 0xFF0000) | ((s->hd[ch].table + 1) & 0xFFFF); }
                snes_write(s, 0x2100 + r[1] + hd_pat[mode][i], v);
            }
        }
        s->hd[ch].counter--;
        s->hd[ch].xfer = s->hd[ch].repeat;
        if (s->hd[ch].counter == 0) hdma_load_counter(s, ch);
    }
}

/* ---------------------------------------------------------------- timing */
static void check_irq(Snes *s) {
    int mode = (s->nmitimen >> 4) & 3;
    if (!mode) return;
    bool hit = false;
    if (mode == 1) hit = true;                           /* H-IRQ every line (approx.) */
    else if (mode == 2) hit = s->scanline == s->vtime;   /* V-IRQ */
    else hit = s->scanline == s->vtime;                  /* HV-IRQ (approx.) */
    if (!hit) return;
    s->irq_flag = true;
    if (s->cpu.p & FLAG_I) { s->cpu.waiting = false; }
    else cpu_irq(&s->cpu);
}

void snes_run_frame(Snes *s) {
    for (s->scanline = 0; s->scanline < LINES_PER_FRAME; s->scanline++) {
        if (s->scanline == 0) hdma_init(s);
        if (s->scanline < 224) {
            if (s->hdmaen) hdma_line(s);
            if (s->fb) ppu_render_line(&s->ppu, s->scanline, s->fb + s->scanline * 256);
        }
        if (s->scanline == VBLANK_LINE) {
            s->nmi_flag = true;
            if (s->nmitimen & 1) { s->joy_shift[0] = s->joy[0]; s->joy_shift[1] = s->joy[1]; }
            if (s->nmitimen & 0x80) cpu_nmi(&s->cpu);
        }
        check_irq(s);
        s->line_start = s->cpu.cycles;
        while ((int)(s->cpu.cycles - s->line_start) < CYCLES_PER_LINE) {
            s->step_budget = CYCLES_PER_LINE - (int)(s->cpu.cycles - s->line_start);
            if (s->step) s->step(s); else cpu_step(&s->cpu);
        }
    }
    s->frame++;
}
