#include "png.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t crc_update(uint32_t crc, const uint8_t *p, size_t n) {
    static uint32_t t[256];
    if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
    crc = ~crc;
    while (n--) crc = t[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}

static void chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n) {
    uint8_t h[8] = { n >> 24, n >> 16, n >> 8, n, type[0], type[1], type[2], type[3] };
    fwrite(h, 1, 8, f);
    if (n) fwrite(d, 1, n, f);
    uint32_t crc = crc_update(0, h + 4, 4);
    if (n) crc = crc_update(crc, d, n);
    uint8_t t[4] = { crc >> 24, crc >> 16, crc >> 8, crc };
    fwrite(t, 1, 4, f);
}

int png_write(const char *path, const uint32_t *px, int w, int h) {
    size_t rowb = 1 + (size_t)w * 3, raw = rowb * h;
    uint8_t *img = malloc(raw);
    if (!img) return 0;
    for (int y = 0; y < h; y++) {
        uint8_t *r = img + y * rowb; *r++ = 0;                          /* filter: none */
        for (int x = 0; x < w; x++) { uint32_t p = px[(size_t)y * w + x]; *r++ = p >> 16; *r++ = p >> 8; *r++ = p; }
    }
    size_t nblk = (raw + 65534) / 65535, zl = 2 + raw + nblk * 5 + 4;
    uint8_t *z = malloc(zl), *q = z;
    if (!z) { free(img); return 0; }
    *q++ = 0x78; *q++ = 1;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw; i++) { a = (a + img[i]) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw; off += 65535) {
        size_t n = raw - off < 65535 ? raw - off : 65535;
        *q++ = off + n >= raw; *q++ = n; *q++ = n >> 8; *q++ = ~n; *q++ = (~n) >> 8;
        memcpy(q, img + off, n); q += n;
    }
    *q++ = b >> 8; *q++ = b; *q++ = a >> 8; *q++ = a;
    FILE *f = fopen(path, "wb");
    if (!f) { free(img); free(z); return 0; }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ihdr[13] = { w >> 24, w >> 16, w >> 8, w, h >> 24, h >> 16, h >> 8, h, 8, 2, 0, 0, 0 };
    chunk(f, "IHDR", ihdr, 13);
    chunk(f, "IDAT", z, (uint32_t)(q - z));
    chunk(f, "IEND", NULL, 0);
    fclose(f); free(img); free(z);
    return 1;
}
