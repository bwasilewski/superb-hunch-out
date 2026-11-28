#include "audio.h"
#include "dsp.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

AudioSettings audio_cfg = { 100, DSP_INTERP_GAUSS, LOWPASS_OFF, 100, 0 };
static char cfg_file[1024];

static const char *interp_names[DSP_INTERP_COUNT] = { "gauss", "linear", "cubic" };
static const char *lowpass_names[LOWPASS_COUNT] = { "off", "soft", "medium", "strong" };
/* one-pole low-pass coefficients (fraction of the new sample that gets through, out of 256) */
static const int lowpass_coef[LOWPASS_COUNT] = { 256, 192, 112, 56 };

const char *audio_interp_name(int i) { return i >= 0 && i < DSP_INTERP_COUNT ? interp_names[i] : "?"; }
const char *audio_lowpass_name(int i) { return i >= 0 && i < LOWPASS_COUNT ? lowpass_names[i] : "?"; }

static int parse_name(const char *v, const char *const *names, int n) {
    for (int i = 0; i < n; i++) if (!strcasecmp(v, names[i])) return i;
    return -1;
}
static void trim(char *s) {
    char *p = s; while (isspace((unsigned char)*p)) p++;
    memmove(s, p, strlen(p) + 1);
    for (size_t n = strlen(s); n && isspace((unsigned char)s[n - 1]); ) s[--n] = 0;
}

void audio_apply(void) {
    dsp_interp_mode = audio_cfg.interp;
    dsp_voice_mute = audio_cfg.mute_voices & 0xFF;
}

void audio_init(const char *path) {
    if (path) snprintf(cfg_file, sizeof cfg_file, "%s", path);
    else {
        const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
        if (x && *x) snprintf(cfg_file, sizeof cfg_file, "%s/spo/audio.cfg", x);
        else if (h && *h) snprintf(cfg_file, sizeof cfg_file, "%s/.config/spo/audio.cfg", h);
        else snprintf(cfg_file, sizeof cfg_file, "audio.cfg");
    }
    FILE *f = fopen(cfg_file, "r");
    if (f) {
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
            char *end; long v;
            if (!strcmp(key, "volume")) {
                v = strtol(val, &end, 10);
                if (end == val || *end || v < 0 || v > 100) fprintf(stderr, "%s:%d: volume must be 0-100\n", cfg_file, ln); else audio_cfg.volume = (int)v;
            } else if (!strcmp(key, "interpolation")) {
                int i = parse_name(val, interp_names, DSP_INTERP_COUNT);
                if (i < 0) fprintf(stderr, "%s:%d: unknown interpolation '%s'\n", cfg_file, ln, val); else audio_cfg.interp = i;
            } else if (!strcmp(key, "lowpass")) {
                int i = parse_name(val, lowpass_names, LOWPASS_COUNT);
                if (i < 0) fprintf(stderr, "%s:%d: unknown lowpass '%s'\n", cfg_file, ln, val); else audio_cfg.lowpass = i;
            } else if (!strcmp(key, "stereo_width")) {
                v = strtol(val, &end, 10);
                if (end == val || *end || v < 0 || v > 200) fprintf(stderr, "%s:%d: stereo_width must be 0-200\n", cfg_file, ln); else audio_cfg.width = (int)v;
            } else if (!strcmp(key, "mute_voices")) {
                v = strtol(val, &end, 16);
                if (end == val || *end || v < 0 || v > 255) fprintf(stderr, "%s:%d: mute_voices must be a hex mask 00-FF\n", cfg_file, ln); else audio_cfg.mute_voices = (unsigned)v;
            }
        }
        fclose(f);
    }
    audio_apply();
}

static void mkdirs(const char *dir) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *q = tmp + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(tmp, 0755); *q = '/'; }
    mkdir(tmp, 0755);
}

void audio_save(void) {
    char dir[1024]; snprintf(dir, sizeof dir, "%s", cfg_file);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) { *sl = 0; mkdirs(dir); }
    FILE *f = fopen(cfg_file, "w");
    if (!f) { fprintf(stderr, "audio: cannot write %s\n", cfg_file); return; }
    fprintf(f, "# Audio settings (also changeable in the F1 menu).\n"
               "# volume: 0-100\n"
               "# interpolation: gauss (the real chip) | linear | cubic\n"
               "# lowpass: off | soft | medium | strong\n"
               "# stereo_width: 0 (mono) to 200; 100 = original\n"
               "# mute_voices: hex mask of the eight DSP voices to silence (debugging)\n"
               "volume = %d\ninterpolation = %s\nlowpass = %s\nstereo_width = %d\nmute_voices = %02X\n",
            audio_cfg.volume, interp_names[audio_cfg.interp], lowpass_names[audio_cfg.lowpass], audio_cfg.width, audio_cfg.mute_voices & 0xFF);
    fclose(f);
}

static int lp_state[2];
void audio_reset_filter(void) { lp_state[0] = lp_state[1] = 0; }

static inline int16_t clamp16(int x) { return (int16_t)(x < -32768 ? -32768 : x > 32767 ? 32767 : x); }

void audio_process(int16_t *buf, int n) {
    int vol = audio_cfg.volume, width = audio_cfg.width, lp = audio_cfg.lowpass;
    if (vol == 100 && width == 100 && lp == LOWPASS_OFF) return;      /* untouched */
    int gain = vol * vol * 256 / 10000;                                /* squared: closer to how loudness is heard; 256 = unity */
    int a = lowpass_coef[lp];
    for (int i = 0; i < n; i++) {
        int l = buf[2 * i], r = buf[2 * i + 1];
        if (lp != LOWPASS_OFF) {
            lp_state[0] += (l - lp_state[0]) * a / 256; l = lp_state[0];
            lp_state[1] += (r - lp_state[1]) * a / 256; r = lp_state[1];
        }
        if (width != 100) {
            int m = (l + r) / 2, s = (l - r) / 2 * width / 100;
            l = m + s; r = m - s;
        }
        buf[2 * i] = clamp16(l * gain / 256);
        buf[2 * i + 1] = clamp16(r * gain / 256);
    }
}
