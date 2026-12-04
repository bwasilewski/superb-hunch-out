/* Input: keyboard + gamepad -> SNES pad mask, with a remappable config file.
 *
 * Config format (one SNES button per line, bindings separated by commas; '#' starts a comment):
 *     b = key:Z, pad:south, joy:0
 * SNES buttons: up down left right b a y x l r select start
 * Bindings:
 *   key:<SDL key name>     keyboard, e.g. Z, Return, Right Shift, Up, Space
 *   pad:<name>             game controller, by position so it works on any layout:
 *                          south east west north (the face-button diamond; SNES B/A/Y/X sit at
 *                          south/east/west/north), leftshoulder rightshoulder lefttrigger
 *                          righttrigger back start guide leftstick rightstick
 *                          dpup dpdown dpleft dpright lsup lsdown lsleft lsright (left stick)
 *   joy:<n>                raw button number, for controllers SDL has no mapping for
 * A button listed in the file replaces its default bindings. "menu" (opens the in-game options menu), "rewind"
 * (hold to run the game backwards), "fast" (hold to fast-forward), "turbo" (press to switch auto-repeat on or off),
 * "macro_rec" (press to start / stop recording a button macro) and "macro_play" (press to play it back) are extra entries
 * with the same binding syntax.
 */
#ifndef SPO_INPUT_H
#define SPO_INPUT_H
#include <SDL.h>
#include <stdint.h>
#include <stdio.h>

/* Load the defaults, then the config file at 'path' (NULL = the standard location). Returns 1 if a
   config file was read. Problems in the file are reported on stderr and skipped. */
int input_init(const char *path);
void input_dump_defaults(FILE *out);

/* Current SNES pad state (bit layout of $4218). */
uint16_t input_poll(void);

/* True while the "menu" binding is held (key:F1 / pad:guide / pad:rightstick by default). */
int input_menu_held(void);
/* True while the "rewind" binding is held (key:Backspace / pad:lefttrigger by default). */
int input_rewind_held(void);
/* True while the "fast" binding is held (key:Tab / pad:righttrigger by default). */
int input_fast_held(void);
/* Extra actions, held state by index: 0 menu, 1 rewind, 2 fast, 3 turbo (toggle), 4 macro_rec, 5 macro_play. */
enum { ACT_MENU, ACT_REWIND, ACT_FAST, ACT_TURBO, ACT_MACRO_REC, ACT_MACRO_PLAY };
int input_action_held(int action);

/* ---- rebinding (used by the in-game controls screen) ----
   Buttons 0..11 are the SNES buttons (up down left right b a y x l r select start); 12.. are the extra actions (menu, rewind, fast, turbo, macro_rec, macro_play). */
int input_button_count(void);
const char *input_button_name(int i);
/* Text for a button's current keyboard and gamepad bindings, all of them joined with "/" (e.g. "Z", "DPLEFT/LSLEFT"). */
void input_binding_summary(int i, char *key, size_t nk, char *pad, size_t np);
/* Start listening for a new binding: anything held right now is ignored until released. */
void input_capture_begin(void);
/* Poll for the next key / pad press. With add = 0 a key replaces the button's keyboard bindings and a pad
   button its gamepad ones; with add = 1 the new input is added to what the button already has. The change
   is applied and saved. Returns 1 when something was bound, -1 if Escape was pressed (cancel), 0 if
   nothing yet. */
int input_capture_poll(int button, int add);
void input_reset_bindings(void);   /* defaults for everything, saved */

/* True while a game controller or joystick is attached and in use. */
int input_pad_present(void);
/* How the controller's face buttons map to the SNES diamond: FACE_AUTO (by controller type and name), FACE_SWAP (it
   reports buttons by printed label, Nintendo-style: A on the right) or FACE_NORMAL (Xbox-style: A at the bottom). */
void input_set_face_mode(int mode);

/* Call for SDL_JOYDEVICEADDED / SDL_JOYDEVICEREMOVED events. */
void input_device_event(const SDL_Event *e);
void input_shutdown(void);

/* Print every attached controller and how it will be used; for --list-pads. */
void input_list_pads(void);

#endif
