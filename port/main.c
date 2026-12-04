/* Desktop front end (SDL2): window, input, pacing, save states, SRAM.
 *
 * usage: spo ROM [--scale N] [--vsync] [--aspect auto|8:7|4:3|16:9] [--interp]
 *               [--frames N] [--bmp FILE]        (headless self-test: run N frames, save last frame)
 * keys:  arrows = D-pad, Z = B, X = A, A = Y, S = X, Q = L, W = R, Enter = Start, RShift = Select
 *        (remappable: see input.h and --dump-input-config)
 *        1-9 = save-state slot, F12 = screenshot, F1 / gamepad Home = options menu, F3 = next filter, F6 / F7 = next gloves / shorts colour (Shift = previous), F5 / F9 = save / load state, F2 = turbo on/off, F4 = record / stop macro, F8 = play macro, F10 = next aspect ratio, F11 = fullscreen, Tab = fast-forward, P = pause, M = mute, Esc = quit
 */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime.h"
#include "input.h"
#include "colors.h"
#include "menu.h"
#include "settings.h"
#include "audio.h"
#include "hooks.h"
#include "turbo.h"
#include "filter.h"
#include "rewind.h"
#include "png.h"
#include "touch.h"
#include "aspect.h"
#include "fio.h"
#include "sha1.h"
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include "compat.h"

#define MAXW (256 + 2 * PPU_MAX_EXTRA)
#define H 224
#define FRAME_NS (1000000000.0 / 60.0988)

static Snes snes;
static uint32_t fb[MAXW * H];
static uint32_t ovl[MAXW * H];                    /* menu overlay (ARGB, alpha-blended over fb) */
#define MAXK 4
static uint32_t fbig[MAXW * MAXK * H * MAXK];     /* filtered picture (the filters scale by up to MAXK) */

/* Video output state; apply_video() rebuilds it when the filter, widescreen or scaling setting changes. */
static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex, *otex;
static int W, scale, fullscreen;
static int last_w, cur_k;
static double last_display;
static AspectShape shape = { 0, 256.0 / 224, ASPECT_8_7 };    /* how the picture is shaped right now (see aspect.h) */
static double wide_target;       /* --widescreen W:H: the ratio to use for the "16:9" choice (0 = 16:9) */
static int headless;             /* a scripted run (--frames): the screen's shape is taken as 16:9, so output doesn't depend on the machine */

/* The shape (width / height) of the screen the picture is shown on. Android: the window, which follows rotation and
   moving between screens. Elsewhere: the monitor, not the window (the window resizes itself to fit the picture). */
static double screen_aspect(void) {
    if (headless) return 16.0 / 9;
#ifdef __ANDROID__
    if (ren) { int ow, oh; SDL_GetRendererOutputSize(ren, &ow, &oh); if (ow > 0 && oh > 0) return (double)ow / oh; }
#endif
    SDL_Rect r;
    int di = win ? SDL_GetWindowDisplayIndex(win) : 0;
    if (di < 0) di = 0;
    if (SDL_GetDisplayBounds(di, &r) == 0 && r.w > 0 && r.h > 0) return (double)r.w / r.h;
    return 16.0 / 9;
}
/* Work out the shape from the setting and the screen; returns 1 if it changed (the video output needs rebuilding). */
static int refresh_shape(void) {
    AspectShape n = aspect_shape(settings.aspect, screen_aspect(), wide_target);
    int changed = n.extra != shape.extra || n.display != shape.display;
    shape = n;
    menu_set_resolved_aspect(n.resolved);
    return changed;
}

static void apply_video(void) {
    refresh_shape();
    ppu_wide_extra = shape.extra;
    W = ppu_line_width();
    cur_k = filter_factor(settings.filter);
    if (tex) SDL_DestroyTexture(tex);
    if (otex) SDL_DestroyTexture(otex);
    /* the scale-quality hint is read when a texture is created */
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, filter_gpu_linear(settings.filter) ? "linear" : "nearest");
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W * cur_k, H * cur_k);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    otex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H);
    SDL_SetTextureBlendMode(otex, SDL_BLENDMODE_BLEND);
#ifndef __ANDROID__
    if ((W != last_w || shape.display != last_display) && !fullscreen) SDL_SetWindowSize(win, (int)(shape.display * H * scale + 0.5), H * scale);
#endif
    last_w = W; last_display = shape.display;
    rewind_configure(settings.rewind);
}
/* Where the picture goes in the window: centred, as large as fits (whole-number steps with integer scaling), black
   borders elsewhere. SDL's own "logical size" would do the same, but it also rewrites touch coordinates to be relative to
   this rectangle and clamps them, which would squash every touch on the borders where the on-screen controls live. */
static SDL_Rect dst;
static void update_dst(void) {
    int ow, oh; SDL_GetRendererOutputSize(ren, &ow, &oh);
    double lw = shape.display * H, lh = H;
    double sc = fmin(ow / lw, oh / lh);
    if (settings.integer_scale && sc >= 1.0) sc = floor(sc);
    int dw = (int)(lw * sc + 0.5), dh = (int)(lh * sc + 0.5);
    int dy = (oh - dh) / 2;
    if (ow < oh && touch_active_layout()) dy = (int)(0.04 * oh);      /* portrait with touch controls: picture on top, controls below */
    dst = (SDL_Rect){ (ow - dw) / 2, dy, dw, dh };
    touch_set_picture_bottom(dst.y + dst.h);
}
static void present_picture(void) {
    const uint32_t *src = fb;
    if (cur_k > 1 || settings.filter != FILTER_NEAREST) { filter_apply(settings.filter, fb, W, H, fbig); src = fbig; }
    SDL_UpdateTexture(tex, NULL, src, W * cur_k * 4);
}

/* The ROM the recompiled blocks (port/gen) were generated from: the USA release, without a copier header. */
#define SPO_ROM_SHA1 "3604c855790f37db567e9b425252625045f86697"

static uint8_t *load_file(const char *path, size_t *n) { return fio_read_all(path, n); }

static void sidecar(char *out, size_t n, const char *rom, const char *ext) {
    snprintf(out, n, "%s", rom);
    char *dot = strrchr(out, '.');
    if (dot && !strchr(dot, '/')) *dot = 0;
    strncat(out, ext, n - strlen(out) - 1);
}

static uint8_t sram_saved[0x2000];
static int sram_saved_valid;
static void sram_load(const char *path) {
    size_t n; uint8_t *d = load_file(path, &n);
    if (d) { memcpy(snes.sram, d, n < 0x2000 ? n : 0x2000); free(d); memcpy(sram_saved, snes.sram, sizeof sram_saved); sram_saved_valid = 1; }
}
/* The battery save, written whenever it has changed (checked every few seconds) and on the way out, so a crash or a kill
   loses at most a few seconds of progress. The write is atomic: the old file stays whole if it is interrupted. */
static void sram_save(const char *path) {
    if (sram_saved_valid && !memcmp(sram_saved, snes.sram, sizeof sram_saved)) return;
    FILE *f = fio_create(path);
    if (!f) { fprintf(stderr, "cannot write %s\n", path); return; }
    fwrite(snes.sram, 1, 0x2000, f);
    if (fio_commit(f, path)) { memcpy(sram_saved, snes.sram, sizeof sram_saved); sram_saved_valid = 1; }
    else fprintf(stderr, "cannot write %s\n", path);
}

/* States are raw copies of the machine: "SPOSTATE", the size of the machine struct, then the struct itself. They are only
   valid for the build that wrote them (same struct layout, so not portable between platforms or after the emulator's
   state changes), which the size check catches; the contents are range-checked on load (snes_validate). Host pointers
   are re-established on load. */
static void state_save(const char *path) {
    FILE *f = fio_create(path);
    if (!f) { fprintf(stderr, "cannot write %s\n", path); return; }
    fwrite("SPOSTATE", 1, 8, f);
    uint32_t sz = sizeof snes; fwrite(&sz, 4, 1, f);
    fwrite(&snes, sizeof snes, 1, f);
    if (!fio_commit(f, path)) fprintf(stderr, "cannot write %s\n", path);
}

/* The pointers that tie a machine to this process (ROM, picture buffer, callbacks). A machine image from a file or a
   snapshot has to get these put back; copying them through a struct this small, rather than keeping a second copy of the
   whole ~300 KB machine on the stack, matters on Android where the game thread's stack is about 1 MB. */
typedef struct {
    const uint8_t *rom; size_t rom_size; uint32_t *fb; int (*step)(Snes *);
    void (*on_write)(Snes *, uint32_t, uint8_t); void *user;
    uint8_t (*read)(void *, uint32_t); void (*write)(void *, uint32_t, uint8_t); void (*on_insn)(Cpu *, uint32_t, uint8_t);
} Host;
static Host host_of(const Snes *s) {
    return (Host){ s->rom, s->rom_size, s->fb, s->step, s->on_write, s->user, s->cpu.read, s->cpu.write, s->cpu.on_insn };
}
static void host_apply(Snes *s, const Host *h) {
    s->rom = h->rom; s->rom_size = h->rom_size; s->fb = h->fb; s->step = h->step; s->on_write = h->on_write; s->user = h->user;
    s->cpu.read = h->read; s->cpu.write = h->write; s->cpu.on_insn = h->on_insn;
    s->cpu.ctx = s;
}
/* Copy a machine image into 'snes', keeping this process's host pointers. */
static void restore_from(const Snes *src) {
    Host h = host_of(&snes);
    memcpy(&snes, src, sizeof snes);
    host_apply(&snes, &h);
}

/* The machine as it was before the last frame ran, so the frame can be redrawn (e.g. after a colour
   change in the menu) without advancing the game. */
static Snes snap;
static uint16_t snap_joy;
static int snap_valid;
static void snapshot(void) { memcpy(&snap, &snes, sizeof snes); snap_joy = snes.joy[0]; snap_valid = 1; }
static void redraw_last_frame(void) {
    if (!snap_valid) return;
    restore_from(&snap);
    snes.joy[0] = snap_joy;
    snes_run_frame(&snes);
    snes.audio_n = 0;
}

/* On-screen messages: a short banner in the corner for a moment after a hotkey. */
static char toast_text[40];
static Uint32 toast_until;
static void toast(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(toast_text, sizeof toast_text, fmt, ap);
    va_end(ap);
    toast_until = SDL_GetTicks() + 1600;
}

/* Save-state slots 1-9: slot 1 is <rom>.state (as before), slot N is <rom>.N.state. */
static void slot_path(char *out, size_t n, const char *rom, int slot) {
    char ext[16];
    if (slot == 1) snprintf(ext, sizeof ext, ".state"); else snprintf(ext, sizeof ext, ".%d.state", slot);
    sidecar(out, n, rom, ext);
}

/* Screenshot of the current picture (native pixels, widescreen included) in ~/Pictures/spo, else ./screenshots. */
static void take_screenshot(void) {
    char dir[1100], path[1200];
#ifdef __ANDROID__
    const char *ext = SDL_AndroidGetExternalStoragePath();       /* app-specific folder: no storage permission needed */
    if (!ext) ext = SDL_AndroidGetInternalStoragePath();
    snprintf(dir, sizeof dir, "%s/screenshots", ext ? ext : ".");
#else
#ifdef _WIN32
    const char *home = getenv("USERPROFILE");
#else
    const char *home = getenv("HOME");
#endif
    char pics[1024]; snprintf(pics, sizeof pics, "%s/Pictures", home ? home : ".");
    struct stat st;
    if (home && stat(pics, &st) == 0 && S_ISDIR(st.st_mode)) snprintf(dir, sizeof dir, "%s/spo", pics);
    else snprintf(dir, sizeof dir, "screenshots");
#endif
    mkdir(dir, 0755);
    time_t t = time(NULL); struct tm *tm = localtime(&t);
    char stamp[32]; strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", tm);
    snprintf(path, sizeof path, "%s/spo-%s.png", dir, stamp);
    if (png_write(path, fb, W, H)) { toast("SHOT SAVED"); printf("screenshot: %s\n", path); }
    else toast("SHOT FAILED");
    fflush(stdout);
}

/* One rewind step (2 frames back): restore that machine state and run a frame so the picture shows it. */
static Snes rwbuf;
static int rewind_back(int frames) {
    if (rewind_step(&rwbuf, frames) == 0) return 0;
    restore_from(&rwbuf);
    snes.joy[0] = 0;
    snapshot();                                       /* the menu / redraw baseline is this state */
    snes_run_frame(&snes);
    snes.audio_n = 0;
    return 1;
}

static Snes ldbuf;
static int state_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[8]; uint32_t sz;
    if (fread(magic, 1, 8, f) != 8 || memcmp(magic, "SPOSTATE", 8) || fread(&sz, 4, 1, f) != 1 || sz != sizeof snes) { fclose(f); return 0; }
    int ok = fread(&ldbuf, sizeof snes, 1, f) == 1;       /* into a scratch buffer: a bad file must not touch the running machine */
    fclose(f);
    if (!ok || !snes_validate(&ldbuf)) return 0;
    restore_from(&ldbuf);
    rewind_reset();                                   /* the history no longer leads to this state */
    return 1;
}

/* Input recording (--record FILE): the pad the game saw on every emulated frame, as runs "FRAME:MASK:HOLD" (hex mask), one
   per line. The headless runner replays it with --input @FILE, so a real play session can be checked frame by frame
   against the interpreter (tools/lockstep.sh). Contains only button presses: no game data. A reset starts a fresh file. */
static FILE *rec_f; static const char *rec_path; static long rec_frame, rec_start; static uint16_t rec_cur;
static void rec_flush_run(void) { if (rec_f && rec_cur) fprintf(rec_f, "%ld:%04x:%ld\n", rec_start, rec_cur, rec_frame - rec_start); }
static void rec_begin(void) {
    if (!rec_path) return;
    if (rec_f) fclose(rec_f);
    rec_f = fopen(rec_path, "w"); rec_frame = rec_start = 0; rec_cur = 0;
    if (rec_f) fprintf(rec_f, "# Super Punch-Out!! input recording, from power-on. Replay: runner ROM OUT --input @THISFILE --frames N\n");
    else fprintf(stderr, "record: cannot write %s\n", rec_path);
}
static void rec_note(uint16_t pad) {
    if (!rec_f) return;
    if (pad != rec_cur) { rec_flush_run(); rec_cur = pad; rec_start = rec_frame; }
    rec_frame++;
}
static void rec_end(void) {
    if (!rec_f) return;
    rec_flush_run();
    fprintf(rec_f, "# total frames: %ld\n", rec_frame);
    fclose(rec_f); rec_f = NULL;
    printf("recorded %ld frames to %s\n", rec_frame, rec_path);
}
static void rec_mark(const char *what) { if (rec_f) fprintf(rec_f, "# %s at frame %ld (the recording is still a valid input script, but no longer one continuous run)\n", what, rec_frame); }

/* Power-cycle the emulated console: everything starts over, but the battery save (SRAM) survives, as on hardware. */
static void game_reset(void) {
    static uint8_t sram_keep[sizeof snes.sram];
    Host h = host_of(&snes);
    memcpy(sram_keep, snes.sram, sizeof sram_keep);
    snes_init(&snes, h.rom, h.rom_size);
    host_apply(&snes, &h);
    memcpy(snes.sram, sram_keep, sizeof sram_keep);
    rewind_reset();                                   /* the history belongs to the run that was just thrown away */
    turbo_reset();
    snap_valid = 0;
    rec_begin();                                      /* a recording restarts with the console */
}

static void usage(const char *prog) {
    fprintf(stderr,
        "usage: %s ROM [--scale N] [--vsync] [--interp] [--force] [--aspect auto|8:7|4:3|16:9] [--widescreen [W:H] | --no-widescreen] [--touch auto|on|off]\n"
        "          [--filter nearest|smooth|sharp|scanlines|crt] [--integer-scale | --no-integer-scale] [--video-config FILE] [--audio-config FILE] [--cheats-config FILE] [--turbo-config FILE] [--record FILE] [--rewind SECONDS] [--wide-fill pan|clip|mirror|edge|wrap] [--no-count-skew] [--state FILE]\n"
        "          [--input-config FILE] [--dump-input-config] [--list-pads] [--test-input]\n"
        "          [--gloves COLOR] [--shorts COLOR] [--colors-config FILE] [--list-colors]\n"
        "          [--menu-shot FILE [--menu-keys KEYS]]\n", prog);
}

/* Save an ARGB picture as a BMP (the headless test options). */
static void write_bmp(const char *path, uint32_t *px, int w, int h) {
    SDL_Surface *sf = SDL_CreateRGBSurfaceFrom(px, w, h, 32, w * 4, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
    if (!sf) return;
    SDL_SaveBMP(sf, path);
    SDL_FreeSurface(sf);
}

/* --test-input: print SNES buttons as they are pressed; Esc or close to quit. */
static int run_input_test(const char *input_cfg) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_Window *tw = SDL_CreateWindow("spo input test (focus this window; Esc quits)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 480, 120, 0);
    input_init(input_cfg);
    static const struct { uint16_t bit; const char *name; } names[] = {
        { 0x0800, "Up" }, { 0x0400, "Down" }, { 0x0200, "Left" }, { 0x0100, "Right" }, { 0x8000, "B" }, { 0x0080, "A" },
        { 0x4000, "Y" }, { 0x0040, "X" }, { 0x0020, "L" }, { 0x0010, "R" }, { 0x2000, "Select" }, { 0x1000, "Start" } };
    printf("Press buttons; Esc or closing the window quits.\n");
    uint16_t last = 0; int run = 1;
    while (run) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) run = 0;
            else if (e.type == SDL_JOYDEVICEADDED || e.type == SDL_JOYDEVICEREMOVED) input_device_event(&e);
        }
        uint16_t now = input_poll();
        if (now != last) {
            printf("held:");
            for (unsigned k = 0; k < sizeof names / sizeof *names; k++) if (now & names[k].bit) printf(" %s", names[k].name);
            printf("%s\n", now ? "" : " (none)");
            fflush(stdout);
            last = now;
        }
        SDL_Delay(5);
    }
    input_shutdown(); SDL_DestroyWindow(tw); SDL_Quit();
    return 0;
}

/* --menu-shot: a scripted run of the options menu for headless tests. */
static void run_menu_shot(const char *menu_shot, const char *menu_keys) {
    menu_open();
    menu_update(0, 0);                              /* settle the edge detector */
    for (const char *k = menu_keys; *k; k++) {
        static const struct { char key; uint16_t bit; } kb[] = { {'u',0x0800}, {'d',0x0400}, {'l',0x0200}, {'r',0x0100}, {'a',0x0080}, {'b',0x8000}, {'y',0x4000} };
        for (unsigned i = 0; i < sizeof kb / sizeof *kb; i++)
            if (kb[i].key == *k) {
                int ch = menu_update(kb[i].bit, 0);
                menu_update(0, 0);
                if (ch & MENU_COLORS_CHANGED) redraw_last_frame();
                if (ch & MENU_VIDEO_CHANGED) { apply_video(); redraw_last_frame(); }
                if (ch & MENU_RESET_GAME) {                  /* test aid: reset, then let the game boot for a while */
                    uint32_t crc0 = 0, crc1 = 0;
                    for (unsigned j = 0; j < sizeof snes.sram; j++) crc0 = crc0 * 31 + snes.sram[j];
                    game_reset();
                    for (unsigned j = 0; j < sizeof snes.sram; j++) crc1 = crc1 * 31 + snes.sram[j];
                    printf("reset: sram %s, frame counter %llu, stamina byte %02x\n", crc0 == crc1 ? "kept" : "CHANGED", (unsigned long long)snes.frame, snes.wram[0x89F]);
                    for (int fr = 0; fr < 400; fr++) { snes_run_frame(&snes); snes.audio_n = 0; }
                    printf("after 400 frames: bgmode %02x, frame counter %llu\n", snes.ppu.bgmode, (unsigned long long)snes.frame);
                }
                if (ch & MENU_QUIT) printf("quit requested\n");
            }
    }
    menu_draw(ovl, W, H);
    menu_composite(fb, ovl, W * H);
    write_bmp(menu_shot, fb, W, H);
}

int main(int argc, char **argv) {
    const char *rom_path = NULL, *bmp = NULL, *load_st = NULL, *input_cfg = NULL;
    int list_pads = 0, test_input = 0, force_rom = 0;
    const char *menu_shot = NULL, *menu_keys = "", *banner_shot = NULL, *banner_text = "";
    const char *gloves_arg = NULL, *shorts_arg = NULL, *colors_cfg = NULL;
    int vsync = 0, interp = 0, nosound = 0; long frames = -1;
    int cli_aspect = -1, cli_touch = -1, cli_filter = -1, cli_integer = -1, cli_rewind = -1, rewind_shot_steps = 0;     /* command-line overrides of the saved video settings */
    const char *video_cfg = NULL, *audio_cfgfile = NULL, *cheats_cfgfile = NULL, *turbo_cfgfile = NULL, *record_arg = NULL, *filter_shot = NULL, *rewind_shot = NULL;
    scale = 3;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--vsync")) vsync = 1;
        else if (!strcmp(argv[i], "--par")) cli_aspect = ASPECT_4_3;      /* the old name for stretching to 4:3 */
        else if (!strcmp(argv[i], "--interp")) interp = 1;
        else if (!strcmp(argv[i], "--force")) force_rom = 1;      /* run a ROM that is not the expected release */
        else if (!strcmp(argv[i], "--mute")) nosound = 1;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "--bmp") && i + 1 < argc) bmp = argv[++i];
        else if (!strcmp(argv[i], "--no-widescreen")) cli_aspect = ASPECT_8_7;
        else if (!strcmp(argv[i], "--aspect") && i + 1 < argc) {
            const char *v = argv[++i]; int a, b;
            if ((cli_aspect = aspect_parse(v)) < 0) {
                if (sscanf(v, "%d:%d", &a, &b) == 2 && a > 0 && b > 0) { cli_aspect = ASPECT_16_9; wide_target = (double)a / b; }
                else { fprintf(stderr, "unknown aspect '%s' (auto, 8:7, 4:3, 16:9 or W:H)\n", v); return 1; }
            }
        }
        else if (!strcmp(argv[i], "--touch") && i + 1 < argc) {
            const char *v = argv[++i];
            for (int k = 0; k < TOUCH_COUNT; k++) if (!strcmp(v, touch_mode_name(k))) cli_touch = k;
            if (cli_touch < 0) { fprintf(stderr, "unknown touch mode '%s' (auto, on, off)\n", v); return 1; }
        }
        else if (!strcmp(argv[i], "--filter") && i + 1 < argc) {
            cli_filter = filter_parse(argv[++i]);
            if (cli_filter < 0) { fprintf(stderr, "unknown filter '%s' (nearest, smooth, sharp, scanlines, crt)\n", argv[i]); return 1; }
        }
        else if (!strcmp(argv[i], "--rewind") && i + 1 < argc) cli_rewind = atoi(argv[++i]);     /* seconds of history, 0 = off */
        else if (!strcmp(argv[i], "--rewind-shot") && i + 2 < argc) { rewind_shot_steps = atoi(argv[++i]); rewind_shot = argv[++i]; }   /* headless test: go back N steps, save a picture */
        else if (!strcmp(argv[i], "--integer-scale")) cli_integer = 1;
        else if (!strcmp(argv[i], "--no-integer-scale")) cli_integer = 0;
        else if (!strcmp(argv[i], "--video-config") && i + 1 < argc) video_cfg = argv[++i];
        else if (!strcmp(argv[i], "--audio-config") && i + 1 < argc) audio_cfgfile = argv[++i];
        else if (!strcmp(argv[i], "--cheats-config") && i + 1 < argc) cheats_cfgfile = argv[++i];
        else if (!strcmp(argv[i], "--turbo-config") && i + 1 < argc) turbo_cfgfile = argv[++i];
        else if (!strcmp(argv[i], "--record") && i + 1 < argc) record_arg = argv[++i];
        else if (!strcmp(argv[i], "--filter-shot") && i + 1 < argc) filter_shot = argv[++i];   /* headless: also save the filtered picture */
        else if (!strcmp(argv[i], "--widescreen")) {
            int a, b; cli_aspect = ASPECT_16_9; wide_target = 0;
            if (i + 1 < argc && sscanf(argv[i + 1], "%d:%d", &a, &b) == 2 && a > 0 && b > 0) { wide_target = (double)a / b; i++; }
        }
        else if (!strcmp(argv[i], "--wide-fill") && i + 1 < argc) {
            const char *v = argv[++i];
            ppu_wide_fill = !strcmp(v, "mirror") ? WIDE_MIRROR : !strcmp(v, "edge") ? WIDE_EDGE : !strcmp(v, "wrap") ? WIDE_WRAP : !strcmp(v, "clip") ? WIDE_CLIP : WIDE_PAN;
        }
        else if (!strcmp(argv[i], "--input-config") && i + 1 < argc) input_cfg = argv[++i];
        else if (!strcmp(argv[i], "--dump-input-config")) { input_dump_defaults(stdout); return 0; }
        else if (!strcmp(argv[i], "--gloves") && i + 1 < argc) gloves_arg = argv[++i];
        else if (!strcmp(argv[i], "--shorts") && i + 1 < argc) shorts_arg = argv[++i];
        else if (!strcmp(argv[i], "--colors-config") && i + 1 < argc) colors_cfg = argv[++i];
        else if (!strcmp(argv[i], "--list-colors")) { colors_list_presets(); return 0; }
        else if (!strcmp(argv[i], "--menu-shot") && i + 1 < argc) menu_shot = argv[++i];     /* headless: open the menu, press MENU_KEYS, save a screenshot */
        else if (!strcmp(argv[i], "--menu-keys") && i + 1 < argc) menu_keys = argv[++i];    /* e.g. "drra" = Down Right Right A (u d l r a b y) */
        else if (!strcmp(argv[i], "--banner-shot") && i + 2 < argc) { banner_shot = argv[++i]; banner_text = argv[++i]; }   /* headless: draw a toast banner over the frame */
        else if (!strcmp(argv[i], "--list-pads")) list_pads = 1;
        else if (!strcmp(argv[i], "--test-input")) test_input = 1;
        else if (!strcmp(argv[i], "--no-count-skew")) snes_midframe_hdma_mask = 0xFF & ~0x20;
        else if (!strcmp(argv[i], "--state") && i + 1 < argc) load_st = argv[++i];
        else if (argv[i][0] != '-') rom_path = argv[i];
    }
#ifdef __ANDROID__
    {   /* the launcher activity has copied the checked ROM into the app's private storage; settings live there too */
        static char rp[1100], cd[1100];
        const char *priv = SDL_AndroidGetInternalStoragePath();
        if (priv) {
            snprintf(rp, sizeof rp, "%s/spo_usa.sfc", priv);
            snprintf(cd, sizeof cd, "%s/config", priv);
            setenv("SPO_CONFIG_DIR", cd, 1);
            if (!rom_path) rom_path = rp;
        }
    }
#endif
    if (list_pads) {
        if (SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
        input_list_pads();
        SDL_Quit();
        return 0;
    }
    if (test_input) return run_input_test(input_cfg);
    if (!rom_path) { usage(argv[0]); return 1; }
    size_t rom_size; uint8_t *rom = load_file(rom_path, &rom_size);
    if (!rom) { fprintf(stderr, "cannot read %s\n", rom_path); return 1; }
    if (rom_size & 0x3FF) { rom += rom_size & 0x3FF; rom_size &= ~(size_t)0x3FF; }   /* skip copier header */
    if (!rom_size) { fprintf(stderr, "%s is empty or too small to be a ROM\n", rom_path); return 1; }
    {   /* The recompiled blocks only match the exact ROM they were generated from; anything else would run wrong code. */
        char sum[41]; sha1_hex(rom, rom_size, sum);
        if (strcmp(sum, SPO_ROM_SHA1)) {
#ifdef SPO_NO_GEN
            const int recompiled = 0;
#else
            const int recompiled = !interp;
#endif
            if (recompiled && !force_rom) {
                fprintf(stderr, "%s is not the ROM this build was generated from (SHA-1 %s, expected %s: Super Punch-Out!! USA).\n"
                                "Use --interp to run it on the interpreter anyway, or --force to try the recompiled code on it.\n", rom_path, sum, SPO_ROM_SHA1);
                return 1;
            }
            fprintf(stderr, "warning: %s is not the expected ROM (SHA-1 %s); the game may not run correctly.\n", rom_path, sum);
        }
    }

    settings_init(video_cfg);
    audio_init(audio_cfgfile);
    hooks_init(cheats_cfgfile);
    turbo_init(turbo_cfgfile);
    rec_path = record_arg; rec_begin();
    if (load_st && rec_f) rec_mark("started from a loaded state");
    if (cli_aspect >= 0) settings.aspect = cli_aspect;
    if (cli_touch >= 0) settings.touch_controls = cli_touch;
    headless = frames >= 0;
    if (cli_filter >= 0) settings.filter = cli_filter;
    if (cli_integer >= 0) settings.integer_scale = cli_integer;
    if (cli_rewind >= 0) settings.rewind = cli_rewind;
    rewind_init(sizeof snes);
    refresh_shape();
    ppu_wide_extra = shape.extra;
    W = ppu_line_width();
    last_w = W; last_display = shape.display;

    char srm[1024], st[1024];
    int slot = 1;
    sidecar(srm, sizeof srm, rom_path, ".srm");
    slot_path(st, sizeof st, rom_path, slot);
    snes_init(&snes, rom, rom_size);
    snes.fb = fb;
    if (!interp) { recomp_init(); snes.step = recomp_step; }
    sram_load(srm);
    if (load_st && !state_load(load_st)) { fprintf(stderr, "cannot load state %s\n", load_st); return 1; }

    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");     /* Android: otherwise the accelerometer shows up as a "gamepad" */
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");      /* Back is a key for the menu, not "close the app" */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    refresh_shape();                                  /* now the display is known: Auto can look at it */
    ppu_wide_extra = shape.extra; W = ppu_line_width(); last_w = W;
    int ww = (int)(shape.display * H * scale + 0.5), wh = H * scale;
#ifdef __ANDROID__
    const Uint32 win_flags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_RESIZABLE;
#else
    const Uint32 win_flags = SDL_WINDOW_RESIZABLE;
#endif
    win = SDL_CreateWindow("Super Punch-Out!! (native)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       ww, wh, win_flags);
    ren = win ? SDL_CreateRenderer(win, -1, vsync ? SDL_RENDERER_PRESENTVSYNC : 0) : NULL;
    if (!ren && win) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!win || !ren) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    apply_video();
    input_init(input_cfg);
#ifdef __ANDROID__
    touch_init(1);
#else
    touch_init(0);
#endif
    colors_init(colors_cfg, gloves_arg, shorts_arg);

    int running = 1, paused = 0, fast = 0, muted = nosound, unfocused = 0;
    SDL_AudioDeviceID adev = 0;
    if (!nosound) {
        SDL_AudioSpec want, have;
        SDL_zero(want);
        want.freq = 32000; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
        adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);     /* SDL converts to the device rate */
        if (!adev) fprintf(stderr, "audio disabled: %s\n", SDL_GetError());
    }
    int audio_started = 0;
    const Uint32 frame_bytes = 534 * 4;
    long frame = 0, sram_checked = 0;
    int menu_prev = 0, rewind_was = 0, menu_req = 0;
    uint64_t freq = SDL_GetPerformanceFrequency(), t0 = SDL_GetPerformanceCounter(), report = t0;
    double next = (double)t0; long fps_frames = 0;
    while (running && (frames < 0 || frame < frames)) {
        SDL_Event e;
        int esc_pressed = 0;
        if (refresh_shape()) { apply_video(); if (paused || menu_active()) redraw_last_frame(); }      /* the screen turned or moved: Auto may pick another shape */
        {   int ow, oh; SDL_GetRendererOutputSize(ren, &ow, &oh); touch_set_size(ow, oh); }      /* the controls are laid out for the window's shape */
        input_set_face_mode(settings.face_buttons);
        touch_set_mode(settings.touch_controls); touch_set_gamepad(input_pad_present()); touch_set_menu_open(menu_active());
        update_dst();
        while (SDL_PollEvent(&e)) {
            if (touch_event(&e)) continue;
            if (e.type == SDL_QUIT) running = 0;
            else if (e.type == SDL_JOYDEVICEADDED || e.type == SDL_JOYDEVICEREMOVED) input_device_event(&e);
            else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) { unfocused = 1; touch_reset(); }
            else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) unfocused = 0;
            else if (e.type == SDL_APP_WILLENTERBACKGROUND) { if (frames < 0) sram_save(srm); unfocused = 1; touch_reset(); }   /* Android may kill us from here */
            else if (e.type == SDL_APP_DIDENTERFOREGROUND) unfocused = 0;
            else if (e.type == SDL_RENDER_DEVICE_RESET || e.type == SDL_RENDER_TARGETS_RESET) apply_video();     /* the GL context was lost: textures are gone */
            else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                if (menu_capturing() && e.key.keysym.sym != SDLK_ESCAPE) continue;    /* the key is for the controls screen */
                switch (e.key.keysym.sym) {
                case SDLK_ESCAPE: if (menu_active()) esc_pressed = 1; else running = 0; break;
                case SDLK_AC_BACK: if (menu_active()) esc_pressed = 1; else menu_req = 1; break;   /* Android Back: the menu, never quit by accident */
                case SDLK_p: paused = !paused; toast(paused ? "PAUSED" : "RESUMED"); break;
                case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4: case SDLK_5:
                case SDLK_6: case SDLK_7: case SDLK_8: case SDLK_9: {                       /* choose a save-state slot */
                    slot = e.key.keysym.sym - SDLK_0; menu_set_state_slot(slot);
                    slot_path(st, sizeof st, rom_path, slot);
                    struct stat ss;
                    if (stat(st, &ss) == 0) { char tb[24]; strftime(tb, sizeof tb, "%H:%M", localtime(&ss.st_mtime)); toast("SLOT %d  %s", slot, tb); }
                    else toast("SLOT %d  EMPTY", slot);
                    break;
                }
                case SDLK_F12: take_screenshot(); break;
                case SDLK_F6: colors_cycle(0, (SDL_GetModState() & KMOD_SHIFT) ? -1 : 1); toast("GLOVES: %s", colors_describe(0)); break;   /* gloves colour */
                case SDLK_F7: colors_cycle(1, (SDL_GetModState() & KMOD_SHIFT) ? -1 : 1); toast("SHORTS: %s", colors_describe(1)); break;   /* shorts colour */
                case SDLK_F10:                                  /* next aspect ratio */
                    settings.aspect = (settings.aspect + 1) % ASPECT_COUNT; settings_save(); apply_video(); if (paused || menu_active()) redraw_last_frame();
                    toast("ASPECT: %s", aspect_name(settings.aspect));
                    break;
                case SDLK_F3:                                   /* next picture filter */
                    settings.filter = (settings.filter + 1) % FILTER_COUNT; settings_save(); apply_video();
                    toast("FILTER: %s", filter_name(settings.filter));
                    break;
                case SDLK_m: muted = !muted; toast(muted ? "MUTED" : "SOUND ON"); break;
                case SDLK_F5: state_save(st); toast("SAVED SLOT %d", slot); break;
                case SDLK_F9: if (state_load(st)) { turbo_reset(); rec_mark("state loaded"); toast("LOADED SLOT %d", slot); } else toast("SLOT %d EMPTY", slot); break;
                case SDLK_F11:
                    fullscreen = !fullscreen;
                    SDL_SetWindowFullscreen(win, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                    break;
                default: break;
                }
            }
        }
        fast = input_fast_held() || touch_fast_held();
        int idle = paused || (settings.pause_unfocused && unfocused);      /* nothing runs while idle */
        int mh = input_menu_held() || SDL_GetKeyboardState(NULL)[SDL_SCANCODE_F1] || menu_req;
        menu_req = 0;   /* F1 always works, even if "menu" is rebound */                       /* F1 / gamepad Home: open or close the options menu */
        if (mh && !menu_prev && !menu_capturing()) {
            if (menu_active()) menu_close(); else { menu_open(); if (adev) SDL_ClearQueuedAudio(adev); }
        }
        menu_prev = mh;
        int rewinding = 0;
        touch_set_menu_open(menu_active());
        if (menu_active()) {
            int mc = menu_update(input_poll() | touch_buttons(), esc_pressed);
            if (mc & MENU_COLORS_CHANGED) redraw_last_frame();                   /* live preview of the new colours */
            if (mc & MENU_VIDEO_CHANGED) { apply_video(); redraw_last_frame(); }   /* a new width needs the frame drawn again */
            if (mc & MENU_RESET_GAME) {
                game_reset(); menu_close(); toast("GAME RESET");
                if (adev) SDL_ClearQueuedAudio(adev);
                audio_reset_filter(); audio_started = 0;
            }
            if (mc & (MENU_SAVE_STATE | MENU_LOAD_STATE)) {         /* from the Gameplay page: the same as F5 / F9 on the chosen slot */
                slot = menu_state_slot(); slot_path(st, sizeof st, rom_path, slot);
                menu_close();
                if (mc & MENU_SAVE_STATE) { state_save(st); toast("SAVED SLOT %d", slot); }
                else if (state_load(st)) { turbo_reset(); rec_mark("state loaded"); toast("LOADED SLOT %d", slot); }
                else toast("SLOT %d EMPTY", slot);
            }
            if (mc & MENU_QUIT) running = 0;                 /* the save file is written on the way out, below */
        } else if (!idle && settings.rewind && (input_rewind_held() || touch_rewind_held()) && rewind_frames_available() > 0) {
            turbo_reset();
            if (rec_f && !rewind_was) rec_mark("rewind");
            rewinding = rewind_back(2);                 /* hold to run backwards, 2x real time */
            if (adev) SDL_ClearQueuedAudio(adev);
            fps_frames++;
        } else if (!idle) {
            turbo_actions(input_action_held(ACT_TURBO), input_action_held(ACT_MACRO_REC), input_action_held(ACT_MACRO_PLAY));
            { const char *tm = turbo_message(); if (tm) toast("%s", tm); }
            uint16_t live = input_poll() | touch_buttons();
            int runs = fast ? settings.fast_forward : 1;
            while (runs--) {
                snes.joy[0] = turbo_frame(live);                /* turbo / macro, once per emulated frame */
                rec_note(snes.joy[0]);
                snapshot();
                rewind_record(&snap);
                snes_run_frame(&snes); hooks_frame(snes.wram, snes.ppu.bgmode); frame++; fps_frames++;
                if (adev && !muted && !fast && snes.audio_n) {
                    Uint32 queued = SDL_GetQueuedAudioSize(adev);
                    audio_process(snes.audio, snes.audio_n);
                    if (queued < 8 * frame_bytes)              /* keep latency bounded: drop when far ahead */
                        SDL_QueueAudio(adev, snes.audio, (Uint32)snes.audio_n * 4);
                    if (!audio_started && queued >= 2 * frame_bytes) { SDL_PauseAudioDevice(adev, 0); audio_started = 1; }
                } else if (adev && audio_started && (muted || fast)) SDL_ClearQueuedAudio(adev);
                snes.audio_n = 0;
            }
        }
        rewind_was = rewinding;
        if (frames < 0 && frame - sram_checked >= 300) { sram_checked = frame; sram_save(srm); }     /* every ~5 s of play, only if it changed */
        present_picture();
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, &dst);
        int show_ff = fast && !idle && !menu_active() && !rewinding;          /* fast-forward is running: say so, with its speed */
        int show_toast = !menu_active() && !rewinding && !show_ff && SDL_GetTicks() < toast_until;
        if (menu_active() || rewinding || show_ff || show_toast) {
            if (menu_active()) menu_draw(ovl, W, H);
            else if (rewinding) {
                char b[32]; snprintf(b, sizeof b, "<< REWIND %d.%d", rewind_frames_available() / 60, rewind_frames_available() % 60 * 10 / 60);
                menu_draw_banner(ovl, W, H, b);
            } else if (show_ff) {
                char b[16]; snprintf(b, sizeof b, ">> %dX", settings.fast_forward);
                menu_draw_banner(ovl, W, H, b);
            } else menu_draw_banner(ovl, W, H, toast_text);
            SDL_UpdateTexture(otex, NULL, ovl, W * 4);
            SDL_RenderCopy(ren, otex, NULL, &dst);
        }
        touch_draw(ren, input_pad_present(), menu_active());          /* window pixels, over everything */
        SDL_RenderPresent(ren);

        uint64_t now = SDL_GetPerformanceCounter();
        if ((now - report) >= freq) {
            char title[128];
            snprintf(title, sizeof title, "Super Punch-Out!! (native) - %.1f fps%s%s%s", (double)fps_frames * freq / (now - report), idle ? " [paused]" : "",
                     turbo_recording() ? " [REC MACRO]" : turbo_playing() ? " [MACRO]" : "", turbo_cfg.enabled ? " [TURBO]" : "");
            SDL_SetWindowTitle(win, title);
#ifdef __ANDROID__
            SDL_Log("%s", title);                      /* no window title on Android: adb logcat -s SDL/APP shows the frame rate */
#endif
            report = now; fps_frames = 0;
        }
        if (!fast && frames < 0) {                     /* pace to the real console rate */
            next += FRAME_NS * freq / 1e9;
            now = SDL_GetPerformanceCounter();
            if ((double)now < next) {
                double ms = ((next - (double)now) * 1000.0) / (double)freq;
                if (ms > 2) SDL_Delay((Uint32)(ms - 1.5));
                while ((double)SDL_GetPerformanceCounter() < next) {}
            } else if ((double)now - next > 0.1 * freq) next = (double)now;   /* fell behind: resync */
        } else next = (double)SDL_GetPerformanceCounter();
    }
    if (banner_shot) {
        menu_draw_banner(ovl, W, H, banner_text);
        menu_composite(fb, ovl, W * H);
        write_bmp(banner_shot, fb, W, H);
    }
    if (menu_shot) run_menu_shot(menu_shot, menu_keys);
    if (rewind_shot) {                                  /* headless test: step back and save what the game then shows */
        for (int k = 0; k < rewind_shot_steps; k++) if (!rewind_back(2)) { fprintf(stderr, "rewind: only %d steps of history\n", k); break; }
        write_bmp(rewind_shot, fb, W, H);
    }
    if (filter_shot) {
        filter_apply(settings.filter, fb, W, H, fbig);
        write_bmp(filter_shot, fbig, W * cur_k, H * cur_k);
    }
    if (bmp) write_bmp(bmp, fb, W, H);
    if (frames >= 0) {
        double secs = (double)(SDL_GetPerformanceCounter() - t0) / freq;
        printf("%ld frames in %.2fs = %.1f fps (recomp blocks=%llu, interp steps=%llu)\n", frame, secs, frame / secs,
               recomp_blocks_run, recomp_interp_steps);
#ifdef __ANDROID__
        SDL_Log("BENCH %ld frames in %.2fs = %.1f fps (recomp blocks=%llu, interp steps=%llu)", frame, secs, frame / secs,
                recomp_blocks_run, recomp_interp_steps);
#endif
    }
    rec_end();
    if (frames < 0) sram_save(srm);                     /* only real play writes the save file; headless test runs (--frames) must not clobber it */
    if (adev) SDL_CloseAudioDevice(adev);
    input_shutdown();
    SDL_DestroyTexture(otex); SDL_DestroyTexture(tex); SDL_DestroyRenderer(ren); SDL_DestroyWindow(win); SDL_Quit();
    return 0;
}
