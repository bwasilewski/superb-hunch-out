/* Minimal PNG writer (uncompressed deflate blocks, so no zlib needed): ARGB pixels -> RGB PNG file. */
#ifndef SPO_PNG_H
#define SPO_PNG_H
#include <stdint.h>
int png_write(const char *path, const uint32_t *argb, int w, int h);   /* returns 1 on success */
#endif
