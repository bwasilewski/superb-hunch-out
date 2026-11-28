/* Desktop front end (SDL2): window, input, pacing, save states, SRAM.
 *
 * usage: spo ROM [--scale N] [--vsync] [--par] [--interp]
 *               [--frames N] [--bmp FILE]        (headless self-test: run N frames, save last frame)
 * keys:  arrows = D-pad, Z = B, X = A, A = Y, S = X, Q = L, W = R, Enter = Start, RShift = Select
 *        F5 / F9 = save / load state, F10 = widescreen on/off, F11 = fullscreen, Tab = fast-forward, P = pause, M = mute, Esc = quit
 */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime.h"

#define MAXW (256 + 2 * PPU_MAX_EXTRA)
#define H 224
#define FRAME_NS (1000000000.0 / 60.0988)

static Snes snes;
static uint32_t fb[MAXW * H];

enum { B_B = 0x8000, B_Y = 0x4000, B_SEL = 0x2000, B_START = 0x1000, B_UP = 0x0800, B_DOWN = 0x0400,
       B_LEFT = 0x0200, B_RIGHT = 0x0100, B_A = 0x0080, B_X = 0x0040, B_L = 0x0020, B_R = 0x0010 };

static uint8_t *load_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*n);
    if (fread(b, 1, *n, f) != *n) { free(b); fclose(f); return NULL; }
    fclose(f);
    return b;
}

static void sidecar(char *out, size_t n, const char *rom, const char *ext) {
    snprintf(out, n, "%s", rom);
    char *dot = strrchr(out, '.');
    if (dot && !strchr(dot, '/')) *dot = 0;
    strncat(out, ext, n - strlen(out) - 1);
}

static void sram_load(const char *path) {
    size_t n; uint8_t *d = load_file(path, &n);
    if (d) { memcpy(snes.sram, d, n < 0x2000 ? n : 0x2000); free(d); }
}
static void sram_save(const char *path) {
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(snes.sram, 1, 0x2000, f); fclose(f); }
}

/* States are raw copies of the machine; host pointers are re-established on load. */
static void state_save(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite("SPOSTATE", 1, 8, f);
    uint32_t sz = sizeof snes; fwrite(&sz, 4, 1, f);
    fwrite(&snes, sizeof snes, 1, f);
    fclose(f);
}
static int state_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[8]; uint32_t sz;
    if (fread(magic, 1, 8, f) != 8 || memcmp(magic, "SPOSTATE", 8) || fread(&sz, 4, 1, f) != 1 || sz != sizeof snes) { fclose(f); return 0; }
    Snes keep = snes;
    int ok = fread(&snes, sizeof snes, 1, f) == 1;
    fclose(f);
    if (!ok) { snes = keep; return 0; }
    snes.rom = keep.rom; snes.rom_size = keep.rom_size; snes.fb = keep.fb; snes.step = keep.step;
    snes.on_write = keep.on_write; snes.user = keep.user;
    snes.cpu.read = keep.cpu.read; snes.cpu.write = keep.cpu.write; snes.cpu.on_insn = keep.cpu.on_insn;
    snes.cpu.ctx = &snes;
    return 1;
}

static uint16_t read_keys(void) {
    const uint8_t *k = SDL_GetKeyboardState(NULL);
    uint16_t m = 0;
    if (k[SDL_SCANCODE_UP]) m |= B_UP;
    if (k[SDL_SCANCODE_DOWN]) m |= B_DOWN;
    if (k[SDL_SCANCODE_LEFT]) m |= B_LEFT;
    if (k[SDL_SCANCODE_RIGHT]) m |= B_RIGHT;
    if (k[SDL_SCANCODE_Z]) m |= B_B;
    if (k[SDL_SCANCODE_X]) m |= B_A;
    if (k[SDL_SCANCODE_A]) m |= B_Y;
    if (k[SDL_SCANCODE_S]) m |= B_X;
    if (k[SDL_SCANCODE_Q]) m |= B_L;
    if (k[SDL_SCANCODE_W]) m |= B_R;
    if (k[SDL_SCANCODE_RETURN]) m |= B_START;
    if (k[SDL_SCANCODE_RSHIFT]) m |= B_SEL;
    return m;
}

static SDL_GameController *pad;
static void pad_open(void) {
    if (pad) return;
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) { pad = SDL_GameControllerOpen(i); if (pad) return; }
}
static uint16_t read_pad(void) {
    if (!pad) return 0;
    uint16_t m = 0;
#define BTN(sdl, bit) if (SDL_GameControllerGetButton(pad, sdl)) m |= bit
    /* SNES B/A/Y/X sit at the bottom/right/left/top of the diamond. Xbox-style pads
       name those SDL A/B/X/Y; Nintendo-style pads (SDL reports their face labels)
       name them SDL B/A/Y/X. Map by position either way. */
    SDL_GameControllerType t = SDL_GameControllerGetType(pad);
    int nin = t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO
#ifdef SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR
        || t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR
#endif
        ;
    if (nin) {
        BTN(SDL_CONTROLLER_BUTTON_B, B_B); BTN(SDL_CONTROLLER_BUTTON_A, B_A);
        BTN(SDL_CONTROLLER_BUTTON_Y, B_Y); BTN(SDL_CONTROLLER_BUTTON_X, B_X);
    } else {
        BTN(SDL_CONTROLLER_BUTTON_A, B_B); BTN(SDL_CONTROLLER_BUTTON_B, B_A);
        BTN(SDL_CONTROLLER_BUTTON_X, B_Y); BTN(SDL_CONTROLLER_BUTTON_Y, B_X);
    }
    BTN(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, B_L); BTN(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, B_R);
    BTN(SDL_CONTROLLER_BUTTON_BACK, B_SEL); BTN(SDL_CONTROLLER_BUTTON_START, B_START);
    BTN(SDL_CONTROLLER_BUTTON_DPAD_UP, B_UP); BTN(SDL_CONTROLLER_BUTTON_DPAD_DOWN, B_DOWN);
    BTN(SDL_CONTROLLER_BUTTON_DPAD_LEFT, B_LEFT); BTN(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, B_RIGHT);
    int lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    int ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    if (lx < -16000) m |= B_LEFT;
    if (lx > 16000) m |= B_RIGHT;
    if (ly < -16000) m |= B_UP;
    if (ly > 16000) m |= B_DOWN;
    return m;
}

int main(int argc, char **argv) {
    const char *rom_path = NULL, *bmp = NULL, *load_st = NULL;
    int wide_a = 16, wide_b = 9;                      /* widescreen target aspect (default 16:9), 0 = off */
    int scale = 3, vsync = 0, par = 0, interp = 0, nosound = 0; long frames = -1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--vsync")) vsync = 1;
        else if (!strcmp(argv[i], "--par")) par = 1;
        else if (!strcmp(argv[i], "--interp")) interp = 1;
        else if (!strcmp(argv[i], "--mute")) nosound = 1;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "--bmp") && i + 1 < argc) bmp = argv[++i];
        else if (!strcmp(argv[i], "--no-widescreen")) wide_a = 0;
        else if (!strcmp(argv[i], "--widescreen")) {
            wide_a = 16; wide_b = 9;
            if (i + 1 < argc && sscanf(argv[i + 1], "%d:%d", &wide_a, &wide_b) == 2 && wide_a > 0 && wide_b > 0) i++;
            else { wide_a = 16; wide_b = 9; }
        }
        else if (!strcmp(argv[i], "--wide-fill") && i + 1 < argc) {
            const char *v = argv[++i];
            ppu_wide_fill = !strcmp(v, "mirror") ? WIDE_MIRROR : !strcmp(v, "edge") ? WIDE_EDGE : !strcmp(v, "wrap") ? WIDE_WRAP : !strcmp(v, "clip") ? WIDE_CLIP : WIDE_PAN;
        }
        else if (!strcmp(argv[i], "--no-count-skew")) snes_midframe_hdma_mask = 0xFF & ~0x20;
        else if (!strcmp(argv[i], "--state") && i + 1 < argc) load_st = argv[++i];
        else if (argv[i][0] != '-') rom_path = argv[i];
    }
    if (!rom_path) { fprintf(stderr, "usage: %s ROM [--scale N] [--vsync] [--par] [--interp] [--widescreen [W:H] | --no-widescreen] [--wide-fill pan|clip|mirror|edge|wrap] [--no-count-skew] [--state FILE]\n", argv[0]); return 1; }
    size_t rom_size; uint8_t *rom = load_file(rom_path, &rom_size);
    if (!rom) { fprintf(stderr, "cannot read %s\n", rom_path); return 1; }
    if (rom_size & 0x3FF) { rom += rom_size & 0x3FF; rom_size &= ~(size_t)0x3FF; }   /* skip copier header */

    int wide_extra = 0;
    if (wide_a) {
        /* picture width that gives the target display aspect, given the pixel aspect (8:7 with --par) */
        double want = 224.0 * wide_a / wide_b * (par ? 7.0 / 8.0 : 1.0);
        int ex = (int)((want - 256) / 2 + 0.5);
        wide_extra = ex < 0 ? 0 : ex > PPU_MAX_EXTRA ? PPU_MAX_EXTRA : ex;
    }
    int widescreen = wide_extra > 0;
    ppu_wide_extra = wide_extra;
    int W = ppu_line_width();

    char srm[1024], st[1024];
    sidecar(srm, sizeof srm, rom_path, ".srm");
    sidecar(st, sizeof st, rom_path, ".state");
    snes_init(&snes, rom, rom_size);
    snes.fb = fb;
    if (!interp) { recomp_init(); snes.step = recomp_step; }
    sram_load(srm);
    if (load_st && !state_load(load_st)) { fprintf(stderr, "cannot load state %s\n", load_st); return 1; }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    int ww = (par ? W * 8 / 7 : W) * scale, wh = H * scale;
    SDL_Window *win = SDL_CreateWindow("Super Punch-Out!! (native)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       ww, wh, SDL_WINDOW_RESIZABLE);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, -1, vsync ? SDL_RENDERER_PRESENTVSYNC : 0) : NULL;
    if (!ren && win) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!win || !ren) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_RenderSetLogicalSize(ren, par ? W * 8 / 7 : W, H);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H);
    pad_open();

    int running = 1, paused = 0, fast = 0, fullscreen = 0, muted = nosound;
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
    long frame = 0;
    uint64_t freq = SDL_GetPerformanceFrequency(), t0 = SDL_GetPerformanceCounter(), report = t0;
    double next = (double)t0; long fps_frames = 0;
    while (running && (frames < 0 || frame < frames)) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = 0;
            else if (e.type == SDL_CONTROLLERDEVICEADDED) pad_open();
            else if (e.type == SDL_CONTROLLERDEVICEREMOVED) { if (pad) SDL_GameControllerClose(pad); pad = NULL; pad_open(); }
            else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                switch (e.key.keysym.sym) {
                case SDLK_ESCAPE: running = 0; break;
                case SDLK_p: paused = !paused; break;
                case SDLK_F10:                                  /* widescreen on/off (4:3 if it was never enabled) */
                    widescreen = !widescreen;
                    ppu_wide_extra = widescreen ? (wide_extra ? wide_extra : 71) : 0;
                    W = ppu_line_width();
                    SDL_DestroyTexture(tex);
                    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H);
                    SDL_RenderSetLogicalSize(ren, par ? W * 8 / 7 : W, H);
                    if (!fullscreen) SDL_SetWindowSize(win, (par ? W * 8 / 7 : W) * scale, H * scale);
                    break;
                case SDLK_m: muted = !muted; break;
                case SDLK_F5: state_save(st); break;
                case SDLK_F9: state_load(st); break;
                case SDLK_F11:
                    fullscreen = !fullscreen;
                    SDL_SetWindowFullscreen(win, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                    break;
                default: break;
                }
            }
        }
        fast = SDL_GetKeyboardState(NULL)[SDL_SCANCODE_TAB];
        if (!paused) {
            snes.joy[0] = read_keys() | read_pad();
            int runs = fast ? 4 : 1;
            while (runs--) {
                snes_run_frame(&snes); frame++; fps_frames++;
                if (adev && !muted && !fast && snes.audio_n) {
                    Uint32 queued = SDL_GetQueuedAudioSize(adev);
                    if (queued < 8 * frame_bytes)              /* keep latency bounded: drop when far ahead */
                        SDL_QueueAudio(adev, snes.audio, (Uint32)snes.audio_n * 4);
                    if (!audio_started && queued >= 2 * frame_bytes) { SDL_PauseAudioDevice(adev, 0); audio_started = 1; }
                } else if (adev && audio_started && (muted || fast)) SDL_ClearQueuedAudio(adev);
                snes.audio_n = 0;
            }
        }
        SDL_UpdateTexture(tex, NULL, fb, W * 4);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);

        uint64_t now = SDL_GetPerformanceCounter();
        if ((now - report) >= freq) {
            char title[128];
            snprintf(title, sizeof title, "Super Punch-Out!! (native) - %.1f fps%s", (double)fps_frames * freq / (now - report), paused ? " [paused]" : "");
            SDL_SetWindowTitle(win, title);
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
    if (bmp) {
        SDL_Surface *s = SDL_CreateRGBSurfaceFrom(fb, W, H, 32, W * 4, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
        SDL_SaveBMP(s, bmp); SDL_FreeSurface(s);
    }
    if (frames >= 0) {
        double secs = (double)(SDL_GetPerformanceCounter() - t0) / freq;
        printf("%ld frames in %.2fs = %.1f fps (recomp blocks=%llu, interp steps=%llu)\n", frame, secs, frame / secs,
               recomp_blocks_run, recomp_interp_steps);
    }
    sram_save(srm);
    if (adev) SDL_CloseAudioDevice(adev);
    if (pad) SDL_GameControllerClose(pad);
    SDL_DestroyTexture(tex); SDL_DestroyRenderer(ren); SDL_DestroyWindow(win); SDL_Quit();
    return 0;
}
