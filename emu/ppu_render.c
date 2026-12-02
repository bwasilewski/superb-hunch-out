/* Scanline renderer: BG modes 0-3 (no offset-per-tile), sprites, windows, colour math, brightness.
 * Not implemented, because this game doesn't use them: mosaic, modes 4-7 (incl. Mode 7), hi-res / interlace, the
 * per-scanline sprite tile limit. */
#include "ppu.h"
#include <string.h>

/* Widescreen: the line is rendered over screen x = -ppu_wide_extra .. 255 + ppu_wide_extra, and
   output pixel 0 is x = -extra. Layers wrap and sprites keep their 9-bit positions, so the extra
   columns show whatever the game already has there. 0 = the original 256-pixel picture. */
int ppu_wide_extra = 0;
/* What a background shows outside the original 256 columns. The tilemaps wrap there, which would
   repeat the HUD and title logo, so layers are clipped, except BG2, the backdrop artwork. BG2 shows
   its real tilemap (the ring is a 512-pixel panorama; menus are a tiling pattern). ppu_wide_fill says
   what happens at the ends of artwork that has them: WIDE_PAN (default) slides the backdrop so the
   wide view stays inside the artwork; WIDE_MIRROR reflects the edge columns, fading to dark;
   WIDE_EDGE repeats the edge pixel; WIDE_WRAP uses the wrapped tilemap only; WIDE_CLIP leaves it empty. */
int ppu_wide_fill = WIDE_PAN;
#define MAXE 128
#define MAXW (256 + 2 * MAXE)

/* Player colour customisation. The player's gloves and shorts are short shade ramps that the game
   copies into several palettes; recolouring them at render time leaves emulation untouched. A
   colour is RGB555, or -1 for the original. Each shade keeps its lightness: darker shades scale the
   target towards black and lighter ones mix towards white, so the shading survives. */
int ppu_gloves_color = -1, ppu_shorts_color = -1;
static const uint8_t recolor_slot[256] = {
    [0x28] = 2, [0x29] = 2, [0x2A] = 2, [0x2B] = 2,                                              /* shorts (blue ramp) */
    [0x2C] = 1, [0x2D] = 1, [0x2E] = 1, [0x2F] = 1, [0x8C] = 1, [0x8D] = 1, [0x8E] = 1, [0x8F] = 1,   /* gloves (green ramp) */
    [0x9C] = 1, [0x9D] = 1, [0xBC] = 1, [0xBD] = 1, [0xBE] = 1, [0xBF] = 1,
};

static uint16_t recolor(uint16_t orig, uint16_t target) {
    double r = (orig & 31) / 31.0, g = ((orig >> 5) & 31) / 31.0, b = ((orig >> 10) & 31) / 31.0;
    double mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    double L = (mx + mn) / 2, Lm = 0.34;                         /* Lm: the shade that becomes the target colour itself */
    double t[3] = { (target & 31) / 31.0, ((target >> 5) & 31) / 31.0, ((target >> 10) & 31) / 31.0 }, o[3];
    for (int i = 0; i < 3; i++)
        o[i] = L <= Lm ? t[i] * (L / Lm) : t[i] + (1.0 - t[i]) * ((L - Lm) / (1.0 - Lm));
    int R = (int)(o[0] * 31 + 0.5), G = (int)(o[1] * 31 + 0.5), B = (int)(o[2] * 31 + 0.5);
    return (uint16_t)(R | G << 5 | B << 10);
}

/* The four original shades of each ramp (RGB555), darkest first: 0 = gloves, 1 = shorts. Used to
   preview a recolour: out[] gets the shades the game would show for 'target' (-1 = the originals). */
void ppu_recolor_ramp(int which, int target, uint16_t out[4]) {
    static const uint16_t orig[2][4] = {
        { 2 | 7 << 5, 2 | 14 << 5, 7 | 20 << 5 | 4 << 10, 15 | 28 << 5 | 12 << 10 },        /* gloves: greens */
        { 4 << 10, 1 | 9 << 10, 7 | 8 << 5 | 16 << 10, 15 | 17 << 5 | 25 << 10 },           /* shorts: blues */
    };
    for (int i = 0; i < 4; i++) out[i] = target < 0 ? orig[which][i] : recolor(orig[which][i], (uint16_t)target);
}

/* CGRAM colour with the player recolouring applied (only on the fight/title screen layout). */
static uint16_t cg(const Ppu *p, int idx) {
    static uint16_t src[256], dst[256];
    static int last_g = -2, last_s = -2;
    uint16_t c = p->cgram[idx & 0xFF];
    int k = recolor_slot[idx & 0xFF];
    if (!k || p->bgmode != 0x29) return c;
    int target = k == 1 ? ppu_gloves_color : ppu_shorts_color;
    if (target < 0) return c;
    if (ppu_gloves_color != last_g || ppu_shorts_color != last_s) {
        memset(src, 0xFF, sizeof src); last_g = ppu_gloves_color; last_s = ppu_shorts_color;
    }
    if (src[idx & 0xFF] != c) { src[idx & 0xFF] = c; dst[idx & 0xFF] = recolor(c, (uint16_t)target); }
    return dst[idx & 0xFF];
}

static uint32_t rgb(uint16_t c, int bright, int dim) {
    int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    r = r * bright * dim / 3825; g = g * bright * dim / 3825; b = b * bright * dim / 3825;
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

typedef struct { uint16_t color; uint8_t prio; uint8_t valid; uint8_t idx; uint8_t dim; } Pix;   /* dim: 255 = full brightness */

/* One background pixel at scroll position (xpos, ypos): colour index into CGRAM (or -1 if
   transparent), and the tile's priority bit. */
static int bg_fetch(const Ppu *p, int n, int bpp, int xpos, int ypos, int *prio_out) {
    int big = (p->bgmode >> (4 + n)) & 1;
    int tsz = big ? 16 : 8;
    uint32_t map_base = ((p->bgsc[n] >> 2) & 0x3F) * 0x800;       /* byte address */
    int scx = p->bgsc[n] & 1, scy = (p->bgsc[n] >> 1) & 1;
    uint32_t chr_base = (n < 2 ? ((p->bgnba[0] >> (4 * (n & 1))) & 0xF)
                               : ((p->bgnba[1] >> (4 * (n & 1))) & 0xF)) * 0x2000;
    int mode = p->bgmode & 7;
    int pal_base = (mode == 0) ? n * 32 : 0;
    xpos &= 0x3FF; ypos &= 0x3FF;
    int tx = xpos / tsz, ty = ypos / tsz;
    int ox = xpos % tsz, oy = ypos % tsz;
    uint32_t screen = 0;
    if (scx && (tx & 32)) screen += 0x800;
    if (scy && (ty & 32)) screen += scx ? 0x1000 : 0x800;
    uint32_t ma = (map_base + screen + ((ty & 31) * 32 + (tx & 31)) * 2) & 0xFFFF;
    uint16_t e = p->vram[ma] | (p->vram[(ma + 1) & 0xFFFF] << 8);
    int tile = e & 0x3FF, pal = (e >> 10) & 7;
    *prio_out = (e >> 13) & 1;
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
    uint32_t ta = (chr_base + (uint32_t)(tile & 0x3FF) * (bpp * 8)) & 0xFFFF;
    int c = tile_pixel(p, ta, bpp, px, py);
    if (!c) return -1;
    return (bpp == 8 ? c : pal_base + pal * (1 << bpp) + c) & 0xFF;
}

/* Horizontal extent (in pixels) of the artwork in a background's tilemap: the first and last columns
   holding any tile. Returns 0 if the map is filled edge to edge (a tiling pattern that should just
   wrap), else 1 with [*lo, *hi] set and *map_w the map's width in pixels. */
static int bg_art_extent_scan(const Ppu *p, int n, int bpp, int *lo, int *hi, int *map_w) {
    int tsz = ((p->bgmode >> (4 + n)) & 1) ? 16 : 8;
    uint32_t map_base = ((p->bgsc[n] >> 2) & 0x3F) * 0x800;
    int scx = p->bgsc[n] & 1, scy = (p->bgsc[n] >> 1) & 1;
    int cols = 32 * (1 + scx), rows = 32 * (1 + scy), first = -1, last = -1;
    for (int tx = 0; tx < cols; tx++) {
        int any = 0;
        for (int ty = 0; ty < rows && !any; ty++) {
            uint32_t screen = 0;
            if (scx && (tx & 32)) screen += 0x800;
            if (scy && (ty & 32)) screen += scx ? 0x1000 : 0x800;
            uint32_t ma = (map_base + screen + ((ty & 31) * 32 + (tx & 31)) * 2) & 0xFFFF;
            uint16_t e = p->vram[ma] | (p->vram[(ma + 1) & 0xFFFF] << 8);
            int tile = e & 0x3FF;
            uint32_t chr = (n < 2 ? ((p->bgnba[0] >> (4 * (n & 1))) & 0xF) : ((p->bgnba[1] >> (4 * (n & 1))) & 0xF)) * 0x2000;
            for (int sub = 0; sub < (tsz == 16 ? 4 : 1) && !any; sub++) {      /* a tile is blank if all its pixel data is zero */
                uint32_t ta = (chr + (uint32_t)((tile + (sub & 1) + (sub >> 1) * 16) & 0x3FF) * (bpp * 8)) & 0xFFFF;
                for (int b = 0; b < bpp * 8; b++) if (p->vram[(ta + b) & 0xFFFF]) { any = 1; break; }
            }
        }
        if (any) { if (first < 0) first = tx; last = tx; }
    }
    *map_w = cols * tsz;
    if (first < 0 || (first == 0 && last == cols - 1)) return 0;
    *lo = first * tsz; *hi = (last + 1) * tsz - 1;
    return 1;
}

/* Widescreen scroll for a backdrop that has real edges (the ring panorama): keep the wide view
   inside the artwork by sliding the backdrop, instead of showing past its ends. */
static int pan_hofs(const Ppu *p, int n, int bpp, int y, int ex) {
    static int lo, hi, mw, full = 1, last_y = 1 << 30;
    if (y <= last_y) {                                              /* first line of a new frame */
        full = !bg_art_extent_scan(p, n, bpp, &lo, &hi, &mw);
    }
    last_y = y;
    if (full) return p->hofs[n];
    int h = p->hofs[n] % mw, nh = h;
    if (h - ex < lo) nh = lo + ex;
    if (nh + 255 + ex > hi) nh = hi - 255 - ex;
    if (nh - ex < lo) nh = (lo + hi) / 2 - 127;                   /* artwork narrower than the wide view: centre it */
    return nh;
}

static void bg_line(const Ppu *p, int n, int bpp, int y, Pix *out0, Pix *out1, int ex) {
    /* out0[x]/out1[x]: pixel for tile priority 0 / 1. */
    int ypos = (y + p->vofs[n]) & 0x3FF;
    int fill = n == 1 ? ppu_wide_fill : WIDE_CLIP;
    int hofs = p->hofs[n];
    if (ex && fill == WIDE_PAN) hofs = pan_hofs(p, n, bpp, y, ex);
    for (int x = 0; x < 256 + 2 * ex; x++) {
        int sx = x - ex, prio, dim = 255;
        int idx = -1;
        if (sx >= 0 && sx <= 255) idx = bg_fetch(p, n, bpp, sx + hofs, ypos, &prio);
        else if (fill != WIDE_CLIP) {
            /* outside the original picture: the real tilemap if it has art there (BG2 is a 512-pixel
               panorama), else a mirror of the edge columns fading to dark */
            idx = bg_fetch(p, n, bpp, sx + hofs, ypos, &prio);
            if (idx < 0 && fill != WIDE_WRAP && fill != WIDE_PAN) {
                int d = sx < 0 ? -1 - sx : sx - 256;
                int msx = fill == WIDE_MIRROR ? (sx < 0 ? -1 - sx : 511 - sx) : (sx < 0 ? 0 : 255);
                idx = bg_fetch(p, n, bpp, msx + hofs, ypos, &prio);
                dim = 255 - d * 215 / (ex ? ex : 1);          /* fades to ~15% at the outer edge */
            }
        }
        if (idx < 0) continue;
        Pix *o = prio ? out1 : out0;
        o[x].color = cg(p, idx); o[x].valid = 1; o[x].idx = idx; o[x].dim = dim;
    }
}

static void sprite_line(const Ppu *p, int y, Pix spr[4][MAXW], int ex) {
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
        for (int copy = 0; copy < 2; copy++, x0 += 512) {       /* copy 1: the same sprite seen past the right edge */
        if (copy && x0 >= 256 + ex) break;
        int sy = (o[1] + 1) & 0xFF;
        int dy = (y - sy) & 0xFF;
        int tile = o[2], attr = o[3];
        int pal = (attr >> 1) & 7, prio = (attr >> 4) & 3, hf = (attr >> 6) & 1, vf = (attr >> 7) & 1;
        int nt = attr & 1;
        if (vf) dy = h - 1 - dy;
        for (int px = 0; px < w; px++) {
            int x = x0 + px + ex;
            if (x < 0 || x >= 256 + 2 * ex) continue;
            int sx = hf ? w - 1 - px : px;
            int tx = sx >> 3, ty = dy >> 3;
            int n = (tile & 0x100) | ((((tile >> 4) + ty) & 0xF) << 4) | ((tile + tx) & 0xF);
            n |= (nt << 8);
            uint32_t ta = name_base + (uint32_t)(n & 0xFF) * 32 + ((n & 0x100) ? gap : 0);
            int c = tile_pixel(p, ta & 0xFFFF, 4, sx & 7, dy & 7);
            if (c) { spr[prio][x].color = cg(p, 128 + pal * 16 + c); spr[prio][x].valid = 1; spr[prio][x].idx = 128 + pal * 16 + c; spr[prio][x].dim = 255; }
        }
        }
    }
}

/* Window: does (one,two) with the given enable/invert/mask select this pixel? */
static int win_test(int one_en, int one, int two_en, int two, int mask) {
    if (!one_en) return two && two_en;
    if (!two_en) return one;
    if (mask == 0) return one | two;
    if (mask == 1) return one & two;
    return (one ^ two) == 3 - mask;
}

typedef struct { uint16_t color; int kind; int transparent; int idx; int dim; } Top;   /* kind: 0-3 BG, 4 OBJ, 5 backdrop */

static uint16_t blend_rgb(uint16_t a, uint16_t b, int sub, int half) {
    int out = 0;
    for (int sh = 0; sh <= 10; sh += 5) {
        int x = (a >> sh) & 31, y = (b >> sh) & 31, r;
        if (!sub) { r = x + y; if (half) r >>= 1; else if (r > 31) r = 31; }
        else { r = x - y; if (r < 0) r = 0; if (half) r >>= 1; }
        out |= r << sh;
    }
    return (uint16_t)out;
}

void ppu_render_line(Ppu *p, int y, uint32_t *out) {
    const int ex = ppu_wide_extra > MAXE ? MAXE : ppu_wide_extra < 0 ? 0 : ppu_wide_extra, W = 256 + 2 * ex;
    if (p->inidisp & 0x80) { for (int i = 0; i < W; i++) out[i] = 0xFF000000; return; }
    int bright = p->inidisp & 0xF;
    int mode = p->bgmode & 7;
    static const int bpp_tab[4][4] = { {2,2,2,2}, {4,4,2,0}, {4,4,0,0}, {8,4,0,0} };
    Pix bg[4][2][MAXW];
    Pix spr[4][MAXW];
    for (int n = 0; n < 4; n++) { memset(bg[n][0], 0, W * sizeof(Pix)); memset(bg[n][1], 0, W * sizeof(Pix)); memset(spr[n], 0, W * sizeof(Pix)); }
    int layers = p->tm | p->ts;
    if (mode < 4)
        for (int n = 0; n < 4; n++)
            if ((layers & (1 << n)) && bpp_tab[mode][n]) bg_line(p, n, bpp_tab[mode][n], y, bg[n][0], bg[n][1], ex);
    if (layers & 0x10) sprite_line(p, y, spr, ex);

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

    /* window setup (per scanline registers; positions may change via HDMA) */
    int wsel[6];        /* per layer: bit0 W1 invert, bit1 W1 enable, bit2 W2 invert, bit3 W2 enable */
    wsel[0] = p->w12sel & 15; wsel[1] = p->w12sel >> 4; wsel[2] = p->w34sel & 15; wsel[3] = p->w34sel >> 4;
    wsel[4] = p->wobjsel & 15; wsel[5] = p->wobjsel >> 4;
    int wmask[6] = { p->wbglog & 3, (p->wbglog >> 2) & 3, (p->wbglog >> 4) & 3, (p->wbglog >> 6) & 3,
                     p->wobjlog & 3, (p->wobjlog >> 2) & 3 };
    int any_window = p->tmw | p->tsw | ((p->cgwsel & 0xF0) != 0) | ((p->wobjsel & 0xF0) != 0);

    int cg_above = (p->cgwsel >> 6) & 3, cg_below = (p->cgwsel >> 4) & 3;
    int sub_blend = (p->cgwsel >> 1) & 1;
    int math_sub = (p->cgadsub >> 7) & 1, math_half = (p->cgadsub >> 6) & 1;
    uint16_t fixed = p->coldata_r | (p->coldata_g << 5) | (p->coldata_b << 10);

    for (int x = 0; x < W; x++) {
        int sx = x - ex;                                   /* screen x; windows see the edge pixel outside 0..255 */
        int wx = sx < 0 ? 0 : sx > 255 ? 255 : sx;
        int wt[6] = {0, 0, 0, 0, 0, 0};
        if (any_window) {
            int one = wx >= p->wh[0] && wx <= p->wh[1], two = wx >= p->wh[2] && wx <= p->wh[3];
            for (int k = 0; k < 6; k++)
                wt[k] = win_test((wsel[k] >> 1) & 1, one ^ (wsel[k] & 1), (wsel[k] >> 3) & 1, two ^ ((wsel[k] >> 2) & 1), wmask[k]);
        }
        Top top[2];     /* [0] main screen, [1] subscreen */
        for (int scr = 0; scr < 2; scr++) {
            int enabled = scr ? p->ts : p->tm, wen = scr ? p->tsw : p->tmw;
            top[scr] = (Top){ p->cgram[0], 5, 1, 0, 255 };
            for (int k = 0; k < nl; k++) {
                int kind = order[k].kind;
                if (!(enabled & (1 << kind))) continue;
                const Pix *px = kind == 4 ? &spr[order[k].prio][x] : &bg[kind][order[k].prio][x];
                if (!px->valid) continue;
                if ((wen & (1 << kind)) && wt[kind]) continue;          /* masked by window */
                top[scr] = (Top){ px->color, kind, 0, px->idx, px->dim };
                break;
            }
        }
        /* colour window decides forced-black (main) and math prevention */
        int cwin = wt[5];
        int arr_above[4] = { 1, cwin, !cwin, 0 }, arr_below[4] = { 1, cwin, !cwin, 0 };
        int above_visible = arr_above[cg_above], math_ok = arr_below[cg_below];

        Top m = top[0];
        int layer_en;
        if (m.kind == 5) layer_en = (p->cgadsub >> 5) & 1;
        else if (m.kind == 4) layer_en = ((p->cgadsub >> 4) & 1) && m.idx >= 192;
        else layer_en = (p->cgadsub >> m.kind) & 1;
        uint16_t result;
        if (!(layer_en && math_ok)) {
            result = above_visible ? m.color : 0;
        } else {
            int use_sub = sub_blend, half = math_half && above_visible;
            if (sub_blend && top[1].transparent) { use_sub = 0; half = 0; }
            result = blend_rgb(above_visible ? m.color : 0, use_sub ? top[1].color : fixed, math_sub, half);
        }
        out[x] = rgb(result, bright, m.dim);
    }
}
