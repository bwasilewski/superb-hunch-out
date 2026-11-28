#include "turbo.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

/* SNES $4218 bit layout */
static const struct { const char *name; uint16_t bit; } buttons[] = {
    { "up", 0x0800 }, { "down", 0x0400 }, { "left", 0x0200 }, { "right", 0x0100 }, { "b", 0x8000 }, { "a", 0x0080 },
    { "y", 0x4000 }, { "x", 0x0040 }, { "l", 0x0020 }, { "r", 0x0010 }, { "select", 0x2000 }, { "start", 0x1000 },
};
#define NBUT ((int)(sizeof buttons / sizeof *buttons))

enum { Y = 0x4000, B = 0x8000, A = 0x0080, X = 0x0040 };
const uint16_t turbo_presets[] = { Y | B, B, Y, A | X, Y | B | A | X };
const int turbo_preset_count = (int)(sizeof turbo_presets / sizeof *turbo_presets);
static const char *preset_names[] = { "Y B", "B", "Y", "A X", "ALL FACE" };
const char *turbo_mask_name(uint16_t m) {
    for (int i = 0; i < turbo_preset_count; i++) if (turbo_presets[i] == m) return preset_names[i];
    return "CUSTOM";
}

TurboCfg turbo_cfg = { 0, 3, Y | B };
static char cfg_file[1024];

static uint16_t macro[MACRO_MAX_FRAMES]; static int macro_n;
static uint16_t rec_buf[MACRO_MAX_FRAMES]; static int rec_n, recording;
static int playing, play_pos;
static int hold[16];                       /* how many frames each pad bit has been held (turbo phase) */
static int prev_toggle, prev_rec, prev_play;
static char msg[48]; static int msg_set;
static void say(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap); msg_set = 1; }

const char *turbo_message(void) { if (!msg_set) return NULL; msg_set = 0; return msg; }
int turbo_recording(void) { return recording; }
int turbo_playing(void) { return playing; }
int turbo_macro_frames(void) { return macro_n; }
int turbo_assisted(void) { return turbo_cfg.enabled || playing; }
void turbo_reset(void) { recording = 0; playing = 0; memset(hold, 0, sizeof hold); }

static void stop_recording(void) {
    recording = 0;
    int a = 0, b = rec_n;
    while (a < b && rec_buf[a] == 0) a++;              /* trim idle frames at both ends */
    while (b > a && rec_buf[b - 1] == 0) b--;
    if (b == a) { say("MACRO EMPTY"); return; }
    memcpy(macro, rec_buf + a, (size_t)(b - a) * 2); macro_n = b - a;
    turbo_save();
    say("MACRO SAVED %d FRAMES", macro_n);
}

void turbo_actions(int toggle, int rec, int play) {
    if (toggle && !prev_toggle) { turbo_cfg.enabled = !turbo_cfg.enabled; memset(hold, 0, sizeof hold); turbo_save(); say(turbo_cfg.enabled ? "TURBO ON" : "TURBO OFF"); }
    if (rec && !prev_rec) {
        if (recording) stop_recording();
        else { playing = 0; recording = 1; rec_n = 0; say("RECORDING MACRO"); }
    }
    if (play && !prev_play && !recording) {
        if (playing) { playing = 0; say("MACRO STOPPED"); }
        else if (!macro_n) say("NO MACRO RECORDED");
        else { playing = 1; play_pos = 0; say("PLAYING MACRO"); }
    }
    prev_toggle = toggle; prev_rec = rec; prev_play = play;
}

uint16_t turbo_frame(uint16_t live) {
    uint16_t out = live;
    if (recording) {
        if (rec_n < MACRO_MAX_FRAMES) rec_buf[rec_n++] = live;
        else stop_recording();                          /* full: keep what fits */
    }
    if (playing) {
        out |= macro[play_pos++];
        if (play_pos >= macro_n) playing = 0;
    }
    if (turbo_cfg.enabled) {
        int rate = turbo_cfg.rate < 1 ? 1 : turbo_cfg.rate;
        for (int i = 0; i < 16; i++) {
            uint16_t bit = (uint16_t)(1u << i);
            if (!(turbo_cfg.mask & bit)) continue;
            if (!(out & bit)) { hold[i] = 0; continue; }
            hold[i]++;
            if (((hold[i] - 1) / rate) & 1) out &= (uint16_t)~bit;       /* pressed first, then released, then pressed ... */
        }
    }
    return out;
}

void turbo_macro_clear(void) { macro_n = 0; playing = 0; turbo_save(); }

/* ---------------------------------------------------------------- config file */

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

static char line[70000];
void turbo_init(const char *path) {
    if (path) snprintf(cfg_file, sizeof cfg_file, "%s", path);
    else {
        const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
        if (x && *x) snprintf(cfg_file, sizeof cfg_file, "%s/spo/turbo.cfg", x);
        else if (h && *h) snprintf(cfg_file, sizeof cfg_file, "%s/.config/spo/turbo.cfg", h);
        else snprintf(cfg_file, sizeof cfg_file, "turbo.cfg");
    }
    turbo_cfg = (TurboCfg){ 0, 3, Y | B }; macro_n = 0; turbo_reset(); prev_toggle = prev_rec = prev_play = 0; msg_set = 0;
    FILE *f = fopen(cfg_file, "r");
    if (!f) return;
    int ln = 0;
    while (fgets(line, sizeof line, f)) {
        ln++;
        char *hash = strchr(line, '#'); if (hash) *hash = 0;
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq = 0;
        char key[64]; snprintf(key, sizeof key, "%.63s", line);
        trim(key); trim(eq + 1);
        for (char *q = key; *q; q++) *q = (char)tolower((unsigned char)*q);
        char *val = eq + 1;
        if (!strcmp(key, "enabled")) {
            if (!parse_bool(val, &turbo_cfg.enabled)) fprintf(stderr, "%s:%d: expected on/off\n", cfg_file, ln);
        } else if (!strcmp(key, "rate")) {
            char *end; long v = strtol(val, &end, 10);
            if (end == val || *end || v < 1 || v > 10) fprintf(stderr, "%s:%d: rate must be 1-10 frames\n", cfg_file, ln); else turbo_cfg.rate = (int)v;
        } else if (!strcmp(key, "buttons")) {
            uint16_t m = 0; int bad = 0;
            for (char *tok = strtok(val, " ,\t"); tok; tok = strtok(NULL, " ,\t")) {
                int found = 0;
                for (int i = 0; i < NBUT; i++) if (!strcasecmp(tok, buttons[i].name)) { m |= buttons[i].bit; found = 1; }
                if (!found) { fprintf(stderr, "%s:%d: unknown button '%s'\n", cfg_file, ln, tok); bad = 1; }
            }
            if (!bad && m) turbo_cfg.mask = m;
        } else if (!strcmp(key, "macro")) {
            int n = 0, bad = 0;
            for (char *tok = strtok(val, " \t"); tok && !bad; tok = strtok(NULL, " \t")) {
                char *star = strchr(tok, '*'), *e1, *e2;
                if (!star) { bad = 1; break; }
                *star = 0;
                unsigned long m = strtoul(tok, &e1, 16), c = strtoul(star + 1, &e2, 10);
                if (e1 == tok || *e1 || e2 == star + 1 || *e2 || m > 0xFFFF || c < 1 || n + (long)c > MACRO_MAX_FRAMES) { bad = 1; break; }
                for (unsigned long k = 0; k < c; k++) macro[n++] = (uint16_t)m;
            }
            if (bad) fprintf(stderr, "%s:%d: bad macro (MASK*FRAMES runs, hex mask, at most %d frames)\n", cfg_file, ln, MACRO_MAX_FRAMES);
            else macro_n = n;
        }
    }
    fclose(f);
}

static void mkdirs(const char *dir) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *q = tmp + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(tmp, 0755); *q = '/'; }
    mkdir(tmp, 0755);
}

void turbo_save(void) {
    if (!cfg_file[0]) return;
    char dir[1024]; snprintf(dir, sizeof dir, "%s", cfg_file);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) { *sl = 0; mkdirs(dir); }
    FILE *f = fopen(cfg_file, "w");
    if (!f) { fprintf(stderr, "turbo: cannot write %s\n", cfg_file); return; }
    fprintf(f, "# Turbo and macro (also changeable in the F1 menu and with the turbo / macro_rec / macro_play keys).\n"
               "# Using these marks a session as assisted.\n"
               "# enabled: turbo master switch\n"
               "# buttons: SNES buttons that auto-repeat while held (up down left right b a y x l r select start)\n"
               "# rate: frames pressed, then released (1-10; 3 = ten presses a second)\n"
               "# macro: recorded with macro_rec, as MASK*FRAMES runs (hex mask, decimal frames)\n"
               "enabled = %s\nrate = %d\nbuttons =", turbo_cfg.enabled ? "on" : "off", turbo_cfg.rate);
    for (int i = 0; i < NBUT; i++) if (turbo_cfg.mask & buttons[i].bit) fprintf(f, " %s", buttons[i].name);
    fprintf(f, "\n");
    if (macro_n) {
        fprintf(f, "macro =");
        for (int i = 0; i < macro_n; ) { int j = i; while (j < macro_n && macro[j] == macro[i]) j++; fprintf(f, " %04X*%d", macro[i], j - i); i = j; }
        fprintf(f, "\n");
    }
    fclose(f);
}
