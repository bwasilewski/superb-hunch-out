#include "colors.h"
#include "ppu.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const struct { const char *name; unsigned rgb; } presets[] = {
    { "original", 0 },       /* the game's own colour */
    { "red", 0xE02020 }, { "orange", 0xF08020 }, { "yellow", 0xE8C820 }, { "blue", 0x2050E0 },
    { "cyan", 0x20C0D0 }, { "purple", 0x9030D0 }, { "pink", 0xF060A0 }, { "white", 0xF0F0F0 },
    { "black", 0x303030 },
};
#define NPRE ((int)(sizeof presets / sizeof *presets))

static int to555(unsigned rgb) {
    unsigned r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    return (int)((r >> 3) | (g >> 3) << 5 | (b >> 3) << 10);
}

static char cur_name[2][16] = { "original", "original" };
static char cfg_file[1024];

int colors_parse(const char *spec, int *out) {
    char s[64]; snprintf(s, sizeof s, "%s", spec);
    char *p = s; while (isspace((unsigned char)*p)) p++;
    for (size_t n = strlen(p); n && isspace((unsigned char)p[n - 1]); ) p[--n] = 0;
    for (char *q = p; *q; q++) *q = (char)tolower((unsigned char)*q);
    for (int i = 0; i < NPRE; i++)
        if (!strcmp(p, presets[i].name)) { *out = i ? to555(presets[i].rgb) : -1; return 1; }
    if (*p == '#') p++;
    if (strlen(p) == 6) {
        char *end; unsigned long v = strtoul(p, &end, 16);
        if (!*end) { *out = to555((unsigned)v); return 1; }
    }
    return 0;
}

static int *target(int which) { return which ? &ppu_shorts_color : &ppu_gloves_color; }

static void set(int which, const char *spec, const char *where) {
    int v;
    if (!colors_parse(spec, &v)) { fprintf(stderr, "colors: %s: bad colour '%s' (use a preset name or RRGGBB)\n", where, spec); return; }
    *target(which) = v;
    while (isspace((unsigned char)*spec)) spec++;
    snprintf(cur_name[which], sizeof cur_name[which], "%.15s", spec);
    for (size_t n = strlen(cur_name[which]); n && isspace((unsigned char)cur_name[which][n - 1]); ) cur_name[which][--n] = 0;
}

static void default_path(char *out, size_t n) {
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%s/spo/colors.cfg", x);
    else if (h && *h) snprintf(out, n, "%s/.config/spo/colors.cfg", h);
    else snprintf(out, n, "colors.cfg");
}

static void mkdirs(const char *dir) {              /* mkdir -p */
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *q = tmp + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(tmp, 0755); *q = '/'; }
    mkdir(tmp, 0755);
}

static void save(void) {
    char dir[1024]; snprintf(dir, sizeof dir, "%s", cfg_file);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) { *sl = 0; mkdirs(dir); }
    FILE *f = fopen(cfg_file, "w");
    if (!f) { fprintf(stderr, "colors: cannot write %s\n", cfg_file); return; }
    fprintf(f, "# Player colours. Values: original, a preset name, or RRGGBB.\n# presets:");
    for (int i = 0; i < NPRE; i++) fprintf(f, " %s", presets[i].name);
    fprintf(f, "\ngloves = %s\nshorts = %s\n", cur_name[0], cur_name[1]);
    fclose(f);
}

void colors_list_presets(void) {
    printf("presets:");
    for (int i = 0; i < NPRE; i++) printf(" %s", presets[i].name);
    printf("\n(or any hex colour, e.g. ff8800)\n");
}

const char *colors_describe(int which) { return cur_name[which]; }
int colors_get(int which) { return *target(which); }
int colors_preset_count(void) { return NPRE; }
const char *colors_preset_name(int i) { return presets[i].name; }
int colors_preset_index(int which) {
    for (int i = 0; i < NPRE; i++) if (!strcmp(cur_name[which], presets[i].name)) return i;
    return -1;
}
void colors_set_preset(int which, int idx) { set(which, presets[idx].name, "menu"); save(); }
void colors_set_rgb555_ex(int which, int rgb555, int do_save) {
    char hex[16];
    snprintf(hex, sizeof hex, "%02X%02X%02X", (rgb555 & 31) * 255 / 31, ((rgb555 >> 5) & 31) * 255 / 31, ((rgb555 >> 10) & 31) * 255 / 31);
    set(which, hex, "menu");
    if (do_save) save();
}

void colors_init(const char *cfg_path, const char *gloves_arg, const char *shorts_arg) {
    if (cfg_path) snprintf(cfg_file, sizeof cfg_file, "%s", cfg_path); else default_path(cfg_file, sizeof cfg_file);
    FILE *f = fopen(cfg_file, "r");
    if (f) {
        char line[256]; int ln = 0;
        while (fgets(line, sizeof line, f)) {
            ln++;
            char *h = strchr(line, '#'); if (h) *h = 0;
            char *eq = strchr(line, '='); if (!eq) continue;
            *eq = 0;
            char key[32]; snprintf(key, sizeof key, "%.31s", line);
            for (char *q = key; *q; q++) *q = (char)tolower((unsigned char)*q);
            char *k = key; while (isspace((unsigned char)*k)) k++;
            for (size_t n = strlen(k); n && isspace((unsigned char)k[n - 1]); ) k[--n] = 0;
            char where[64]; snprintf(where, sizeof where, "line %d", ln);
            if (!strcmp(k, "gloves")) set(0, eq + 1, where);
            else if (!strcmp(k, "shorts")) set(1, eq + 1, where);
        }
        fclose(f);
    }
    if (gloves_arg) set(0, gloves_arg, "--gloves");
    if (shorts_arg) set(1, shorts_arg, "--shorts");
}

void colors_cycle(int which, int dir) {
    int cur = -1;                                   /* index of the current value among the presets, if it is one */
    for (int i = 0; i < NPRE; i++) if (!strcmp(cur_name[which], presets[i].name)) cur = i;
    int next = cur < 0 ? 0 : (cur + dir + NPRE) % NPRE;
    set(which, presets[next].name, "cycle");
    printf("%s: %s\n", which ? "shorts" : "gloves", cur_name[which]);
    fflush(stdout);
    save();
}
