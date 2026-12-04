#include "platform.h"
#include "settings.h"
#include "fio.h"
#include "aspect.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "compat.h"

#ifdef __ANDROID__
#define PAUSE_DEFAULT 1          /* a notification shade or another app on top shouldn't cost you a fight */
#else
#define PAUSE_DEFAULT 0
#endif
Settings settings = { FILTER_SHARP, ASPECT_AUTO, 0, 20, 4, PAUSE_DEFAULT, TOUCH_AUTO, FACE_AUTO };
static const char *touch_names[TOUCH_COUNT] = { "auto", "on", "off" };
static const char *face_names[FACE_COUNT] = { "auto", "swapped", "normal" };
const char *face_mode_name(int m) { return m >= 0 && m < FACE_COUNT ? face_names[m] : "?"; }
const char *touch_mode_name(int m) { return m >= 0 && m < TOUCH_COUNT ? touch_names[m] : "?"; }
static char cfg_file[1024];

static const char *names[FILTER_COUNT] = { "nearest", "smooth", "sharp", "scanlines", "crt" };
const char *filter_name(int f) { return f >= 0 && f < FILTER_COUNT ? names[f] : "?"; }
int filter_parse(const char *name) {
    for (int i = 0; i < FILTER_COUNT; i++) if (!strcasecmp(name, names[i])) return i;
    return -1;
}

#define trim fio_trim
#define parse_bool fio_parse_bool

void settings_init(const char *path) {
    if (path) snprintf(cfg_file, sizeof cfg_file, "%s", path);
    else platform_config_path(cfg_file, sizeof cfg_file, "video.cfg");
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
        } else if (!strcmp(key, "aspect")) {
            int v = aspect_parse(val);
            if (v < 0) fprintf(stderr, "%s:%d: aspect must be auto, 8:7, 4:3 or 16:9\n", cfg_file, ln); else settings.aspect = v;
        } else if (!strcmp(key, "widescreen")) {       /* the old on/off setting: on = pick from the screen, off = the original 8:7 */
            int on;
            if (!parse_bool(val, &on)) fprintf(stderr, "%s:%d: expected on/off\n", cfg_file, ln); else settings.aspect = on ? ASPECT_AUTO : ASPECT_8_7;
        } else if (!strcmp(key, "face_buttons")) {
            int v = -1;
            for (int i = 0; i < FACE_COUNT; i++) if (!strcasecmp(val, face_names[i])) v = i;
            if (v < 0) fprintf(stderr, "%s:%d: face_buttons must be auto, swapped or normal\n", cfg_file, ln); else settings.face_buttons = v;
        } else if (!strcmp(key, "touch_controls")) {
            int v = -1;
            for (int i = 0; i < TOUCH_COUNT; i++) if (!strcasecmp(val, touch_names[i])) v = i;
            if (v < 0) fprintf(stderr, "%s:%d: touch_controls must be auto, on or off\n", cfg_file, ln); else settings.touch_controls = v;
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

void settings_save(void) {
    FILE *f = fio_create(cfg_file);
    if (!f) { fprintf(stderr, "settings: cannot write %s\n", cfg_file); return; }
    fprintf(f, "# Video settings (also changeable in the F1 menu).\n"
               "# filter: nearest | smooth | sharp | scanlines | crt\n"
               "# aspect: auto | 8:7 | 4:3 | 16:9 (auto picks from the screen's shape)\n"
               "# face_buttons: auto | swapped | normal (swapped: the pad reports A/B/X/Y by label, as Nintendo pads do)\n"
               "# touch_controls: auto | on | off (auto hides them while a gamepad is attached)\n"
               "# rewind: seconds of history to keep (0 = off)\n"
               "# fast_forward: speed while the button is held (2, 4 or 8)\n"
               "filter = %s\naspect = %s\ninteger_scale = %s\nrewind = %d\nfast_forward = %d\npause_unfocused = %s\ntouch_controls = %s\nface_buttons = %s\n",
            filter_name(settings.filter), aspect_name(settings.aspect), settings.integer_scale ? "on" : "off", settings.rewind,
            settings.fast_forward, settings.pause_unfocused ? "on" : "off", touch_mode_name(settings.touch_controls), face_mode_name(settings.face_buttons));
    if (!fio_commit(f, cfg_file)) fprintf(stderr, "settings: cannot write %s\n", cfg_file);
}
