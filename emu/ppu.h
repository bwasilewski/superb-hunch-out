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

/* Extra columns rendered on each side of the 256-pixel picture (0 = original). A line is then
   ppu_line_width() pixels wide. Set before running frames; the output buffer must hold that width. */
extern int ppu_wide_extra;
enum { WIDE_CLIP, WIDE_MIRROR, WIDE_EDGE, WIDE_WRAP, WIDE_PAN };
extern int ppu_wide_fill;      /* how BG2 fills the extra columns */
#define PPU_MAX_EXTRA 128
static inline int ppu_line_width(void) {
    int e = ppu_wide_extra < 0 ? 0 : ppu_wide_extra > PPU_MAX_EXTRA ? PPU_MAX_EXTRA : ppu_wide_extra;
    return 256 + 2 * e;
}

/* Player gloves / shorts colour as RGB555, or -1 for the game's own. Render-time only. */
extern int ppu_gloves_color, ppu_shorts_color;
void ppu_recolor_ramp(int which, int target, uint16_t out[4]);   /* preview shades: which 0 = gloves, 1 = shorts */

/* Render one scanline (0..223) into an ARGB row of ppu_line_width() pixels. */
void ppu_render_line(Ppu *p, int y, uint32_t *out);
