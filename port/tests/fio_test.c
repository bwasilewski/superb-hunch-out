/* Tests of the file helpers (atomic writes, trimming, whole-file reads) and the SHA-1 used to recognise the ROM.
   No SDL, no window. If the ROM is given and present, its hash must match baserom/spo_usa.sha1. */
#include "../fio.h"
#include "../sha1.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

static void sha(const char *msg, const char *want) {
    char out[41]; sha1_hex((const uint8_t *)msg, strlen(msg), out);
    if (strcmp(out, want)) { fprintf(stderr, "sha1(\"%.20s\") = %s, expected %s\n", msg, out, want); exit(1); }
}

int main(int argc, char **argv) {
    /* SHA-1: the standard vectors, including the padding edge cases (55, 56 and 64+ bytes) */
    sha("", "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    sha("abc", "a9993e364706816aba3e25717850c26c9cd0d89d");
    sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    char big[1000001]; memset(big, 'a', 1000000); big[1000000] = 0;
    sha(big, "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    char m55[56]; memset(m55, 'x', 55); m55[55] = 0;
    char o1[41], o2[41]; sha1_hex((const uint8_t *)m55, 55, o1); sha1_hex((const uint8_t *)m55, 54, o2); assert(strcmp(o1, o2));

    char dir[] = "/tmp/spo_fio_test_XXXXXX";
    assert(mkdtemp(dir));
    char path[200]; snprintf(path, sizeof path, "%s/a/b/c.cfg", dir);

    /* atomic write: creates the folders; an uncommitted write leaves the old file whole; a commit replaces it */
    FILE *f = fio_create(path); assert(f);
    fputs("old\n", f); assert(fio_commit(f, path));
    size_t n; char *t = (char *)fio_read_all(path, &n); assert(t && n == 4 && !strcmp(t, "old\n")); free(t);
    f = fio_create(path); assert(f);
    fputs("half a new fi", f); fflush(f);
    t = (char *)fio_read_all(path, &n); assert(t && !strcmp(t, "old\n")); free(t);          /* still the old file */
    assert(fio_commit(f, path));
    t = (char *)fio_read_all(path, &n); assert(t && !strcmp(t, "half a new fi")); free(t);
    char tmp[220]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    assert(access(tmp, F_OK) != 0);                                                        /* no temp file left behind */

    /* unreadable things */
    char missing[200]; snprintf(missing, sizeof missing, "%s/nope", dir);
    assert(!fio_read_all(missing, &n));
    assert(!fio_read_all(dir, &n));                                                        /* a folder is not a file */
    assert(!fio_create("/proc/spo_cannot_write_here/x"));

    /* text helpers */
    char s1[] = "  hello world \t\n"; fio_trim(s1); assert(!strcmp(s1, "hello world"));
    char s2[] = "   "; fio_trim(s2); assert(!*s2);
    int b = -1;
    assert(fio_parse_bool("ON", &b) && b == 1); assert(fio_parse_bool("no", &b) && b == 0);
    assert(fio_parse_bool("1", &b) && b == 1); assert(!fio_parse_bool("maybe", &b));

    /* the real ROM, if asked for */
    if (argc > 2) {
        unsigned char *rom = fio_read_all(argv[1], &n);
        FILE *sf = fopen(argv[2], "r");
        if (rom && sf) {
            char want[64] = { 0 }; if (fscanf(sf, "%40s", want) != 1) want[0] = 0;
            sha1_hex(rom, n, o1);
            assert(!strcmp(o1, want));
            printf("ROM hash matches %s\n", argv[2]);
        } else printf("ROM or hash file missing: skipped the ROM check\n");
    }
    char cmd[300]; snprintf(cmd, sizeof cmd, "rm -rf %s", dir); if (system(cmd)) {}
    printf("fio test: ok\n");
    return 0;
}
