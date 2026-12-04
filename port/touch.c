#include "touch.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "font5x7.h"
#include "settings.h"             /* only the TOUCH_* constants */

#define MAXF 10
#define SHOW_MS 10000                    /* with a gamepad attached, the controls stay this long after the last touch */

typedef struct { int down; SDL_FingerID id; float x, y; int on_dpad; SDL_Keycode action; } Finger;   /* x, y in 0..1 of the window */
static Finger fin[MAXF];
static int out_w = 1920, out_h = 1080, show_default, ever_touched, pic_bottom;   /* pic_bottom: where the picture ends (portrait layout) */
static Uint32 last_touch;
static int size_set;                     /* touch_set_size() has been called with a real size (see touch_draw) */
static int mode = TOUCH_AUTO, pad_now;   /* the touch_controls setting; a gamepad is attached right now */
static int menu_is_open;               /* the options menu is up: save / load state are not offered then */

/* ---- layout, in window pixels (everything scales with the window height) ---- */
typedef struct { float cx, cy, r; } Circle;
typedef struct { float x, y, w, h; } Rect;
typedef struct {
    Circle dpad;                         /* the D-pad's outer radius */
    Circle face[4];                      /* Y (west), X (north), B (south), A (east) */
    float face_hit;                      /* how far from a face button's centre still counts as pressing it */
    Rect l, r, start, select;
    Circle rew, ff, sav, lod, menu;
} Layout;
static Layout L;
enum { FY, FX, FB, FA };
static const uint16_t face_bit[4] = { 0x4000, 0x0040, 0x8000, 0x0080 };
static const char face_label[4] = { 'Y', 'X', 'B', 'A' };

/* Portrait: the picture sits at the top and everything else below it, close to the thumbs. All sizes scale with the
   window width. The L / R dodge buttons sit just above the D-pad and face buttons, the small buttons right under the
   picture. */
static void layout_portrait(void) {
    float w = (float)out_w, h = (float)out_h, u = w;
    float row = h - 0.10f * u - 0.085f * u;                       /* Start / Select row, above the gesture bar */
    float cy = row - 0.05f * u - 0.22f * u;                       /* centre line of the D-pad and the face buttons */
    L.dpad = (Circle){ 0.27f * u, cy, 0.215f * u };
    float fcx = w - 0.27f * u, d = 0.125f * u, br = 0.09f * u;
    L.face[FY] = (Circle){ fcx - d, cy, br };
    L.face[FX] = (Circle){ fcx, cy - d, br };
    L.face[FB] = (Circle){ fcx, cy + d, br };
    L.face[FA] = (Circle){ fcx + d, cy, br };
    L.face_hit = 0.125f * u;
    float lw = 0.42f * u, lh = 0.15f * u, ly = cy - 0.22f * u - 0.05f * u - lh;
    L.l = (Rect){ 0.05f * u, ly, lw, lh };
    L.r = (Rect){ w - 0.05f * u - lw, ly, lw, lh };
    float sw = 0.22f * u, sh = 0.085f * u;
    L.select = (Rect){ w * 0.5f - 0.02f * u - sw, row, sw, sh };
    L.start = (Rect){ w * 0.5f + 0.02f * u, row, sw, sh };
    float ur = 0.05f * u, gap = 0.15f * u, uy = (float)pic_bottom + 0.09f * u, c0 = w * 0.5f - 2 * gap;
    L.rew = (Circle){ c0, uy, ur };
    L.ff = (Circle){ c0 + gap, uy, ur };
    L.sav = (Circle){ c0 + 2 * gap, uy, ur };
    L.lod = (Circle){ c0 + 3 * gap, uy, ur };
    L.menu = (Circle){ c0 + 4 * gap, uy, ur };
}

static void layout(void) {
    if (out_h > out_w) { layout_portrait(); return; }
    float w = (float)out_w, h = (float)out_h;
    float fcy = 0.67f * h;                                          /* centre line of the face buttons */
    L.dpad = (Circle){ 0.30f * h, fcy + 0.004f * h, 0.24f * h };    /* the D-pad looks level with them a few pixels lower than exact */
    float fcx = w - 0.30f * h, d = 0.155f * h, br = 0.105f * h;
    L.face[FY] = (Circle){ fcx - d, fcy, br };
    L.face[FX] = (Circle){ fcx, fcy - d, br };
    L.face[FB] = (Circle){ fcx, fcy + d, br };
    L.face[FA] = (Circle){ fcx + d, fcy, br };
    L.face_hit = 0.145f * h;
    float lw = 0.40f * h, lh = 0.19f * h, m = 0.03f * h;
    L.l = (Rect){ m, m, lw, lh };
    L.r = (Rect){ w - m - lw, m, lw, lh };
    float sw = 0.20f * h, sh = 0.075f * h;
    L.select = (Rect){ w * 0.5f - 0.02f * h - sw, h - 0.03f * h - sh, sw, sh };
    L.start = (Rect){ w * 0.5f + 0.02f * h, h - 0.03f * h - sh, sw, sh };
    float ur = 0.048f * h, gap = 0.125f * h, uy = 0.075f * h, c0 = w * 0.5f - 2 * gap;
    L.rew = (Circle){ c0, uy, ur };
    L.ff = (Circle){ c0 + gap, uy, ur };
    L.sav = (Circle){ c0 + 2 * gap, uy, ur };
    L.lod = (Circle){ c0 + 3 * gap, uy, ur };
    L.menu = (Circle){ c0 + 4 * gap, uy, ur };
}

static int in_circle(const Circle *c, float x, float y, float extra) {
    float dx = x - c->cx, dy = y - c->cy, r = c->r + extra;
    return dx * dx + dy * dy <= r * r;
}
static int in_rect(const Rect *r, float x, float y) { return x >= r->x && x <= r->x + r->w && y >= r->y && y <= r->y + r->h; }

void touch_init(int show_by_default) {
    show_default = show_by_default;
    memset(fin, 0, sizeof fin);
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");      /* finger events only: no fake mouse clicks */
    layout();
}

/* Forget every finger. Called when the window loses focus or the app goes to the background: SDL never sends the
   FINGERUP for a finger that was down at that moment, so without this the buttons would stay held. */
void touch_reset(void) { memset(fin, 0, sizeof fin); }
void touch_set_menu_open(int open) { menu_is_open = open; }
void touch_set_mode(int m) { mode = m; if (m == TOUCH_OFF) memset(fin, 0, sizeof fin); }
void touch_set_gamepad(int present) { pad_now = present; }
/* Off means off during play. The one exception is the options menu with no gamepad attached: a phone-only player who
   turned the controls off must be able to turn them back on. */
static int usable(void) { return mode != TOUCH_OFF || (menu_is_open && !pad_now); }

int touch_active_layout(void) { return show_default || ever_touched; }
int touch_portrait(void) { return out_h > out_w; }
void touch_set_picture_bottom(int y) { if (y != pic_bottom) { pic_bottom = y; layout(); } }

void touch_set_size(int w, int h) {
    if (w > 0 && h > 0) size_set = 1;
    if (w > 0 && h > 0 && (w != out_w || h != out_h)) { out_w = w; out_h = h; layout(); }
}

static void push_key(SDL_Keycode k) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_KEYDOWN;
    e.key.state = SDL_PRESSED;
    e.key.keysym.sym = k;
    e.key.keysym.scancode = SDL_GetScancodeFromKey(k);
    SDL_PushEvent(&e);
}

int touch_event(const SDL_Event *e) {
    if (e->type != SDL_FINGERDOWN && e->type != SDL_FINGERMOTION && e->type != SDL_FINGERUP) return 0;
    if (!usable()) { memset(fin, 0, sizeof fin); return 1; }      /* swallowed: no button, and nothing else reads a finger */
    ever_touched = 1;
    last_touch = SDL_GetTicks();
    const SDL_TouchFingerEvent *t = &e->tfinger;
    float px = t->x * out_w, py = t->y * out_h;
    int slot = -1;
    for (int i = 0; i < MAXF; i++) if (fin[i].down && fin[i].id == t->fingerId) { slot = i; break; }
    if (e->type == SDL_FINGERUP) {
        if (slot >= 0) {
            /* Save, load and menu act when the finger lifts while still on the button, so a stray touch that slides away
               (or lands there by accident while playing) does nothing. Save and load are ignored while the menu is open. */
            SDL_Keycode a = fin[slot].action;
            if (a) {
                const Circle *c = a == SDLK_F5 ? &L.sav : a == SDLK_F9 ? &L.lod : &L.menu;
                if (in_circle(c, px, py, 0.02f * fminf((float)out_w, (float)out_h)) && (a == SDLK_AC_BACK || !menu_is_open)) push_key(a);
            }
            fin[slot].down = 0;
        }
        return 1;
    }
    if (slot < 0) {
        if (e->type == SDL_FINGERMOTION) return 1;
        for (int i = 0; i < MAXF; i++) if (!fin[i].down) { slot = i; break; }
        if (slot < 0) return 1;
        fin[slot] = (Finger){ 1, t->fingerId, t->x, t->y, 0, 0 };
        if (in_circle(&L.dpad, px, py, (out_h > out_w ? 0.04f : 0.08f) * fminf((float)out_w, (float)out_h))) fin[slot].on_dpad = 1;
        else if (in_circle(&L.sav, px, py, 0.02f * fminf((float)out_w, (float)out_h))) fin[slot].action = SDLK_F5;
        else if (in_circle(&L.lod, px, py, 0.02f * fminf((float)out_w, (float)out_h))) fin[slot].action = SDLK_F9;
        else if (in_circle(&L.menu, px, py, 0.02f * fminf((float)out_w, (float)out_h))) fin[slot].action = SDLK_AC_BACK;
        return 1;
    }
    fin[slot].x = t->x; fin[slot].y = t->y;
    return 1;
}

static uint16_t dpad_mask(float px, float py) {
    float dx = px - L.dpad.cx, dy = py - L.dpad.cy, len = sqrtf(dx * dx + dy * dy);
    if (len < 0.16f * L.dpad.r) return 0;               /* dead centre */
    uint16_t m = 0;
    if (dx > 0.38f * len) m |= 0x0100;
    if (dx < -0.38f * len) m |= 0x0200;
    if (dy > 0.38f * len) m |= 0x0400;
    if (dy < -0.38f * len) m |= 0x0800;
    return m;
}

uint16_t touch_buttons(void) {
    uint16_t m = 0;
    for (int i = 0; i < MAXF; i++) {
        if (!fin[i].down) continue;
        float px = fin[i].x * out_w, py = fin[i].y * out_h;
        if (fin[i].on_dpad) { m |= dpad_mask(px, py); continue; }
        for (int b = 0; b < 4; b++) if (in_circle(&L.face[b], px, py, L.face_hit - L.face[b].r)) m |= face_bit[b];
        if (in_rect(&L.l, px, py)) m |= 0x0020;
        if (in_rect(&L.r, px, py)) m |= 0x0010;
        if (in_rect(&L.start, px, py)) m |= 0x1000;
        if (in_rect(&L.select, px, py)) m |= 0x2000;
    }
    return m;
}

static int held_circle(const Circle *c) {
    for (int i = 0; i < MAXF; i++)
        if (fin[i].down && !fin[i].on_dpad && in_circle(c, fin[i].x * out_w, fin[i].y * out_h, 0.02f * fminf((float)out_w, (float)out_h))) return 1;
    return 0;
}
int touch_fast_held(void) { return held_circle(&L.ff); }
int touch_rewind_held(void) { return held_circle(&L.rew); }

int touch_visible(int gamepad, int menu_open) {
    if (mode == TOUCH_OFF) return menu_open && !gamepad && show_default;
    if (!show_default && !ever_touched) return 0;
    if (!gamepad || mode == TOUCH_ON) return 1;
    return ever_touched && SDL_GetTicks() - last_touch < SHOW_MS;
}

/* ---- drawing ---- */
static SDL_Renderer *R;
static void color(Uint8 r, Uint8 g, Uint8 b, Uint8 a) { SDL_SetRenderDrawColor(R, r, g, b, a); }

/* A filled pie slice from angle a0 to a1 (radians, y down); a full disc is 0 .. 2*pi. */
static void arc(float cx, float cy, float rad, float a0, float a1, SDL_Color c) {
    enum { N = 24 };
    SDL_Vertex v[N + 2]; int idx[N * 3];
    v[0].position = (SDL_FPoint){ cx, cy }; v[0].color = c; v[0].tex_coord = (SDL_FPoint){ 0, 0 };
    for (int i = 0; i <= N; i++) {
        float a = a0 + (a1 - a0) * (float)i / N;
        v[i + 1].position = (SDL_FPoint){ cx + cosf(a) * rad, cy + sinf(a) * rad };
        v[i + 1].color = c; v[i + 1].tex_coord = (SDL_FPoint){ 0, 0 };
    }
    for (int i = 0; i < N; i++) { idx[i * 3] = 0; idx[i * 3 + 1] = i + 1; idx[i * 3 + 2] = i + 2; }
    SDL_RenderGeometry(R, NULL, v, N + 2, idx, N * 3);
}
static void disc(float cx, float cy, float rad, SDL_Color c) { arc(cx, cy, rad, 0, 6.2831853f, c); }

static void frect(float x, float y, float w, float h, SDL_Color c) {
    SDL_FRect q = { x, y, w, h };
    color(c.r, c.g, c.b, c.a);
    SDL_RenderFillRectF(R, &q);
}

/* A rectangle with round ends. The three parts do not overlap, so translucent colours stay even. */
static void pill(const Rect *r, SDL_Color c) {
    const float PI = 3.14159265f, rad = r->h * 0.5f;
    frect(r->x + rad, r->y, r->w - 2 * rad, r->h, c);
    arc(r->x + rad, r->y + rad, rad, PI * 0.5f, PI * 1.5f, c);
    arc(r->x + r->w - rad, r->y + rad, rad, -PI * 0.5f, PI * 0.5f, c);
}

/* A plus sign made of three non-overlapping rectangles: the horizontal bar and the two vertical stubs. */
static void plus(float cx, float cy, float len, float arm, SDL_Color c) {
    frect(cx - len, cy - arm, 2 * len, 2 * arm, c);
    frect(cx - arm, cy - len, 2 * arm, len - arm, c);
    frect(cx - arm, cy + arm, 2 * arm, len - arm, c);
}

static void text(const char *s, float cx, float cy, float maxw, float maxh, SDL_Color c) {
    int n = (int)strlen(s);
    if (!n) return;
    int sc = (int)fminf(maxw / (n * 6 - 1), maxh / 7);
    if (sc < 1) sc = 1;
    float x0 = cx - (n * 6 - 1) * sc * 0.5f, y0 = cy - 7 * sc * 0.5f;
    color(c.r, c.g, c.b, c.a);
    for (int i = 0; i < n; i++)
        for (unsigned g = 0; g < sizeof font5x7 / sizeof *font5x7; g++) {
            if (font5x7[g].ch != s[i]) continue;
            for (int row = 0; row < 7; row++)
                for (int b = 0; b < 5; b++)
                    if (font5x7[g].rows[row] & (1 << (4 - b))) {
                        SDL_FRect q = { x0 + (i * 6 + b) * sc, y0 + row * sc, (float)sc, (float)sc };
                        SDL_RenderFillRectF(R, &q);
                    }
        }
}

static void button_circle(const Circle *c, int pressed, const char *label) {
    SDL_Color ring = { 255, 255, 255, pressed ? 190 : 90 };
    SDL_Color fill = pressed ? (SDL_Color){ 255, 255, 255, 120 } : (SDL_Color){ 0, 0, 0, 70 };
    disc(c->cx, c->cy, c->r, ring);
    disc(c->cx, c->cy, c->r * 0.90f, fill);
    text(label, c->cx, c->cy, c->r * 1.3f, c->r * 0.95f, (SDL_Color){ 255, 255, 255, pressed ? 255 : 170 });
}
static void button_pill(const Rect *r, int pressed, const char *label) {
    Rect inner = { r->x + r->h * 0.07f, r->y + r->h * 0.07f, r->w - r->h * 0.14f, r->h * 0.86f };
    pill(r, (SDL_Color){ 255, 255, 255, pressed ? 190 : 90 });
    pill(&inner, pressed ? (SDL_Color){ 255, 255, 255, 120 } : (SDL_Color){ 0, 0, 0, 70 });
    text(label, r->x + r->w * 0.5f, r->y + r->h * 0.5f, r->w * 0.6f, r->h * 0.5f, (SDL_Color){ 255, 255, 255, pressed ? 255 : 170 });
}

void touch_draw(SDL_Renderer *rr, int gamepad, int menu_open) {
    static int warned;
    if (!size_set && !warned) {      /* the layout would be for the default 1920x1080 window, wrong on every other screen */
        warned = 1; fprintf(stderr, "touch: size never set, call touch_set_size() every frame\n");
    }
    if (!touch_visible(gamepad, menu_open)) return;
    R = rr;
    SDL_BlendMode old; SDL_GetRenderDrawBlendMode(R, &old);
    Uint8 or_, og, ob, oa; SDL_GetRenderDrawColor(R, &or_, &og, &ob, &oa);       /* the caller's next SDL_RenderClear uses it */
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    uint16_t held = touch_buttons();

    /* D-pad: a ring, a plus-shaped body, and the pressed directions lit */
    const Circle *d = &L.dpad;
    disc(d->cx, d->cy, d->r, (SDL_Color){ 255, 255, 255, 60 });
    disc(d->cx, d->cy, d->r * 0.96f, (SDL_Color){ 0, 0, 0, 55 });
    float arm = d->r * 0.34f, len = d->r * 0.86f;
    plus(d->cx, d->cy, len, arm, (SDL_Color){ 255, 255, 255, 80 });
    float in = arm * 0.82f, ilen = len - arm * 0.18f;
    plus(d->cx, d->cy, ilen, in, (SDL_Color){ 0, 0, 0, 60 });
    color(255, 255, 255, 140);
    if (held & 0x0800) { SDL_FRect q = { d->cx - in, d->cy - ilen, 2 * in, ilen - in * 0.2f }; SDL_RenderFillRectF(R, &q); }
    if (held & 0x0400) { SDL_FRect q = { d->cx - in, d->cy + in * 0.2f, 2 * in, ilen - in * 0.2f }; SDL_RenderFillRectF(R, &q); }
    if (held & 0x0200) { SDL_FRect q = { d->cx - ilen, d->cy - in, ilen - in * 0.2f, 2 * in }; SDL_RenderFillRectF(R, &q); }
    if (held & 0x0100) { SDL_FRect q = { d->cx + in * 0.2f, d->cy - in, ilen - in * 0.2f, 2 * in }; SDL_RenderFillRectF(R, &q); }

    for (int b = 0; b < 4; b++) { char s[2] = { face_label[b], 0 }; button_circle(&L.face[b], (held & face_bit[b]) != 0, s); }
    button_pill(&L.l, (held & 0x0020) != 0, "L");
    button_pill(&L.r, (held & 0x0010) != 0, "R");
    button_pill(&L.select, (held & 0x2000) != 0, "SELECT");
    button_pill(&L.start, (held & 0x1000) != 0, "START");
    button_circle(&L.rew, touch_rewind_held(), "<<");
    button_circle(&L.ff, touch_fast_held(), ">>");
    button_circle(&L.sav, 0, "SAVE");
    button_circle(&L.lod, 0, "LOAD");
    button_circle(&L.menu, 0, "MENU");
    SDL_SetRenderDrawBlendMode(R, old);
    SDL_SetRenderDrawColor(R, or_, og, ob, oa);
}
