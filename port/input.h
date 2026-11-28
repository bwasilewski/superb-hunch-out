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
 * A button listed in the file replaces its default bindings. "menu" is an extra entry (opens the
 * in-game options menu) that uses the same binding syntax.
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

/* Call for SDL_JOYDEVICEADDED / SDL_JOYDEVICEREMOVED events. */
void input_device_event(const SDL_Event *e);
void input_shutdown(void);

/* Print every attached controller and how it will be used; for --list-pads. */
void input_list_pads(void);

#endif
