#pragma once
#include <stdint.h>

/* PPU register/memory state. Rendering is in ppu_render.c (scanline based). */
typedef struct Ppu {
    uint8_t vram[0x10000];
    uint8_t oam[0x220];
    uint16_t cgram[256];

    uint8_t inidisp, obsel, bgmode, mosaic;
    uint8_t bgsc[4], bgnba[2];
    uint16_t hofs[4], vofs[4];
    uint8_t scroll_latch, hscroll_latch;
    uint8_t vmain; uint16_t vmadd, vram_prefetch;
    uint16_t oamadd, oamadd_reload; uint8_t oam_latch; uint8_t oam_priority;
    uint8_t cgadd, cg_latch; uint8_t cg_flip;
    uint8_t m7sel; int16_t m7[6]; uint8_t m7_latch;
    uint8_t w12sel, w34sel, wobjsel, wh[4], wbglog, wobjlog;
    uint8_t tm, ts, tmw, tsw, cgwsel, cgadsub, setini;
    uint8_t coldata_r, coldata_g, coldata_b;

    /* stats for the probe tool: how often each BG mode was selected */
    uint32_t mode_writes[8];
    uint32_t reg_nonzero[64];   /* writes of a non-zero value to $2100-$213F */
} Ppu;

void ppu_write(Ppu *p, uint16_t reg, uint8_t v);
uint8_t ppu_read(Ppu *p, uint16_t reg, uint8_t open_bus);

/* Render one scanline (0..223) into a 256-wide ARGB row. */
void ppu_render_line(Ppu *p, int y, uint32_t *out);
