#include "fio.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "compat.h"

void fio_trim(char *s) {
    char *p = s; while (isspace((unsigned char)*p)) p++;
    memmove(s, p, strlen(p) + 1);
    for (size_t n = strlen(s); n && isspace((unsigned char)s[n - 1]); ) s[--n] = 0;
}

int fio_parse_bool(const char *v, int *out) {
    if (!strcasecmp(v, "on") || !strcasecmp(v, "yes") || !strcasecmp(v, "true") || !strcmp(v, "1")) { *out = 1; return 1; }
    if (!strcasecmp(v, "off") || !strcasecmp(v, "no") || !strcasecmp(v, "false") || !strcmp(v, "0")) { *out = 0; return 1; }
    return 0;
}

void fio_mkdirs(const char *dir) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *q = tmp + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(tmp, 0755); *q = '/'; }
    mkdir(tmp, 0755);
}

void fio_make_parent(const char *path) {
    char dir[1024]; snprintf(dir, sizeof dir, "%s", path);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) { *sl = 0; fio_mkdirs(dir); }
}

static void tmp_name(char *out, size_t n, const char *path) { snprintf(out, n, "%s.tmp", path); }

FILE *fio_create(const char *path) {
    char t[1100];
    fio_make_parent(path);
    tmp_name(t, sizeof t, path);
    return fopen(t, "wb");
}

int fio_commit(FILE *f, const char *path) {
    char t[1100];
    tmp_name(t, sizeof t, path);
    int ok = !ferror(f);
    if (fflush(f) != 0) ok = 0;
    if (fclose(f) != 0) ok = 0;
    if (ok && spo_rename(t, path) != 0) ok = 0;
    if (!ok) remove(t);
    return ok;
}

unsigned char *fio_read_all(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    long len = -1;
    if (fseek(f, 0, SEEK_END) == 0) len = ftell(f);
    if (len < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    unsigned char *b = malloc((size_t)len + 1);
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); fclose(f); return NULL; }
    fclose(f);
    b[len] = 0;
    *n = (size_t)len;
    return b;
}
