#include "platform.h"
#include "input.h"
#include "fio.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "compat.h"

/* SNES $4218 bit layout */
enum { B_B = 0x8000, B_Y = 0x4000, B_SEL = 0x2000, B_START = 0x1000, B_UP = 0x0800, B_DOWN = 0x0400,
       B_LEFT = 0x0200, B_RIGHT = 0x0100, B_A = 0x0080, B_X = 0x0040, B_L = 0x0020, B_R = 0x0010 };

static const struct { const char *name; uint16_t bit; } snes_buttons[] = {
    { "up", B_UP }, { "down", B_DOWN }, { "left", B_LEFT }, { "right", B_RIGHT },
    { "b", B_B }, { "a", B_A }, { "y", B_Y }, { "x", B_X }, { "l", B_L }, { "r", B_R },
    { "select", B_SEL }, { "start", B_START },
};
#define NBTN ((int)(sizeof snes_buttons / sizeof *snes_buttons))
#define NACT 6       /* extra actions after the SNES buttons: see act_names */

/* Controller-side sources, named by position. */
enum {
    P_SOUTH, P_EAST, P_WEST, P_NORTH, P_LSHOULDER, P_RSHOULDER, P_LTRIGGER, P_RTRIGGER,
    P_BACK, P_START, P_GUIDE, P_LSTICK, P_RSTICK, P_DPUP, P_DPDOWN, P_DPLEFT, P_DPRIGHT,
    P_LSUP, P_LSDOWN, P_LSLEFT, P_LSRIGHT, P_COUNT
};
static const char *pad_names[P_COUNT] = {
    "south", "east", "west", "north", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger",
    "back", "start", "guide", "leftstick", "rightstick", "dpup", "dpdown", "dpleft", "dpright",
    "lsup", "lsdown", "lsleft", "lsright",
};

enum { K_KEY, K_PAD, K_JOY };
typedef struct { int kind, code; } Binding;
#define MAXB 12
static const char *act_names[NACT] = { "menu", "rewind", "fast", "turbo", "macro_rec", "macro_play" };
static struct { Binding b[MAXB]; int n; } map[12], act_map[NACT];     /* act_map: indexed like act_names */

static const char *default_cfg =
    "up     = key:Up,           pad:dpup,    pad:lsup,    joy:hat-up\n"
    "down   = key:Down,         pad:dpdown,  pad:lsdown,  joy:hat-down\n"
    "left   = key:Left, key:Q,  pad:dpleft,  pad:lsleft,  pad:leftshoulder,  joy:hat-left,  joy:4\n"
    "right  = key:Right, key:W, pad:dpright, pad:lsright, pad:rightshoulder, joy:hat-right, joy:5\n"
    "b      = key:Z,            pad:south,   joy:0\n"
    "a      = key:X,            pad:east,    joy:1\n"
    "y      = key:A,            pad:west,    joy:2\n"
    "x      = key:S,            pad:north,   joy:3\n"
    "l      = key:Q,            pad:leftshoulder,  joy:4\n"
    "r      = key:W,            pad:rightshoulder, joy:5\n"
    "select = key:Right Shift,  pad:back,    joy:6\n"
    "start  = key:Return,       pad:start,   joy:7\n"
    "menu   = key:F1,           pad:guide,   pad:leftstick, pad:rightstick\n"
    "rewind = key:Backspace,    pad:lefttrigger, joy:8\n"
    "fast   = key:Tab,          pad:righttrigger, joy:9\n"
    "turbo  = key:F2\n"
    "macro_rec = key:F4\n"
    "macro_play = key:F8\n";

/* raw-joystick direction pseudo-buttons (joy:hat-up etc.) */
#define JOY_HAT_UP 1000
#define JOY_HAT_DOWN 1001
#define JOY_HAT_LEFT 1002
#define JOY_HAT_RIGHT 1003

#define trim fio_trim
static void lower(char *s) { for (; *s; s++) *s = (char)tolower((unsigned char)*s); }

static int parse_binding(const char *tok, Binding *out) {
    if (!strncmp(tok, "key:", 4)) {
        SDL_Scancode sc = SDL_GetScancodeFromName(tok + 4);
        if (sc == SDL_SCANCODE_UNKNOWN) return 0;
        *out = (Binding){ K_KEY, sc }; return 1;
    }
    char t[128]; snprintf(t, sizeof t, "%s", tok); lower(t);
    if (!strncmp(t, "pad:", 4)) {
        for (int i = 0; i < P_COUNT; i++)
            if (!strcmp(t + 4, pad_names[i])) { *out = (Binding){ K_PAD, i }; return 1; }
        return 0;
    }
    if (!strncmp(t, "joy:", 4)) {
        const char *v = t + 4;
        if (!strcmp(v, "hat-up")) { *out = (Binding){ K_JOY, JOY_HAT_UP }; return 1; }
        if (!strcmp(v, "hat-down")) { *out = (Binding){ K_JOY, JOY_HAT_DOWN }; return 1; }
        if (!strcmp(v, "hat-left")) { *out = (Binding){ K_JOY, JOY_HAT_LEFT }; return 1; }
        if (!strcmp(v, "hat-right")) { *out = (Binding){ K_JOY, JOY_HAT_RIGHT }; return 1; }
        char *end; long n = strtol(v, &end, 10);
        if (end == v || *end || n < 0 || n > 255) return 0;
        *out = (Binding){ K_JOY, (int)n }; return 1;
    }
    return 0;
}

/* Parse config text into 'map', replacing the bindings of every button it mentions. */
static int parse_cfg(char *text, const char *what) {
    int seen[12 + NACT] = {0}, lineno = 0;
    char *save1 = NULL;
    for (char *line = strtok_r(text, "\n", &save1); line; line = strtok_r(NULL, "\n", &save1)) {
        lineno++;
        char *hash = strchr(line, '#'); if (hash) *hash = 0;
        trim(line);
        if (!*line) continue;
        char *eq = strchr(line, '=');
        if (!eq) { fprintf(stderr, "%s:%d: expected 'button = binding, ...'\n", what, lineno); continue; }
        *eq = 0;
        char name[32]; snprintf(name, sizeof name, "%s", line); trim(name); lower(name);
        int bi = -1, act = 0;
        for (int i = 0; i < NACT; i++) if (!strcmp(name, act_names[i])) act = 12 + i;
        for (int i = 0; i < NBTN; i++) if (!strcmp(name, snes_buttons[i].name)) bi = i;
        if (bi < 0 && !act) { fprintf(stderr, "%s:%d: unknown SNES button '%s'\n", what, lineno, name); continue; }
        if (act) bi = act;
        if (!seen[bi]) { (bi >= 12 ? &act_map[bi - 12] : &map[bi])->n = 0; seen[bi] = 1; }
        char *save2 = NULL;
        for (char *tok = strtok_r(eq + 1, ",", &save2); tok; tok = strtok_r(NULL, ",", &save2)) {
            char b[96]; snprintf(b, sizeof b, "%s", tok); trim(b);
            if (!*b) continue;
            Binding bd;
            if (!parse_binding(b, &bd)) { fprintf(stderr, "%s:%d: bad binding '%s'\n", what, lineno, b); continue; }
            if (bi >= 12) { if (act_map[bi - 12].n < MAXB) act_map[bi - 12].b[act_map[bi - 12].n++] = bd; }
            else if (map[bi].n < MAXB) map[bi].b[map[bi].n++] = bd;
        }
    }
    return 1;
}

static void default_path(char *out, size_t n) {
    platform_config_path(out, n, "input.cfg");
}

static char cfg_used[1024];
static SDL_GameController *gc;
static SDL_Joystick *joy;
static SDL_JoystickID dev_id = -1;

int input_pad_present(void) { return gc != NULL || joy != NULL; }

static void device_open(void) {
    if (gc || joy) return;
#ifdef __ANDROID__
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        SDL_Log("joystick %d: '%s' controller=%d", i, SDL_JoystickNameForIndex(i), SDL_IsGameController(i));
#endif
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) {
            gc = SDL_GameControllerOpen(i);
            if (gc) { dev_id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc)); return; }
        }
    for (int i = 0; i < SDL_NumJoysticks(); i++) {     /* no mapping for it: use the raw joystick */
        joy = SDL_JoystickOpen(i);
        if (joy) { dev_id = SDL_JoystickInstanceID(joy); return; }
    }
}

int input_init(const char *path) {
    char *d = strdup(default_cfg);
    memset(map, 0, sizeof map); memset(act_map, 0, sizeof act_map);
    parse_cfg(d, "built-in defaults");
    free(d);
    char def[1024], *p = (char *)path;
    int loaded = 0;
    if (!p) { default_path(def, sizeof def); p = def; }
    snprintf(cfg_used, sizeof cfg_used, "%s", p);
    size_t n; char *t = (char *)fio_read_all(p, &n);
    if (t) {
        parse_cfg(t, p); loaded = 1;
        free(t);
        {   /* An older default for the menu button (F1, Home, right-stick click) gets the left-stick click too. */
            typeof(act_map[0]) *m = &act_map[ACT_MENU];
            if (m->n == 3 && m->b[0].kind == K_KEY && m->b[0].code == SDL_SCANCODE_F1 && m->b[1].kind == K_PAD && m->b[1].code == P_GUIDE
                && m->b[2].kind == K_PAD && m->b[2].code == P_RSTICK)
                m->b[m->n++] = (Binding){ K_PAD, P_LSTICK };
        }
        fprintf(stderr, "input: loaded %s\n", p);
    } else if (path) {
        fprintf(stderr, "input: cannot read %s (using defaults)\n", path);
    }
    device_open();
    return loaded;
}

void input_dump_defaults(FILE *out) {
    fprintf(out, "# Super Punch-Out!! input bindings. Save as ~/.config/spo/input.cfg (or pass --input-config FILE).\n"
                 "# One SNES button per line; a button listed here replaces its default bindings.\n"
                 "# SNES buttons: up down left right b a y x l r select start\n"
                 "# Bindings:     key:<SDL key name> | pad:<position name> | joy:<raw button number>\n"
                 "# pad names:    south east west north leftshoulder rightshoulder lefttrigger righttrigger\n"
                 "#               back start guide leftstick rightstick dpup dpdown dpleft dpright\n"
                 "#               lsup lsdown lsleft lsright   (south/east/west/north = face diamond, any pad layout)\n"
                 "# joy: is only used for controllers SDL has no mapping for (see --list-pads).\n\n%s", default_cfg);
}

static int face_mode;      /* 0 auto, 1 swapped, 2 normal (the FACE_* values in settings.h) */
void input_set_face_mode(int mode) { face_mode = mode; }

static int pad_source(int src) {
    if (!gc) return 0;
    SDL_GameControllerType t = SDL_GameControllerGetType(gc);
    int nin = t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO
#ifdef SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR
        || t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR
#endif
        ;
    if (face_mode == 1) nin = 1;
    else if (face_mode == 2) nin = 0;
    else if (!nin) {                                  /* Retroid handhelds label their buttons Nintendo-style but SDL has no entry for them */
        const char *nm = SDL_GameControllerName(gc);
        nin = nm && strstr(nm, "Retroid") != NULL;
    }
    /* Nintendo-style pads are reported by printed label, so their A/B and X/Y are swapped
       relative to the physical position the names above refer to. */
    #define BTN(b) SDL_GameControllerGetButton(gc, b)
    #define AX(a) SDL_GameControllerGetAxis(gc, a)
    switch (src) {
    case P_SOUTH: return BTN(nin ? SDL_CONTROLLER_BUTTON_B : SDL_CONTROLLER_BUTTON_A);
    case P_EAST: return BTN(nin ? SDL_CONTROLLER_BUTTON_A : SDL_CONTROLLER_BUTTON_B);
    case P_WEST: return BTN(nin ? SDL_CONTROLLER_BUTTON_Y : SDL_CONTROLLER_BUTTON_X);
    case P_NORTH: return BTN(nin ? SDL_CONTROLLER_BUTTON_X : SDL_CONTROLLER_BUTTON_Y);
    case P_LSHOULDER: return BTN(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    case P_RSHOULDER: return BTN(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    case P_LTRIGGER: return AX(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000;
    case P_RTRIGGER: return AX(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000;
    case P_BACK: return BTN(SDL_CONTROLLER_BUTTON_BACK);
    case P_START: return BTN(SDL_CONTROLLER_BUTTON_START);
    case P_GUIDE: return BTN(SDL_CONTROLLER_BUTTON_GUIDE);
    case P_LSTICK: return BTN(SDL_CONTROLLER_BUTTON_LEFTSTICK);
    case P_RSTICK: return BTN(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
    case P_DPUP: return BTN(SDL_CONTROLLER_BUTTON_DPAD_UP);
    case P_DPDOWN: return BTN(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    case P_DPLEFT: return BTN(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    case P_DPRIGHT: return BTN(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    case P_LSUP: return AX(SDL_CONTROLLER_AXIS_LEFTY) < -16000;
    case P_LSDOWN: return AX(SDL_CONTROLLER_AXIS_LEFTY) > 16000;
    case P_LSLEFT: return AX(SDL_CONTROLLER_AXIS_LEFTX) < -16000;
    case P_LSRIGHT: return AX(SDL_CONTROLLER_AXIS_LEFTX) > 16000;
    }
    return 0;
}

static int joy_source(int code) {
    if (!joy) return 0;
    if (code < 1000) return code < SDL_JoystickNumButtons(joy) && SDL_JoystickGetButton(joy, code);
    int hat = SDL_JoystickNumHats(joy) ? SDL_JoystickGetHat(joy, 0) : 0;
    int ax = SDL_JoystickNumAxes(joy) > 0 ? SDL_JoystickGetAxis(joy, 0) : 0;
    int ay = SDL_JoystickNumAxes(joy) > 1 ? SDL_JoystickGetAxis(joy, 1) : 0;
    switch (code) {
    case JOY_HAT_UP: return (hat & SDL_HAT_UP) || ay < -16000;
    case JOY_HAT_DOWN: return (hat & SDL_HAT_DOWN) || ay > 16000;
    case JOY_HAT_LEFT: return (hat & SDL_HAT_LEFT) || ax < -16000;
    case JOY_HAT_RIGHT: return (hat & SDL_HAT_RIGHT) || ax > 16000;
    }
    return 0;
}

uint16_t input_poll(void) {
    const uint8_t *k = SDL_GetKeyboardState(NULL);
    uint16_t m = 0;
    for (int i = 0; i < NBTN; i++)
        for (int j = 0; j < map[i].n; j++) {
            Binding b = map[i].b[j];
            int on = b.kind == K_KEY ? k[b.code] : b.kind == K_PAD ? pad_source(b.code) : joy_source(b.code);
            if (on) { m |= snes_buttons[i].bit; break; }
        }
    return m;
}

static int act_held(int a) {
    const uint8_t *k = SDL_GetKeyboardState(NULL);
    for (int j = 0; j < act_map[a].n; j++) {
        Binding b = act_map[a].b[j];
        if (b.kind == K_KEY ? k[b.code] : b.kind == K_PAD ? pad_source(b.code) : joy_source(b.code)) return 1;
    }
    return 0;
}
int input_action_held(int a) { return a >= 0 && a < NACT ? act_held(a) : 0; }
int input_menu_held(void) { return act_held(0); }
int input_rewind_held(void) { return act_held(1); }
int input_fast_held(void) { return act_held(2); }

void input_device_event(const SDL_Event *e) {
    if (e->type == SDL_JOYDEVICEADDED) device_open();
    else if (e->type == SDL_JOYDEVICEREMOVED && e->jdevice.which == dev_id) {
        if (gc) SDL_GameControllerClose(gc);
        if (joy) SDL_JoystickClose(joy);
        gc = NULL; joy = NULL; dev_id = -1;
        device_open();
    }
}

void input_shutdown(void) {
    if (gc) SDL_GameControllerClose(gc);
    if (joy) SDL_JoystickClose(joy);
    gc = NULL; joy = NULL;
}

static const char *type_name(SDL_GameControllerType t) {
    switch (t) {
    case SDL_CONTROLLER_TYPE_XBOX360: return "Xbox 360";
    case SDL_CONTROLLER_TYPE_XBOXONE: return "Xbox One";
    case SDL_CONTROLLER_TYPE_PS3: return "PS3";
    case SDL_CONTROLLER_TYPE_PS4: return "PS4";
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: return "Nintendo Switch Pro";
    case SDL_CONTROLLER_TYPE_PS5: return "PS5";
    case SDL_CONTROLLER_TYPE_VIRTUAL: return "virtual";
    default: return "generic/unknown";
    }
}

void input_list_pads(void) {
    int n = SDL_NumJoysticks();
    printf("%d joystick(s) detected\n", n);
    for (int i = 0; i < n; i++) {
        char guid[64];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i), guid, sizeof guid);
        int is_gc = SDL_IsGameController(i);
        printf("  [%d] %s\n      guid: %s\n      %s", i, SDL_JoystickNameForIndex(i) ? SDL_JoystickNameForIndex(i) : "(unnamed)", guid,
               is_gc ? "recognised as a game controller" : "no SDL mapping: will be used as a raw joystick (joy:N bindings)");
        if (is_gc) printf(" (%s)", type_name(SDL_GameControllerTypeForIndex(i)));
        SDL_Joystick *j = SDL_JoystickOpen(i);
        if (j) {
            printf("\n      %d buttons, %d axes, %d hats", SDL_JoystickNumButtons(j), SDL_JoystickNumAxes(j), SDL_JoystickNumHats(j));
            SDL_JoystickClose(j);
        }
        printf("\n");
    }
    if (!n) printf("  (none: check the controller is connected, and for Bluetooth that it is bonded, not just paired)\n");
}


/* ---------------------------------------------------------------- rebinding */

int input_button_count(void) { return NBTN + NACT; }
const char *input_button_name(int i) { return i < NBTN ? snes_buttons[i].name : act_names[i - NBTN]; }

static void *slot(int i) { return i < NBTN ? (void *)&map[i] : (void *)&act_map[i - NBTN]; }
typedef struct { Binding b[MAXB]; int n; } BindList;

static void binding_text(Binding b, char *out, size_t n) {
    if (b.kind == K_KEY) snprintf(out, n, "key:%s", SDL_GetScancodeName((SDL_Scancode)b.code));
    else if (b.kind == K_PAD) snprintf(out, n, "pad:%s", pad_names[b.code]);
    else if (b.code == JOY_HAT_UP) snprintf(out, n, "joy:hat-up");
    else if (b.code == JOY_HAT_DOWN) snprintf(out, n, "joy:hat-down");
    else if (b.code == JOY_HAT_LEFT) snprintf(out, n, "joy:hat-left");
    else if (b.code == JOY_HAT_RIGHT) snprintf(out, n, "joy:hat-right");
    else snprintf(out, n, "joy:%d", b.code);
}

static void save_config(void) {
    if (!cfg_used[0]) return;
    FILE *f = fio_create(cfg_used);
    if (!f) { fprintf(stderr, "input: cannot write %s\n", cfg_used); return; }
    fprintf(f, "# Super Punch-Out!! input bindings (written by the in-game controls screen).\n"
               "# See build/port/spo --dump-input-config for the full list of names.\n\n");
    for (int i = 0; i < NBTN + NACT; i++) {
        BindList *l = slot(i);
        fprintf(f, "%-10s = ", input_button_name(i));
        for (int j = 0; j < l->n; j++) { char t[64]; binding_text(l->b[j], t, sizeof t); fprintf(f, "%s%s", j ? ", " : "", t); }
        fprintf(f, "\n");
    }
    if (!fio_commit(f, cfg_used)) fprintf(stderr, "input: cannot write %s\n", cfg_used);
}

void input_binding_summary(int i, char *key, size_t nk, char *pad, size_t np) {
    BindList *l = slot(i);
    key[0] = pad[0] = 0;
    for (int j = 0; j < l->n; j++) {
        Binding b = l->b[j];
        /* show only the gamepad bindings that apply to the connected device (mapped pad: pad:, raw joystick: joy:) */
        if (b.kind == K_JOY && !(joy && !gc)) continue;
        if (b.kind == K_PAD && joy && !gc) continue;
        char t[40];
        if (b.kind == K_KEY) snprintf(t, sizeof t, "%s", SDL_GetScancodeName((SDL_Scancode)b.code));
        else if (b.kind == K_PAD) snprintf(t, sizeof t, "%s", pad_names[b.code]);
        else if (b.code >= 1000) snprintf(t, sizeof t, "hat %s", b.code == JOY_HAT_UP ? "up" : b.code == JOY_HAT_DOWN ? "down" : b.code == JOY_HAT_LEFT ? "left" : "right");
        else snprintf(t, sizeof t, "button %d", b.code);
        char *dst = b.kind == K_KEY ? key : pad; size_t cap = b.kind == K_KEY ? nk : np;
        size_t used = strlen(dst);
        if (used + strlen(t) + 2 < cap) { if (used) strcat(dst, "/"); strcat(dst, t); }
    }
}

static uint8_t cap_key[SDL_NUM_SCANCODES], cap_pad[P_COUNT], cap_joy[300];
static int cap_dirs[4];

static void capture_state(int *any_held) {
    const uint8_t *k = SDL_GetKeyboardState(NULL);
    memcpy(cap_key, k, sizeof cap_key);
    for (int i = 0; i < P_COUNT; i++) cap_pad[i] = (uint8_t)pad_source(i);
    for (int i = 0; i < 256; i++) cap_joy[i] = (uint8_t)joy_source(i);
    for (int i = 0; i < 4; i++) cap_dirs[i] = joy_source(JOY_HAT_UP + i);
    (void)any_held;
}
void input_capture_begin(void) { capture_state(NULL); }

/* replace all bindings of one kind in a button's list with a single new one */
static void bind_replace(int button, int kind_a, int kind_b, Binding nb, int add) {
    BindList *l = slot(button), out = { { {0} }, 0 };
    if (add) {                                        /* keep everything, just add (once) */
        for (int j = 0; j < l->n; j++) if (l->b[j].kind == nb.kind && l->b[j].code == nb.code) return;
        if (l->n < MAXB) l->b[l->n++] = nb;
        return;
    }
    for (int j = 0; j < l->n; j++) if (l->b[j].kind != kind_a && l->b[j].kind != kind_b) out.b[out.n++] = l->b[j];
    if (out.n < MAXB) out.b[out.n++] = nb;
    *l = out;
}

int input_capture_poll(int button, int add) {
    const uint8_t *k = SDL_GetKeyboardState(NULL);
    int hit = 0;
    for (int sc = 1; sc < SDL_NUM_SCANCODES && !hit; sc++) {
        int now = k[sc], was = cap_key[sc];
        cap_key[sc] = (uint8_t)now;
        if (now && !was) {
            if (sc == SDL_SCANCODE_ESCAPE) return -1;
            bind_replace(button, K_KEY, K_KEY, (Binding){ K_KEY, sc }, add);
            hit = 1;
        }
    }
    if (!hit && gc) {
        for (int i = 0; i < P_COUNT && !hit; i++) {
            int now = pad_source(i), was = cap_pad[i];
            cap_pad[i] = (uint8_t)now;
            if (now && !was) { bind_replace(button, K_PAD, K_JOY, (Binding){ K_PAD, i }, add); hit = 1; }
        }
    } else if (!hit && joy) {
        for (int i = 0; i < 256 && !hit; i++) {
            int now = joy_source(i), was = cap_joy[i];
            cap_joy[i] = (uint8_t)now;
            if (now && !was) { bind_replace(button, K_PAD, K_JOY, (Binding){ K_JOY, i }, add); hit = 1; }
        }
        for (int d = 0; d < 4 && !hit; d++) {
            int now = joy_source(JOY_HAT_UP + d), was = cap_dirs[d];
            cap_dirs[d] = now;
            if (now && !was) { bind_replace(button, K_PAD, K_JOY, (Binding){ K_JOY, JOY_HAT_UP + d }, add); hit = 1; }
        }
    }
    if (hit) save_config();
    return hit;
}

void input_reset_bindings(void) {
    char *d = strdup(default_cfg);
    memset(map, 0, sizeof map); memset(act_map, 0, sizeof act_map);
    parse_cfg(d, "built-in defaults");
    free(d);
    save_config();
}
