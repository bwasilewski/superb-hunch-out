/* On-screen touch controls: a D-pad, the four face buttons, L / R (dodge), Start / Select, and small buttons for
 * rewind, fast-forward, save state, load state and the options menu.
 *
 * Two layouts, chosen by the window shape. Landscape: drawn over the picture in window pixels. Touches become SNES pad bits that the front end ORs into
 * the keyboard / gamepad state, so the options menu works with the on-screen D-pad and A / B as well.
 *
 *   - D-pad: a finger that starts on it stays on it (slide the thumb around freely). 8 directions.
 *   - Face buttons and the rest are checked by where the finger is, so rolling a thumb from B to A presses both
 *     for a moment, as on a real pad.
 *   - Save / load state and Menu act when the finger lifts while still on the button, by pushing the same key events as
 *     F5 / F9 / Back. Save and load are ignored while the options menu is open.
 *
 * Shown on Android unless a gamepad is attached (touching the screen brings it back for a while), or the touch_controls
 * setting says otherwise. On other
 * platforms it appears only after the first touch event, so touchscreens work but nothing changes for everyone else. */
#ifndef SPO_TOUCH_H
#define SPO_TOUCH_H
#include <SDL.h>
#include <stdint.h>

/* show_by_default: draw the controls from the start (Android) instead of waiting for the first touch. */
void touch_init(int show_by_default);
/* Output size in pixels; call every frame (the window can rotate or resize). */
void touch_set_size(int w, int h);
/* The controls are laid out for the window's shape: landscape (controls over the picture's side areas) or portrait
   (picture at the top, controls below it). In portrait the front end puts the picture at the top while
   touch_active_layout() is true, and reports where it ends with touch_set_picture_bottom(). */
int touch_portrait(void);
int touch_active_layout(void);
void touch_set_picture_bottom(int y);
/* Feed SDL events; returns 1 if the event was a finger event (consumed). */
int touch_event(const SDL_Event *e);
/* Release every finger (window lost focus, app went to the background: the matching FINGERUP never arrives). */
void touch_reset(void);
void touch_set_menu_open(int open);
/* The touch_controls setting (TOUCH_AUTO / TOUCH_ON / TOUCH_OFF from settings.h). Auto: hidden while a gamepad is
   attached, back for a while after a touch. On: always shown. Off: never shown and touches do nothing, except in the
   options menu when no gamepad is attached (so they can be turned back on). */
void touch_set_mode(int mode);
void touch_set_gamepad(int present);      /* call every frame */

uint16_t touch_buttons(void);     /* SNES pad bits ($4218 layout) held by touch right now */
int touch_fast_held(void);
int touch_rewind_held(void);

/* Draw the controls over everything else. gamepad: a physical pad is attached. Pass menu_open so the controls stay
   visible while navigating the menu. Drawing is in output pixels (the caller must have the logical size reset). */
void touch_draw(SDL_Renderer *r, int gamepad, int menu_open);
int touch_visible(int gamepad, int menu_open);

#endif
