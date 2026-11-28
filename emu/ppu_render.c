/* Scanline renderer: BG modes 0-3 (no offset-per-tile), sprites, brightness.
 * TODO: windows, colour math, mosaic, mode 4-7, hi-res/interlace, sprite
 * per-scanline tile limit. */
#include "ppu.h"
#include <string.h>

static uint32_t rgb(uint16_t c, int bright) {
    int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    r = r * bright / 15; g = g * bright / 15; b = b * bright / 15;
    return 0xFF000000u | ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
}

/* Fetch one pixel (colour index 0..255 within the tile's bpp) from a tile. */
static int tile_pixel(const Ppu *p, uint32_t tile_byte_addr, int bpp, int px, int py) {
    int v = 0;
    uint32_t base = tile_byte_addr + py * 2;
    for (int plane = 0; plane < bpp; plane += 2) {
        uint32_t a = base + (plane >> 1) * 16;
        uint8_t lo = p->vram[a & 0xFFFF], hi = p->vram[(a + 1) & 0xFFFF];
        int sh = 7 - px;
        v |= ((lo >> sh) & 1) << plane;
        v |= ((hi >> sh) & 1) << (plane + 1);
    }
    return v;
}

typedef struct { uint16_t color; uint8_t prio; uint8_t valid; } Pix;

static void bg_line(const Ppu *p, int n, int bpp, int y, Pix *out0, Pix *out1) {
    /* out0[x]/out1[x]: pixel for tile priority 0 / 1. */
    int big = (p->bgmode >> (4 + n)) & 1;
    int tsz = big ? 16 : 8;
    uint32_t map_base = ((p->bgsc[n] >> 2) & 0x3F) * 0x800;       /* byte address */
    int scx = p->bgsc[n] & 1, scy = (p->bgsc[n] >> 1) & 1;
    uint32_t chr_base = (n < 2 ? ((p->bgnba[0] >> (4 * (n & 1))) & 0xF)
                               : ((p->bgnba[1] >> (4 * (n & 1))) & 0xF)) * 0x2000;
    int tile_bytes = bpp * 8;
    int mode = p->bgmode & 7;
    int pal_base = (mode == 0) ? n * 32 : 0;
    int ypos = (y + p->vofs[n]) & 0x3FF;
    for (int x = 0; x < 256; x++) {
        int xpos = (x + p->hofs[n]) & 0x3FF;
        int tx = xpos / tsz, ty = ypos / tsz;
        int ox = xpos % tsz, oy = ypos % tsz;
        uint32_t screen = 0;
        if (scx && (tx & 32)) screen += 0x800;
        if (scy && (ty & 32)) screen += scx ? 0x1000 : 0x800;
        uint32_t ma = (map_base + screen + ((ty & 31) * 32 + (tx & 31)) * 2) & 0xFFFF;
        uint16_t e = p->vram[ma] | (p->vram[(ma + 1) & 0xFFFF] << 8);
        int tile = e & 0x3FF, pal = (e >> 10) & 7, prio = (e >> 13) & 1;
        int hf = (e >> 14) & 1, vf = (e >> 15) & 1;
        int px = ox, py = oy;
        if (tsz == 16) {
            int sx = ox >> 3, sy = oy >> 3;
            if (hf) sx ^= 1;
            if (vf) sy ^= 1;
            tile += sx + sy * 16;
            px = ox & 7; py = oy & 7;
        }
        if (hf) px = 7 - px;
        if (vf) py = 7 - py;
        uint32_t ta = (chr_base + (uint32_t)(tile & 0x3FF) * tile_bytes) & 0xFFFF;
        int c = tile_pixel(p, ta, bpp, px, py);
        Pix *o = prio ? out1 : out0;
        if (c) {
            int idx = bpp == 8 ? c : pal_base + pal * (1 << bpp) + c;
            o[x].color = p->cgram[idx & 0xFF]; o[x].valid = 1;
        }
    }
}

static void sprite_line(const Ppu *p, int y, Pix spr[4][256]) {
    static const uint8_t sz[8][4] = { {8,8,16,16}, {8,8,32,32}, {8,8,64,64}, {16,16,32,32},
                                      {16,16,64,64}, {32,32,64,64}, {16,32,32,64}, {16,32,32,32} };
    const uint8_t *s = sz[(p->obsel >> 5) & 7];
    uint32_t name_base = (p->obsel & 7) * 0x4000;
    uint32_t gap = (((p->obsel >> 3) & 3) + 1) * 0x2000;
    int found[32], nf = 0;
    int first = p->oam_priority ? ((p->oamadd_reload >> 2) & 0x7F) : 0;
    for (int k = 0; k < 128 && nf < 32; k++) {
        int i = (first + k) & 0x7F;
        const uint8_t *o = &p->oam[i * 4];
        int hi = (p->oam[0x200 + (i >> 2)] >> ((i & 3) * 2)) & 3;
        int large = hi >> 1;
        int h = large ? s[3] : s[1];
        int sy = (o[1] + 1) & 0xFF;
        int dy = (y - sy) & 0xFF;
        if (dy < h) found[nf++] = i;
    }
    for (int k = nf - 1; k >= 0; k--) {          /* low index wins: draw it last */
        int i = found[k];
        const uint8_t *o = &p->oam[i * 4];
        int hi = (p->oam[0x200 + (i >> 2)] >> ((i & 3) * 2)) & 3;
        int large = hi >> 1;
        int w = large ? s[2] : s[0], h = large ? s[3] : s[1];
        int x0 = o[0] | ((hi & 1) << 8);
        if (x0 >= 256) x0 -= 512;
        int sy = (o[1] + 1) & 0xFF;
        int dy = (y - sy) & 0xFF;
        int tile = o[2], attr = o[3];
        int pal = (attr >> 1) & 7, prio = (attr >> 4) & 3, hf = (attr >> 6) & 1, vf = (attr >> 7) & 1;
        int nt = attr & 1;
        if (vf) dy = h - 1 - dy;
        for (int px = 0; px < w; px++) {
            int x = x0 + px;
            if (x < 0 || x >= 256) continue;
            int sx = hf ? w - 1 - px : px;
            int tx = sx >> 3, ty = dy >> 3;
            int n = (tile & 0x100) | ((((tile >> 4) + ty) & 0xF) << 4) | ((tile + tx) & 0xF);
            n |= (nt << 8);
            uint32_t ta = name_base + (uint32_t)(n & 0xFF) * 32 + ((n & 0x100) ? gap : 0);
            int c = tile_pixel(p, ta & 0xFFFF, 4, sx & 7, dy & 7);
            if (c) { spr[prio][x].color = p->cgram[128 + pal * 16 + c]; spr[prio][x].valid = 1; }
        }
    }
}

void ppu_render_line(Ppu *p, int y, uint32_t *out) {
    if (p->inidisp & 0x80) { for (int i = 0; i < 256; i++) out[i] = 0xFF000000; return; }
    int bright = p->inidisp & 0xF;
    int mode = p->bgmode & 7;
    static const int bpp_tab[4][4] = { {2,2,2,2}, {4,4,2,0}, {4,4,0,0}, {8,4,0,0} };
    Pix bg[4][2][256];
    Pix spr[4][256];
    memset(bg, 0, sizeof bg);
    memset(spr, 0, sizeof spr);
    if (mode < 4)
        for (int n = 0; n < 4; n++)
            if ((p->tm & (1 << n)) && bpp_tab[mode][n]) bg_line(p, n, bpp_tab[mode][n], y, bg[n][0], bg[n][1]);
    if (p->tm & 0x10) sprite_line(p, y, spr);

    /* layer order, front to back; entries: kind (0-3 BG, 4 OBJ), prio */
    typedef struct { int kind, prio; } L;
    static const L m0[] = {{4,3},{0,1},{1,1},{4,2},{0,0},{1,0},{4,1},{2,1},{3,1},{4,0},{2,0},{3,0}};
    static const L m1a[] = {{4,3},{0,1},{1,1},{4,2},{0,0},{1,0},{4,1},{2,1},{4,0},{2,0}};
    static const L m1b[] = {{2,1},{4,3},{0,1},{1,1},{4,2},{0,0},{1,0},{4,1},{4,0},{2,0}};
    static const L m2[] = {{4,3},{0,1},{4,2},{1,1},{4,1},{0,0},{4,0},{1,0}};
    const L *order; int nl;
    if (mode == 0) { order = m0; nl = 12; }
    else if (mode == 1) { if (p->bgmode & 8) { order = m1b; nl = 10; } else { order = m1a; nl = 10; } }
    else { order = m2; nl = 8; }
    for (int x = 0; x < 256; x++) {
        uint16_t c = p->cgram[0];
        for (int k = 0; k < nl; k++) {
            const Pix *px = order[k].kind == 4 ? &spr[order[k].prio][x] : &bg[order[k].kind][order[k].prio][x];
            if (px->valid) { c = px->color; break; }
        }
        out[x] = rgb(c, bright);
    }
}
