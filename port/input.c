#include "input.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* SNES $4218 bit layout */
enum { B_B = 0x8000, B_Y = 0x4000, B_SEL = 0x2000, B_START = 0x1000, B_UP = 0x0800, B_DOWN = 0x0400,
       B_LEFT = 0x0200, B_RIGHT = 0x0100, B_A = 0x0080, B_X = 0x0040, B_L = 0x0020, B_R = 0x0010 };

static const struct { const char *name; uint16_t bit; } snes_buttons[] = {
    { "up", B_UP }, { "down", B_DOWN }, { "left", B_LEFT }, { "right", B_RIGHT },
    { "b", B_B }, { "a", B_A }, { "y", B_Y }, { "x", B_X }, { "l", B_L }, { "r", B_R },
    { "select", B_SEL }, { "start", B_START },
};
#define NBTN ((int)(sizeof snes_buttons / sizeof *snes_buttons))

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
#define MAXB 8
static struct { Binding b[MAXB]; int n; } map[12], menu_map;

static const char *default_cfg =
    "up     = key:Up,           pad:dpup,    pad:lsup,    joy:hat-up\n"
    "down   = key:Down,         pad:dpdown,  pad:lsdown,  joy:hat-down\n"
    "left   = key:Left,         pad:dpleft,  pad:lsleft,  joy:hat-left\n"
    "right  = key:Right,        pad:dpright, pad:lsright, joy:hat-right\n"
    "b      = key:Z,            pad:south,   joy:0\n"
    "a      = key:X,            pad:east,    joy:1\n"
    "y      = key:A,            pad:west,    joy:2\n"
    "x      = key:S,            pad:north,   joy:3\n"
    "l      = key:Q,            pad:leftshoulder,  joy:4\n"
    "r      = key:W,            pad:rightshoulder, joy:5\n"
    "select = key:Right Shift,  pad:back,    joy:6\n"
    "start  = key:Return,       pad:start,   joy:7\n"
    "menu   = key:F1,           pad:guide,   pad:rightstick\n";

/* raw-joystick direction pseudo-buttons (joy:hat-up etc.) */
#define JOY_HAT_UP 1000
#define JOY_HAT_DOWN 1001
#define JOY_HAT_LEFT 1002
#define JOY_HAT_RIGHT 1003

static void trim(char *s) {
    char *p = s; while (isspace((unsigned char)*p)) p++;
    memmove(s, p, strlen(p) + 1);
    for (size_t n = strlen(s); n && isspace((unsigned char)s[n - 1]); ) s[--n] = 0;
}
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
    int seen[13] = {0}, lineno = 0;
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
        int bi = -1, is_menu = !strcmp(name, "menu");
        for (int i = 0; i < NBTN; i++) if (!strcmp(name, snes_buttons[i].name)) bi = i;
        if (bi < 0 && !is_menu) { fprintf(stderr, "%s:%d: unknown SNES button '%s'\n", what, lineno, name); continue; }
        if (is_menu) bi = 12;
        if (!seen[bi]) { (bi == 12 ? &menu_map : &map[bi])->n = 0; seen[bi] = 1; }
        char *save2 = NULL;
        for (char *tok = strtok_r(eq + 1, ",", &save2); tok; tok = strtok_r(NULL, ",", &save2)) {
            char b[96]; snprintf(b, sizeof b, "%s", tok); trim(b);
            if (!*b) continue;
            Binding bd;
            if (!parse_binding(b, &bd)) { fprintf(stderr, "%s:%d: bad binding '%s'\n", what, lineno, b); continue; }
            if (bi == 12) { if (menu_map.n < MAXB) menu_map.b[menu_map.n++] = bd; }
            else if (map[bi].n < MAXB) map[bi].b[map[bi].n++] = bd;
        }
    }
    return 1;
}

static void default_path(char *out, size_t n) {
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%s/spo/input.cfg", x);
    else if (h && *h) snprintf(out, n, "%s/.config/spo/input.cfg", h);
    else snprintf(out, n, "input.cfg");
}

static SDL_GameController *gc;
static SDL_Joystick *joy;
static SDL_JoystickID dev_id = -1;

static void device_open(void) {
    if (gc || joy) return;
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
    memset(map, 0, sizeof map); memset(&menu_map, 0, sizeof menu_map);
    parse_cfg(d, "built-in defaults");
    free(d);
    char def[1024], *p = (char *)path;
    int loaded = 0;
    if (!p) { default_path(def, sizeof def); p = def; }
    FILE *f = fopen(p, "rb");
    if (f) {
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        char *t = malloc(n + 1);
        if (t && fread(t, 1, n, f) == (size_t)n) { t[n] = 0; parse_cfg(t, p); loaded = 1; }
        free(t); fclose(f);
        if (loaded) fprintf(stderr, "input: loaded %s\n", p);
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

static int pad_source(int src) {
    if (!gc) return 0;
    SDL_GameControllerType t = SDL_GameControllerGetType(gc);
    int nin = t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO
#ifdef SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR
        || t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR
#endif
        ;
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

int input_menu_held(void) {
    const uint8_t *k = SDL_GetKeyboardState(NULL);
    for (int j = 0; j < menu_map.n; j++) {
        Binding b = menu_map.b[j];
        if (b.kind == K_KEY ? k[b.code] : b.kind == K_PAD ? pad_source(b.code) : joy_source(b.code)) return 1;
    }
    return 0;
}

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
