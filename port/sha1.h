/* SHA-1, used only to recognise the exact ROM the recompiled code was generated from (not for security). */
#ifndef SPO_SHA1_H
#define SPO_SHA1_H
#include <stddef.h>
#include <stdint.h>

void sha1_hex(const uint8_t *data, size_t n, char out[41]);

#endif
