#include "rewind.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *data; size_t len; } Delta;

static size_t state_size;
static uint8_t *prev;                    /* the newest recorded state */
static int have_prev;
static Delta *ring;                      /* ring of deltas: ring[head] is the oldest, count entries */
static int cap, head, count;
static size_t bytes_used;

static void put_varint(uint8_t **p, size_t v) {
    while (v >= 0x80) { *(*p)++ = (uint8_t)(v | 0x80); v >>= 7; }
    *(*p)++ = (uint8_t)v;
}
static size_t get_varint(const uint8_t **p) {
    size_t v = 0; int sh = 0;
    for (;;) { uint8_t b = *(*p)++; v |= (size_t)(b & 0x7F) << sh; if (!(b & 0x80)) break; sh += 7; }
    return v;
}

/* delta = a XOR b, as (zero-run, literal-run, literal bytes) groups. Returns a malloc'd buffer. */
static Delta encode(const uint8_t *a, const uint8_t *b, size_t n) {
    uint8_t *out = malloc(n + n / 4 + 64), *p = out;      /* worst case: all literal */
    size_t i = 0;
    while (i < n) {
        size_t z = i;
        while (z + 8 <= n && memcmp(a + z, b + z, 8) == 0) z += 8;      /* memcmp, not a uint64_t cast: no alignment or aliasing assumptions */
        while (z < n && a[z] == b[z]) z++;
        size_t zeros = z - i;
        if (z >= n) { put_varint(&p, zeros); put_varint(&p, 0); break; }
        size_t l = z, gap = 0;
        for (; l < n; l++) {                                /* a literal run ends at 8+ equal bytes (cheaper to skip) */
            if (a[l] == b[l]) { if (++gap >= 8) { l -= gap - 1; break; } } else gap = 0;
        }
        if (l > n) l = n;
        put_varint(&p, zeros); put_varint(&p, l - z);
        for (size_t k = z; k < l; k++) *p++ = a[k] ^ b[k];
        i = l;
    }
    size_t len = (size_t)(p - out);
    out = realloc(out, len ? len : 1);
    return (Delta){ out, len };
}

/* target ^= delta */
static void apply(uint8_t *target, const Delta *d) {
    const uint8_t *p = d->data, *end = d->data + d->len;
    size_t i = 0;
    while (p < end) {
        i += get_varint(&p);
        size_t lit = get_varint(&p);
        for (size_t k = 0; k < lit; k++) target[i + k] ^= p[k];
        p += lit; i += lit;
    }
}

static void free_ring(void) {
    for (int k = 0; k < count; k++) free(ring[(head + k) % cap].data);
    free(ring); ring = NULL; cap = head = count = 0; bytes_used = 0;
}

void rewind_init(size_t sz) { state_size = sz; }

void rewind_reset(void) {
    for (int k = 0; k < count; k++) free(ring[(head + k) % cap].data);
    head = count = 0; bytes_used = 0; have_prev = 0;
}

void rewind_configure(int seconds) {
    int want = seconds > 0 ? seconds * 60 : 0;
    if (want == cap) return;
    if (!want) { free_ring(); free(prev); prev = NULL; have_prev = 0; return; }
    Delta *nr = calloc((size_t)want, sizeof *nr);
    int keep = count < want ? count : want;                 /* keep the newest 'keep' deltas */
    int drop = count - keep;
    for (int k = 0; k < drop; k++) { free(ring[(head + k) % cap].data); bytes_used -= ring[(head + k) % cap].len; }
    for (int k = 0; k < keep; k++) nr[k] = ring[(head + drop + k) % cap];
    free(ring);
    ring = nr; cap = want; head = 0; count = keep;
    if (!prev) prev = malloc(state_size);
}

void rewind_record(const void *state) {
    if (!cap) return;
    if (!have_prev) { memcpy(prev, state, state_size); have_prev = 1; return; }
    Delta d = encode((const uint8_t *)state, prev, state_size);
    if (count == cap) {                                      /* full: drop the oldest */
        free(ring[head].data); bytes_used -= ring[head].len;
        head = (head + 1) % cap; count--;
    }
    ring[(head + count) % cap] = d; count++; bytes_used += d.len;
    memcpy(prev, state, state_size);
}

int rewind_step(void *out, int frames) {
    int done = 0;
    while (done < frames && count > 0) {
        int idx = (head + count - 1) % cap;
        apply(prev, &ring[idx]);                             /* prev becomes the state one frame earlier */
        free(ring[idx].data); bytes_used -= ring[idx].len; count--;
        done++;
    }
    if (done) memcpy(out, prev, state_size);
    return done;
}

int rewind_frames_available(void) { return count; }
size_t rewind_bytes_used(void) { return bytes_used; }
