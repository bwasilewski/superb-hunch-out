#include "hooks.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

Cheats cheats;
static char cfg_file[1024];
#define MAX_RAM 32
static struct { unsigned addr; int value; } ram[MAX_RAM];
static int nram;

int hooks_custom_count(void) { return nram; }
int hooks_assisted(void) { return cheats.infinite_stamina || (cheats.custom_ram && nram); }

int hooks_in_fight(const uint8_t *w, int bgmode) {
    /* fights run in PPU mode 0x29; both stamina bars are non-empty while a bout is going */
    return bgmode == 0x29 && w[RAM_PLAYER_STAMINA] != 0 && w[RAM_PLAYER_STAMINA_SHOWN] != 0;
}

void hooks_frame(uint8_t *w, int bgmode) {
    if (cheats.infinite_stamina && hooks_in_fight(w, bgmode)) {
        w[RAM_PLAYER_STAMINA] = STAMINA_FULL;
        w[RAM_PLAYER_STAMINA_SHOWN] = STAMINA_FULL;
    }
    if (cheats.custom_ram) for (int i = 0; i < nram; i++) w[ram[i].addr] = (uint8_t)ram[i].value;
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

void hooks_init(const char *path) {
    if (path) snprintf(cfg_file, sizeof cfg_file, "%s", path);
    else {
        const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
        if (x && *x) snprintf(cfg_file, sizeof cfg_file, "%s/spo/cheats.cfg", x);
        else if (h && *h) snprintf(cfg_file, sizeof cfg_file, "%s/.config/spo/cheats.cfg", h);
        else snprintf(cfg_file, sizeof cfg_file, "cheats.cfg");
    }
    memset(&cheats, 0, sizeof cheats); nram = 0;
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
        if (!strcmp(key, "infinite_stamina")) {
            if (!parse_bool(val, &cheats.infinite_stamina)) fprintf(stderr, "%s:%d: expected on/off\n", cfg_file, ln);
        } else if (!strcmp(key, "custom_ram")) {
            if (!parse_bool(val, &cheats.custom_ram)) fprintf(stderr, "%s:%d: expected on/off\n", cfg_file, ln);
        } else if (!strcmp(key, "ram")) {
            char *colon = strchr(val, ':'), *e1, *e2;
            if (!colon) { fprintf(stderr, "%s:%d: ram needs ADDR:VALUE\n", cfg_file, ln); continue; }
            *colon = 0;
            unsigned long a = strtoul(val, &e1, 16), v = strtoul(colon + 1, &e2, 16);
            if (e1 == val || *e1 || e2 == colon + 1 || *e2 || a > 0x1FFFF || v > 0xFF) { fprintf(stderr, "%s:%d: bad ram line (hex ADDR 0-1FFFF, VALUE 00-FF)\n", cfg_file, ln); continue; }
            if (nram < MAX_RAM) { ram[nram].addr = (unsigned)a; ram[nram].value = (int)v; nram++; }
            else fprintf(stderr, "%s:%d: too many ram lines (max %d)\n", cfg_file, ln, MAX_RAM);
        }
    }
    fclose(f);
}

static void mkdirs(const char *dir) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *q = tmp + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(tmp, 0755); *q = '/'; }
    mkdir(tmp, 0755);
}

void hooks_save(void) {
    char dir[1024]; snprintf(dir, sizeof dir, "%s", cfg_file);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) { *sl = 0; mkdirs(dir); }
    FILE *f = fopen(cfg_file, "w");
    if (!f) { fprintf(stderr, "cheats: cannot write %s\n", cfg_file); return; }
    fprintf(f, "# Cheats (also changeable in the F1 menu). Using any of these marks a session as assisted.\n"
               "# infinite_stamina: keeps your stamina full during a fight\n"
               "# ram: ADDR:VALUE in hex (work RAM 0000-1FFFF), written every frame when custom_ram is on.\n"
               "#      e.g.  ram = 089C:FF\n"
               "infinite_stamina = %s\ncustom_ram = %s\n", cheats.infinite_stamina ? "on" : "off", cheats.custom_ram ? "on" : "off");
    for (int i = 0; i < nram; i++) fprintf(f, "ram = %04X:%02X\n", ram[i].addr, ram[i].value);
    fclose(f);
}
