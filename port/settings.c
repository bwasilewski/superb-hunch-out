#include "settings.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

Settings settings = { FILTER_SHARP, 1, 0, 20, 4, 0 };
static char cfg_file[1024];

static const char *names[FILTER_COUNT] = { "nearest", "smooth", "sharp", "scanlines", "crt" };
const char *filter_name(int f) { return f >= 0 && f < FILTER_COUNT ? names[f] : "?"; }
int filter_parse(const char *name) {
    for (int i = 0; i < FILTER_COUNT; i++) if (!strcasecmp(name, names[i])) return i;
    return -1;
}

static void trim(char *s) {
    char *p = s; while (isspace((unsigned char)*p)) p++;
    memmove(s, p, strlen(p) + 1);
    for (size_t n = strlen(s); n && isspace((unsigned char)s[n - 1]); ) s[--n] = 0;
}
static int parse_bool(const char *v, int *out) {
    if (!strcasecmp(v, "on") || !strcasecmp(v, "yes") || !strcasecmp(v, "true") || !strcmp(v, "1")) { *out = 1; return 1; }
    if (!strcasecmp(v, "off") || !strcasecmp(v, "no") || !strcasecmp(v, "false") || !strcmp(v, "0")) { *out = 0; return 1; }
    return 0;
}

void settings_init(const char *path) {
    if (path) snprintf(cfg_file, sizeof cfg_file, "%s", path);
    else {
        const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
        if (x && *x) snprintf(cfg_file, sizeof cfg_file, "%s/spo/video.cfg", x);
        else if (h && *h) snprintf(cfg_file, sizeof cfg_file, "%s/.config/spo/video.cfg", h);
        else snprintf(cfg_file, sizeof cfg_file, "video.cfg");
    }
    FILE *f = fopen(cfg_file, "r");
    if (!f) return;
    char line[256]; int ln = 0;
    while (fgets(line, sizeof line, f)) {
        ln++;
        char *hash = strchr(line, '#'); if (hash) *hash = 0;
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq = 0;
        char key[64], val[64];
        snprintf(key, sizeof key, "%.63s", line); snprintf(val, sizeof val, "%.63s", eq + 1);
        trim(key); trim(val);
        for (char *q = key; *q; q++) *q = (char)tolower((unsigned char)*q);
        if (!strcmp(key, "filter")) {
            int v = filter_parse(val);
            if (v < 0) fprintf(stderr, "%s:%d: unknown filter '%s'\n", cfg_file, ln, val); else settings.filter = v;
        } else if (!strcmp(key, "widescreen")) {
            if (!parse_bool(val, &settings.widescreen)) fprintf(stderr, "%s:%d: expected on/off\n", cfg_file, ln);
        } else if (!strcmp(key, "rewind")) {
            char *end; long v = strtol(val, &end, 10);
            if (end == val || *end || v < 0 || v > 120) fprintf(stderr, "%s:%d: rewind must be 0-120 seconds\n", cfg_file, ln); else settings.rewind = (int)v;
        } else if (!strcmp(key, "fast_forward")) {
            char *end; long v = strtol(val, &end, 10);
            if (end == val || *end || (v != 2 && v != 4 && v != 8)) fprintf(stderr, "%s:%d: fast_forward must be 2, 4 or 8\n", cfg_file, ln); else settings.fast_forward = (int)v;
        } else if (!strcmp(key, "pause_unfocused")) {
            if (!parse_bool(val, &settings.pause_unfocused)) fprintf(stderr, "%s:%d: expected on/off\n", cfg_file, ln);
        } else if (!strcmp(key, "integer_scale")) {
            if (!parse_bool(val, &settings.integer_scale)) fprintf(stderr, "%s:%d: expected on/off\n", cfg_file, ln);
        }
    }
    fclose(f);
}

static void mkdirs(const char *dir) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *q = tmp + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(tmp, 0755); *q = '/'; }
    mkdir(tmp, 0755);
}

void settings_save(void) {
    char dir[1024]; snprintf(dir, sizeof dir, "%s", cfg_file);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) { *sl = 0; mkdirs(dir); }
    FILE *f = fopen(cfg_file, "w");
    if (!f) { fprintf(stderr, "settings: cannot write %s\n", cfg_file); return; }
    fprintf(f, "# Video settings (also changeable in the F1 menu).\n"
               "# filter: nearest | smooth | sharp | scanlines | crt\n"
               "# rewind: seconds of history to keep (0 = off)\n"
               "# fast_forward: speed while the button is held (2, 4 or 8)\n"
               "filter = %s\nwidescreen = %s\ninteger_scale = %s\nrewind = %d\nfast_forward = %d\npause_unfocused = %s\n",
            filter_name(settings.filter), settings.widescreen ? "on" : "off", settings.integer_scale ? "on" : "off", settings.rewind,
            settings.fast_forward, settings.pause_unfocused ? "on" : "off");
    fclose(f);
}
