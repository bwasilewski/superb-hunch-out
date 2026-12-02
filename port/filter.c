#include "filter.h"
#include <string.h>

int filter_factor(int f) {
    switch (f) {
#ifdef __ANDROID__
    case FILTER_SHARP: return 2;                  /* the 4x replicate (a 5.7 MB upload per frame) is too heavy on phones */
#else
    case FILTER_SHARP: return 4;
#endif
    case FILTER_SCANLINES: case FILTER_CRT: return 3;
    default: return 1;
    }
}
int filter_gpu_linear(int f) { return f != FILTER_NEAREST; }

static inline uint32_t clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint32_t)v; }

static void replicate(const uint32_t *src, int w, int h, int k, uint32_t *dst) {
    for (int y = 0; y < h; y++) {
        uint32_t *row = dst + (size_t)y * k * w * k;
        for (int x = 0; x < w; x++) for (int i = 0; i < k; i++) row[x * k + i] = src[y * w + x];
        for (int j = 1; j < k; j++) memcpy(row + (size_t)j * w * k, row, (size_t)w * k * 4);
    }
}

/* Scanlines: every source line becomes three rows, the outer two dimmer, like the gaps between a CRT's
   beam lines. A little gain makes up for the light lost. */
static void scanlines(const uint32_t *src, int w, int h, uint32_t *dst) {
    static const int wy[3] = { 190, 256, 190 };                   /* 256 = full brightness */
    for (int y = 0; y < h * 3; y++) {
        const uint32_t *s = src + (size_t)(y / 3) * w;
        uint32_t *d = dst + (size_t)y * w * 3;
        int g = wy[y % 3] * 288 / 256;                            /* ~1.1x gain */
        for (int x = 0; x < w; x++) {
            uint32_t p = s[x];
            uint32_t o = 0xFF000000u | clamp8(((p >> 16 & 255) * g) >> 8) << 16 | clamp8(((p >> 8 & 255) * g) >> 8) << 8 | clamp8(((p & 255) * g) >> 8);
            d[x * 3] = d[x * 3 + 1] = d[x * 3 + 2] = o;
        }
    }
}

/* CRT: scanlines, plus a red/green/blue phosphor stripe mask across each source pixel's three columns
   and a slight horizontal softening toward the neighbouring pixel. */
static void crt(const uint32_t *src, int w, int h, uint32_t *dst) {
    static const int wy[3] = { 200, 256, 200 };
    static const int mask[3][3] = { { 256, 184, 184 }, { 184, 256, 184 }, { 184, 184, 256 } };   /* [column][r,g,b] */
    for (int y = 0; y < h * 3; y++) {
        const uint32_t *s = src + (size_t)(y / 3) * w;
        uint32_t *d = dst + (size_t)y * w * 3;
        for (int x = 0; x < w * 3; x++) {
            int sx = x / 3, fx = x % 3;
            uint32_t p = s[sx], q = p;
            if (fx == 0 && sx > 0) q = s[sx - 1];                 /* left column leans toward the left neighbour */
            else if (fx == 2 && sx < w - 1) q = s[sx + 1];        /* right column toward the right one */
            int r = ((p >> 16 & 255) * 3 + (q >> 16 & 255)) >> 2;
            int g = ((p >> 8 & 255) * 3 + (q >> 8 & 255)) >> 2;
            int b = ((p & 255) * 3 + (q & 255)) >> 2;
            int gain = wy[y % 3] * 330 >> 8;                      /* ~1.3x to offset the mask and gaps */
            r = (r * gain >> 8) * mask[fx][0] >> 8; g = (g * gain >> 8) * mask[fx][1] >> 8; b = (b * gain >> 8) * mask[fx][2] >> 8;
            d[x] = 0xFF000000u | clamp8(r) << 16 | clamp8(g) << 8 | clamp8(b);
        }
    }
}

void filter_apply(int f, const uint32_t *src, int w, int h, uint32_t *dst) {
    switch (f) {
    case FILTER_SHARP: replicate(src, w, h, filter_factor(FILTER_SHARP), dst); break;
    case FILTER_SCANLINES: scanlines(src, w, h, dst); break;
    case FILTER_CRT: crt(src, w, h, dst); break;
    default: memcpy(dst, src, (size_t)w * h * 4); break;
    }
}
