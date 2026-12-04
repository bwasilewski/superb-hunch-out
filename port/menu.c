#include "menu.h"
#include "colors.h"
#include "ppu.h"
#include "settings.h"
#include "aspect.h"
#include "audio.h"
#include "hooks.h"
#include "turbo.h"
#include "input.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "font5x7.h"

enum { PAD_B = 0x8000, PAD_Y = 0x4000, PAD_START = 0x1000, PAD_UP = 0x0800, PAD_DOWN = 0x0400, PAD_LEFT = 0x0200,
       PAD_RIGHT = 0x0100, PAD_A = 0x0080 };

/* Rows are grouped by page; the rows of a page are contiguous. The top level lists the pages, then Reset / Quit / Close. */
enum { ROW_GLOVES, ROW_SHORTS, ROW_RESET,                                   /* Colors */
       ROW_ASPECT, ROW_FILTER, ROW_INTEGER,                                 /* Video */
       ROW_VOLUME, ROW_INTERP, ROW_LOWPASS, ROW_WIDTH,                      /* Audio */
       ROW_TOUCH, ROW_FACE, ROW_CONTROLS, ROW_TURBO, ROW_TURBOKEYS, ROW_TURBORATE, ROW_MACRO,   /* Controls */
       ROW_REWIND, ROW_FAST, ROW_AUTOPAUSE, ROW_STAMINA, ROW_CUSTOMRAM,     /* Gameplay */
       ROW_SAVE, ROW_LOAD, ROW_RESETGAME, ROW_QUIT, ROW_CLOSE, ROWS };
static const char *row_label[ROWS] = { "GLOVES", "SHORTS", "RESET COLORS", "ASPECT", "FILTER", "INTEGER SCALE", "VOLUME", "INTERPOLATION", "LOW PASS", "STEREO",
    "TOUCH CONTROLS", "FACE BUTTONS", "BUTTONS", "TURBO", "TURBO KEYS", "TURBO SPEED", "MACRO", "REWIND", "FAST FORWARD", "AUTO PAUSE", "INF STAMINA", "RAM PATCHES", "SAVE STATE", "LOAD STATE",
    "RESET GAME", "QUIT GAME", "CLOSE" };
enum { PAGE_VIDEO, PAGE_AUDIO, PAGE_CONTROLS, PAGE_GAMEPLAY, PAGE_COLORS, PAGES };
static const char *page_name[PAGES] = { "VIDEO", "AUDIO", "CONTROLS", "GAMEPLAY", "COLORS" };
static const int page_first[PAGES] = { ROW_ASPECT, ROW_VOLUME, ROW_TOUCH, ROW_REWIND, ROW_GLOVES };
static const int page_count[PAGES] = { 3, 4, 7, 5, 3 };
#define TOP_ROWS (PAGES + 5)                        /* the pages, then Save state, Load state, Reset game, Quit game, Close */
static int top_row(int t) { return t < PAGES ? -1 : ROW_SAVE + (t - PAGES); }
static int page = -1;                               /* -1 = the top level, else the page being shown */
static int top_sel;                                 /* the highlighted top-level entry (kept while a page is open) */
static int state_slot = 1;
int menu_state_slot(void) { return state_slot; }
void menu_set_state_slot(int slot) { if (slot >= 1 && slot <= 9) state_slot = slot; }
static int resolved_aspect = ASPECT_16_9;           /* what Auto picked, for the row's label */
void menu_set_resolved_aspect(int a) { resolved_aspect = a; }
static const int rewind_choices[] = { 0, 10, 20, 40, 60 };      /* seconds of history */
#define ROW_H 17

/* controls screen: 0 = not shown, 1 = list of buttons, 2 = listening for the new key / pad button */
static int ctl_mode, ctl_sel, ctl_scroll, ctl_add;
static int confirm;                                /* 0 = none, else the row (ROW_RESETGAME / ROW_QUIT) waiting for a yes or no */
#define CTL_VISIBLE 9
static const int fast_choices[] = { 2, 4, 8 };
static int ctl_rows(void) { return input_button_count() + 2; }      /* the buttons, then RESET and BACK */

static int is_open, sel, custom_mode, custom_which, chan;
static int ch_val[3];                              /* R, G, B in 0..31 while editing a custom colour */
static int entry_preset, entry_rgb;                /* what to restore if the custom edit is cancelled */
static uint16_t prev_pad;
static int hold_bit, hold_frames;

void menu_open(void) { is_open = 1; sel = 0; page = -1; top_sel = 0; custom_mode = 0; ctl_mode = 0; confirm = 0; prev_pad = 0xFFFF; hold_bit = 0; }
void menu_close(void) { is_open = 0; custom_mode = 0; ctl_mode = 0; confirm = 0; }
int menu_capturing(void) { return is_open && ctl_mode == 2; }
int menu_active(void) { return is_open; }

/* A press fires at once, then repeats while held. */
static int fire(uint16_t pad, uint16_t bit) {
    if (!(pad & bit)) { if (hold_bit == bit) hold_bit = 0; return 0; }
    if (!(prev_pad & bit)) { hold_bit = bit; hold_frames = 0; return 1; }
    if (hold_bit != bit) return 0;
    hold_frames++;
    return hold_frames >= 18 && (hold_frames - 18) % 3 == 0;
}

static void cycle_preset(int which, int dir) {
    int n = colors_preset_count(), cur = colors_preset_index(which);
    int next = cur < 0 ? (dir > 0 ? 0 : n - 1) : (cur + dir + n) % n;
    colors_set_preset(which, next);
}

static void enter_custom(int which) {
    custom_mode = 1; custom_which = which; chan = 0;
    entry_preset = colors_preset_index(which); entry_rgb = colors_get(which);
    int c = entry_rgb;
    if (c < 0) {                                    /* start from the middle shade of the game's own ramp */
        uint16_t ramp[4]; ppu_recolor_ramp(which, -1, ramp); c = ramp[2];
    }
    ch_val[0] = c & 31; ch_val[1] = (c >> 5) & 31; ch_val[2] = (c >> 10) & 31;
}

static int apply_custom(int save) {
    colors_set_rgb555_ex(custom_which, ch_val[0] | ch_val[1] << 5 | ch_val[2] << 10, save);
    return MENU_COLORS_CHANGED;
}

/* Change one of the audio rows by 'dir'. Nothing needs redrawing. */
static void change_audio(int row, int dir) {
    if (row == ROW_VOLUME) { audio_cfg.volume += dir * 5; if (audio_cfg.volume < 0) audio_cfg.volume = 0; if (audio_cfg.volume > 100) audio_cfg.volume = 100; }
    else if (row == ROW_INTERP) audio_cfg.interp = (audio_cfg.interp + dir + 3) % 3;
    else if (row == ROW_LOWPASS) audio_cfg.lowpass = (audio_cfg.lowpass + dir + LOWPASS_COUNT) % LOWPASS_COUNT;
    else { audio_cfg.width += dir * 10; if (audio_cfg.width < 0) audio_cfg.width = 0; if (audio_cfg.width > 200) audio_cfg.width = 200; }
    audio_apply();
    audio_save();
}

/* Change one of the video rows by 'dir' (+1/-1; toggles just flip). */
static int change_video(int row, int dir) {
    int redraw = 0;
    if (row == ROW_FILTER) { settings.filter = (settings.filter + dir + FILTER_COUNT) % FILTER_COUNT; redraw = 1; }
    else if (row == ROW_ASPECT) { settings.aspect = (settings.aspect + dir + ASPECT_COUNT) % ASPECT_COUNT; redraw = 1; }
    else if (row == ROW_INTEGER) { settings.integer_scale = !settings.integer_scale; redraw = 1; }
    else if (row == ROW_FACE) settings.face_buttons = (settings.face_buttons + dir + FACE_COUNT) % FACE_COUNT;
    else if (row == ROW_TOUCH) settings.touch_controls = (settings.touch_controls + dir + TOUCH_COUNT) % TOUCH_COUNT;
    else if (row == ROW_REWIND) {
        int n = (int)(sizeof rewind_choices / sizeof *rewind_choices), cur = 0;
        for (int i = 0; i < n; i++) if (rewind_choices[i] <= settings.rewind) cur = i;     /* nearest choice at or below the saved value */
        settings.rewind = rewind_choices[(cur + dir + n) % n];
        redraw = 1;
    }
    else if (row == ROW_FAST) {
        int n = 3, cur = 1;
        for (int i = 0; i < n; i++) if (fast_choices[i] == settings.fast_forward) cur = i;
        settings.fast_forward = fast_choices[(cur + dir + n) % n];
    }
    else if (row == ROW_AUTOPAUSE) settings.pause_unfocused = !settings.pause_unfocused;
    settings_save();
    return redraw ? MENU_VIDEO_CHANGED : 0;
}
/* the rows kept in settings (video.cfg) */
static int is_setting_row(int r) { return r == ROW_ASPECT || r == ROW_FILTER || r == ROW_INTEGER || r == ROW_TOUCH || r == ROW_FACE || (r >= ROW_REWIND && r <= ROW_AUTOPAUSE); }

int menu_update(uint16_t pad, int esc) {
    if (!is_open) return 0;
    int changed = 0;
    if (confirm) {                                    /* "are you sure?" for reset / quit: A = yes, B or Esc = no */
        if (fire(pad, PAD_A) || fire(pad, PAD_START)) { changed = confirm == ROW_QUIT ? MENU_QUIT : MENU_RESET_GAME; confirm = 0; }
        else if (fire(pad, PAD_B) || esc) confirm = 0;
        prev_pad = pad;
        return changed;
    }
    if (ctl_mode == 2) {                              /* waiting for the player to press the new key or pad button */
        int r = input_capture_poll(ctl_sel, ctl_add);
        if (esc || r != 0) ctl_mode = 1;
        prev_pad = pad; hold_bit = 0;
        return 0;
    }
    if (ctl_mode == 1) {
        int n = ctl_rows();
        if (fire(pad, PAD_UP)) ctl_sel = (ctl_sel + n - 1) % n;
        if (fire(pad, PAD_DOWN)) ctl_sel = (ctl_sel + 1) % n;
        if (ctl_sel < ctl_scroll) ctl_scroll = ctl_sel;
        if (ctl_sel >= ctl_scroll + CTL_VISIBLE) ctl_scroll = ctl_sel - CTL_VISIBLE + 1;
        if (ctl_sel == 0) ctl_scroll = 0;
        if (ctl_sel < input_button_count() && fire(pad, PAD_Y)) { ctl_add = 1; input_capture_begin(); ctl_mode = 2; }   /* Y: add another binding */
        else if (fire(pad, PAD_A) || fire(pad, PAD_START)) {
            if (ctl_sel < input_button_count()) { ctl_add = 0; input_capture_begin(); ctl_mode = 2; }       /* A: replace */
            else if (ctl_sel == input_button_count()) input_reset_bindings();
            else ctl_mode = 0;
        } else if (fire(pad, PAD_B) || esc) ctl_mode = 0;
        prev_pad = pad;
        return 0;
    }
    if (custom_mode) {
        if (fire(pad, PAD_UP)) chan = (chan + 2) % 3;
        if (fire(pad, PAD_DOWN)) chan = (chan + 1) % 3;
        if (fire(pad, PAD_LEFT) && ch_val[chan] > 0) { ch_val[chan]--; changed = apply_custom(0); }
        if (fire(pad, PAD_RIGHT) && ch_val[chan] < 31) { ch_val[chan]++; changed = apply_custom(0); }
        if (fire(pad, PAD_A) || fire(pad, PAD_START)) { apply_custom(1); custom_mode = 0; }     /* accept */
        else if (fire(pad, PAD_B) || esc) {                                                       /* cancel */
            if (entry_preset >= 0) colors_set_preset(custom_which, entry_preset);
            else colors_set_rgb555_ex(custom_which, entry_rgb, 1);
            custom_mode = 0; changed = MENU_COLORS_CHANGED;
        }
    } else if (page < 0) {                            /* the top level: pick a page */
        if (fire(pad, PAD_UP)) top_sel = (top_sel + TOP_ROWS - 1) % TOP_ROWS;
        if (fire(pad, PAD_DOWN)) top_sel = (top_sel + 1) % TOP_ROWS;
        int r = top_row(top_sel);
        if (r == ROW_SAVE || r == ROW_LOAD) {             /* Left / Right choose the slot, A acts on it */
            if (fire(pad, PAD_LEFT)) state_slot = (state_slot + 7) % 9 + 1;
            if (fire(pad, PAD_RIGHT)) state_slot = state_slot % 9 + 1;
            if (fire(pad, PAD_A) || fire(pad, PAD_START)) changed = r == ROW_SAVE ? MENU_SAVE_STATE : MENU_LOAD_STATE;
            else if (fire(pad, PAD_B) || esc) menu_close();
        } else if (fire(pad, PAD_A) || fire(pad, PAD_START) || fire(pad, PAD_RIGHT)) {
            if (r < 0) { page = top_sel; sel = page_first[page]; }
            else if (r == ROW_CLOSE) menu_close();
            else if (fire(pad, PAD_A) || fire(pad, PAD_START)) confirm = r;
        } else if (fire(pad, PAD_B) || esc) menu_close();
    } else {
        int first = page_first[page], n = page_count[page];
        if (fire(pad, PAD_UP)) sel = first + (sel - first + n - 1) % n;
        if (fire(pad, PAD_DOWN)) sel = first + (sel - first + 1) % n;
        if (sel <= ROW_SHORTS) {
            if (fire(pad, PAD_LEFT)) { cycle_preset(sel, -1); changed = MENU_COLORS_CHANGED; }
            if (fire(pad, PAD_RIGHT)) { cycle_preset(sel, 1); changed = MENU_COLORS_CHANGED; }
            if (fire(pad, PAD_A) || fire(pad, PAD_START)) enter_custom(sel);
        } else if (sel == ROW_RESET) {
            if (fire(pad, PAD_A) || fire(pad, PAD_START)) { colors_set_preset(0, 0); colors_set_preset(1, 0); changed = MENU_COLORS_CHANGED; }
        } else if (is_setting_row(sel)) {
            if (fire(pad, PAD_LEFT)) changed = change_video(sel, -1);
            if (fire(pad, PAD_RIGHT) || fire(pad, PAD_A) || fire(pad, PAD_START)) changed |= change_video(sel, 1);
        } else if (sel <= ROW_WIDTH) {
            if (fire(pad, PAD_LEFT)) change_audio(sel, -1);
            if (fire(pad, PAD_RIGHT) || ((sel == ROW_INTERP || sel == ROW_LOWPASS) && (fire(pad, PAD_A) || fire(pad, PAD_START)))) change_audio(sel, 1);
        } else if (sel == ROW_STAMINA || sel == ROW_CUSTOMRAM) {
            if (fire(pad, PAD_LEFT) || fire(pad, PAD_RIGHT) || fire(pad, PAD_A) || fire(pad, PAD_START)) {
                if (sel == ROW_STAMINA) cheats.infinite_stamina = !cheats.infinite_stamina;
                else if (hooks_custom_count()) cheats.custom_ram = !cheats.custom_ram;
                hooks_save();
            }
        } else if (sel >= ROW_TURBO && sel <= ROW_MACRO) {
            int dir = fire(pad, PAD_LEFT) ? -1 : (fire(pad, PAD_RIGHT) || fire(pad, PAD_A) || fire(pad, PAD_START)) ? 1 : 0;
            if (dir) {
                if (sel == ROW_TURBO) { turbo_cfg.enabled = !turbo_cfg.enabled; turbo_reset(); }
                else if (sel == ROW_TURBOKEYS) {
                    int cnt = turbo_preset_count, cur = 0;
                    for (int i = 0; i < cnt; i++) if (turbo_presets[i] == turbo_cfg.mask) cur = i;
                    turbo_cfg.mask = turbo_presets[(cur + dir + cnt) % cnt];
                } else if (sel == ROW_TURBORATE) {
                    turbo_cfg.rate += -dir;                          /* a smaller number of frames is faster, so right = faster */
                    if (turbo_cfg.rate < 1) turbo_cfg.rate = 1;
                    if (turbo_cfg.rate > 10) turbo_cfg.rate = 10;
                } else turbo_macro_clear();
                turbo_save();
            }
        } else if (sel == ROW_CONTROLS) {
            if (fire(pad, PAD_A) || fire(pad, PAD_START) || fire(pad, PAD_RIGHT)) { ctl_mode = 1; ctl_sel = 0; ctl_scroll = 0; }
        }
        if (is_open && page >= 0 && (fire(pad, PAD_B) || esc)) page = -1;      /* back to the top level */
    }
    prev_pad = pad;
    return changed;
}

/* ---------------------------------------------------------------- drawing */

typedef struct { uint32_t *p; int w, h; } Canvas;

static void rect(Canvas *c, int x, int y, int w, int h, uint32_t argb) {
    for (int j = y; j < y + h; j++) {
        if (j < 0 || j >= c->h) continue;
        for (int i = x; i < x + w; i++) if (i >= 0 && i < c->w) c->p[j * c->w + i] = argb;
    }
}
static void frame(Canvas *c, int x, int y, int w, int h, uint32_t argb) {
    rect(c, x, y, w, 1, argb); rect(c, x, y + h - 1, w, 1, argb);
    rect(c, x, y, 1, h, argb); rect(c, x + w - 1, y, 1, h, argb);
}
static int text_w(const char *s, int scale) { return (int)strlen(s) * 6 * scale - scale; }
static void text(Canvas *c, int x, int y, const char *s, uint32_t argb, int scale) {
    for (; *s; s++, x += 6 * scale) {
        char ch = (char)toupper((unsigned char)*s);
        for (unsigned g = 0; g < sizeof font5x7 / sizeof *font5x7; g++) {
            if (font5x7[g].ch != ch) continue;
            for (int r = 0; r < 7; r++)
                for (int b = 0; b < 5; b++)
                    if (font5x7[g].rows[r] & (1 << (4 - b))) rect(c, x + b * scale, y + r * scale, scale, scale, argb);
            break;
        }
    }
}
/* Cut a string to 'n' characters, marking the cut with "+". */
static void fit(char *s, int n) { if ((int)strlen(s) > n) { s[n - 1] = '+'; s[n] = 0; } }
static uint32_t argb555(uint16_t v) {
    int r = (v & 31) * 255 / 31, g = ((v >> 5) & 31) * 255 / 31, b = ((v >> 10) & 31) * 255 / 31;
    return 0xFF000000u | r << 16 | g << 8 | b;
}
static void ramp(Canvas *c, int x, int y, int which) {
    uint16_t r[4]; ppu_recolor_ramp(which, colors_get(which), r);
    for (int i = 0; i < 4; i++) {
        rect(c, x + i * 13, y, 12, 12, 0xFF000000);
        rect(c, x + i * 13 + 1, y + 1, 10, 10, argb555(r[i]));
    }
}

void menu_draw(uint32_t *ov, int w, int h) {
    memset(ov, 0, (size_t)w * h * 4);
    if (!is_open) return;
    Canvas c = { ov, w, h };
    const uint32_t BG = 0xE8141830, EDGE = 0xFFB8C0FF, TXT = 0xFFFFFFFF, DIM = 0xFF9098C0, SELBG = 0xFF30386E, GOLD = 0xFFFFD040;
    int pw = 246, ph = 208, px = (w - pw) / 2, py = (h - ph) / 2;
    rect(&c, px, py, pw, ph, BG); frame(&c, px, py, pw, ph, EDGE); frame(&c, px + 2, py + 2, pw - 4, ph - 4, 0xFF4A5090);
    if (ctl_mode) {
        text(&c, px + (pw - text_w("CONTROLS", 2)) / 2, py + 9, "CONTROLS", GOLD, 2);
        text(&c, px + 14, py + 28, "BUTTON", DIM, 1); text(&c, px + 80, py + 28, "KEYBOARD", DIM, 1); text(&c, px + 148, py + 28, "GAMEPAD", DIM, 1);
        int n = ctl_rows();
        for (int k = 0; k < CTL_VISIBLE && ctl_scroll + k < n; k++) {
            int i = ctl_scroll + k, ry = py + 41 + k * 14;
            if (i == ctl_sel) rect(&c, px + 6, ry - 3, pw - 12, 13, SELBG);
            uint32_t col = i == ctl_sel ? TXT : DIM;
            if (i < input_button_count()) {
                char key[48], pad[48];
                input_binding_summary(i, key, sizeof key, pad, sizeof pad);
                text(&c, px + 14, ry, input_button_name(i), col, 1);
                fit(key, 11); fit(pad, 15);
                text(&c, px + 80, ry, key, col, 1);
                text(&c, px + 148, ry, pad, col, 1);
            } else text(&c, px + 14, ry, i == input_button_count() ? "RESET TO DEFAULTS" : "BACK", col, 1);
        }
        if (ctl_scroll > 0) text(&c, px + pw - 20, py + 28, "[", GOLD, 1);
        if (ctl_scroll + CTL_VISIBLE < n) text(&c, px + pw - 20, py + 41 + CTL_VISIBLE * 14 - 2, "]", GOLD, 1);
        text(&c, px + 10, py + ph - 16, ctl_mode == 2 ? "" : ctl_sel < input_button_count() ? "A: REPLACE   Y: ADD   B: BACK" : "A: SELECT   B: BACK", DIM, 1);
        if (ctl_mode == 2) {
            rect(&c, px + 14, py + 62, pw - 28, 62, 0xFF0C1030); frame(&c, px + 14, py + 62, pw - 28, 62, GOLD);
            char t[48]; snprintf(t, sizeof t, "%s %s", ctl_add ? "ADDING TO" : "REPLACING", input_button_name(ctl_sel));
            text(&c, px + (pw - text_w(t, 1)) / 2, py + 72, t, GOLD, 1);
            text(&c, px + (pw - text_w("PRESS A KEY OR PAD BUTTON", 1)) / 2, py + 90, "PRESS A KEY OR PAD BUTTON", TXT, 1);
            text(&c, px + (pw - text_w("ESC: CANCEL", 1)) / 2, py + 106, "ESC: CANCEL", DIM, 1);
        }
        return;
    }
    const char *title = page < 0 ? "OPTIONS" : page_name[page];
    text(&c, px + (pw - text_w(title, 2)) / 2, py + 9, title, GOLD, 2);

    if (!custom_mode) {
        int first = page < 0 ? 0 : page_first[page], n = page < 0 ? TOP_ROWS : page_count[page];
        for (int k = 0; k < n; k++) {
            int i = page < 0 ? (top_row(k) < 0 ? -1 : top_row(k)) : first + k;
            int cur = page < 0 ? k == top_sel : i == sel;
            int rh = page < 0 ? 15 : ROW_H, ry = py + 30 + k * rh;
            if (cur) rect(&c, px + 6, ry - 3, pw - 12, rh - 2, SELBG);
            text(&c, px + 14, ry, page < 0 && i < 0 ? page_name[k] : row_label[i], cur ? TXT : DIM, 1);
            if (page < 0) {
                if (i < 0) text(&c, px + pw - 20, ry, ">", cur ? GOLD : DIM, 1);
                else if (i == ROW_SAVE || i == ROW_LOAD) {
                    char val[16]; snprintf(val, sizeof val, "SLOT %d", state_slot);
                    int vw = text_w(val, 1), cx = px + 112 + 28;
                    if (cur) { text(&c, cx - vw / 2 - 12, ry, "<", GOLD, 1); text(&c, cx + vw / 2 + 8, ry, ">", GOLD, 1); }
                    text(&c, cx - vw / 2, ry, val, cur ? TXT : DIM, 1);
                }
                continue;
            }
            if (i <= ROW_SHORTS) {
                char val[32];
                int pi = colors_preset_index(i);
                if (pi >= 0) snprintf(val, sizeof val, "%s", colors_preset_name(pi));
                else snprintf(val, sizeof val, "CUSTOM");
                int vw = text_w(val, 1);
                int cx = px + 112;                                   /* value column centre */
                if (cur) { text(&c, cx - vw / 2 - 12, ry, "<", GOLD, 1); text(&c, cx + vw / 2 + 8, ry, ">", GOLD, 1); }
                text(&c, cx - vw / 2, ry, val, TXT, 1);
                ramp(&c, px + pw - 14 - 51, ry - 2, i);
                continue;
            }
            if (i == ROW_RESET || i == ROW_CONTROLS) continue;      /* actions: no value */
            char val[40] = "";
            if (i == ROW_ASPECT) {
                if (settings.aspect == ASPECT_AUTO) snprintf(val, sizeof val, "AUTO (%s)", resolved_aspect == ASPECT_16_9 ? "WIDE" : aspect_name(resolved_aspect));
                else snprintf(val, sizeof val, "%s", aspect_name(settings.aspect));
            }
            else if (i == ROW_FILTER) snprintf(val, sizeof val, "%s", filter_name(settings.filter));
            else if (i == ROW_INTEGER) snprintf(val, sizeof val, "%s", settings.integer_scale ? "ON" : "OFF");
            else if (i == ROW_FACE) snprintf(val, sizeof val, "%s", face_mode_name(settings.face_buttons));
            else if (i == ROW_TOUCH) snprintf(val, sizeof val, "%s", touch_mode_name(settings.touch_controls));
            else if (i == ROW_REWIND) snprintf(val, sizeof val, settings.rewind ? "%d SEC" : "OFF", settings.rewind);
            else if (i == ROW_FAST) snprintf(val, sizeof val, "%dX", settings.fast_forward);
            else if (i == ROW_AUTOPAUSE) snprintf(val, sizeof val, "%s", settings.pause_unfocused ? "ON" : "OFF");
            else if (i == ROW_VOLUME) snprintf(val, sizeof val, audio_cfg.volume == 0 ? "OFF" : "%d", audio_cfg.volume);
            else if (i == ROW_INTERP) snprintf(val, sizeof val, "%s", audio_cfg.interp ? audio_interp_name(audio_cfg.interp) : "ORIGINAL");
            else if (i == ROW_LOWPASS) snprintf(val, sizeof val, "%s", audio_lowpass_name(audio_cfg.lowpass));
            else if (i == ROW_WIDTH) {
                if (audio_cfg.width == 100) snprintf(val, sizeof val, "NORMAL");
                else if (audio_cfg.width == 0) snprintf(val, sizeof val, "MONO");
                else snprintf(val, sizeof val, "%d", audio_cfg.width);
            }
            else if (i == ROW_STAMINA) snprintf(val, sizeof val, "%s", cheats.infinite_stamina ? "ON" : "OFF");
            else if (i == ROW_CUSTOMRAM) {
                if (hooks_custom_count() == 0) snprintf(val, sizeof val, "NONE IN FILE");
                else snprintf(val, sizeof val, "%s (%d)", cheats.custom_ram ? "ON" : "OFF", hooks_custom_count());
            }
            else if (i == ROW_TURBO) snprintf(val, sizeof val, "%s", turbo_cfg.enabled ? "ON" : "OFF");
            else if (i == ROW_TURBOKEYS) snprintf(val, sizeof val, "%s", turbo_mask_name(turbo_cfg.mask));
            else if (i == ROW_TURBORATE) snprintf(val, sizeof val, "%d PER SEC", 30 / turbo_cfg.rate);
            else if (i == ROW_MACRO) {
                if (turbo_macro_frames()) snprintf(val, sizeof val, "%d.%d SEC  A: CLEAR", turbo_macro_frames() / 60, turbo_macro_frames() % 60 * 10 / 60);
                else snprintf(val, sizeof val, "NONE (F4 RECORDS)");
            }
            int vw = text_w(val, 1), cx = px + 112 + 28;
            if (cur && i != ROW_MACRO) { text(&c, cx - vw / 2 - 12, ry, "<", GOLD, 1); text(&c, cx + vw / 2 + 8, ry, ">", GOLD, 1); }
            text(&c, cx - vw / 2, ry, val, TXT, 1);
        }
        const char *hint = page < 0 ? "A: OPEN   B: CLOSE"
                         : sel <= ROW_SHORTS ? "</>: COLOR   A: CUSTOM   B: BACK"
                         : sel == ROW_RESET ? "A: RESET   B: BACK"
                         : sel == ROW_CONTROLS ? "A: OPEN   B: BACK" : "</>: CHANGE   B: BACK";
        if (page < 0 && top_row(top_sel) >= ROW_RESETGAME) hint = "A: SELECT   B: CLOSE";
        else if (page < 0 && top_row(top_sel) >= 0) hint = top_row(top_sel) == ROW_SAVE ? "A: SAVE   </>: SLOT   B: CLOSE" : "A: LOAD   </>: SLOT   B: CLOSE";
        text(&c, px + 10, py + ph - 16, hint, DIM, 1);
        if (confirm) {
            rect(&c, px + 14, py + 62, pw - 28, 76, 0xFF0C1030); frame(&c, px + 14, py + 62, pw - 28, 76, GOLD);
            const char *q = confirm == ROW_QUIT ? "QUIT THE GAME?" : "RESET THE GAME?";
            const char *n = confirm == ROW_QUIT ? "YOUR SAVE FILE IS KEPT" : "SAVE FILE KEPT, BOUT LOST";
            text(&c, px + (pw - text_w(q, 1)) / 2, py + 72, q, GOLD, 1);
            text(&c, px + (pw - text_w(n, 1)) / 2, py + 90, n, DIM, 1);
            text(&c, px + (pw - text_w("A: YES   B: NO", 1)) / 2, py + 112, "A: YES   B: NO", TXT, 1);
        }
    } else {
        char t[48]; snprintf(t, sizeof t, "CUSTOM %s", custom_which ? "SHORTS" : "GLOVES");
        text(&c, px + 14, py + 28, t, TXT, 1);
        ramp(&c, px + pw - 14 - 51, py + 26, custom_which);
        static const char *name[3] = { "RED", "GREEN", "BLUE" };
        static const uint32_t tint[3] = { 0xFFE04848, 0xFF48D048, 0xFF5878F0 };
        for (int i = 0; i < 3; i++) {
            int ry = py + 52 + i * 18;
            if (i == chan) rect(&c, px + 6, ry - 3, pw - 12, 16, SELBG);
            text(&c, px + 14, ry, name[i], i == chan ? TXT : DIM, 1);
            int bx = px + 70, bw = 124;
            rect(&c, bx, ry, bw, 9, 0xFF000000);
            rect(&c, bx + 1, ry + 1, (bw - 2) * ch_val[i] / 31, 7, tint[i]);
            char v[8]; snprintf(v, sizeof v, "%d", ch_val[i]);
            text(&c, bx + bw + 8, ry, v, TXT, 1);
        }
        text(&c, px + 10, py + ph - 16, "UP/DOWN: CHANNEL   A: OK   B: CANCEL", DIM, 1);
    }
}

void menu_composite(uint32_t *fb, const uint32_t *ov, int count) {
    for (int i = 0; i < count; i++) {
        uint32_t o = ov[i], a = o >> 24;
        if (!a) continue;
        uint32_t f = fb[i], r = 0;
        for (int sh = 0; sh <= 16; sh += 8)
            r |= ((((o >> sh) & 255) * a + ((f >> sh) & 255) * (255 - a)) / 255) << sh;
        fb[i] = 0xFF000000u | r;
    }
}

void menu_draw_banner(uint32_t *ov, int w, int h, const char *txt) {
    memset(ov, 0, (size_t)w * h * 4);
    Canvas c = { ov, w, h };
    int tw = text_w(txt, 2);
    rect(&c, 8, 8, tw + 12, 22, 0xC0101020); frame(&c, 8, 8, tw + 12, 22, 0xFFFFD040);
    text(&c, 14, 14, txt, 0xFFFFD040, 2);
}
