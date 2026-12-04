/* In-game options menu (player colours and video settings). Drawn into an ARGB overlay buffer that the front end blends
 * over the game picture; driven by the same pad mask the game reads, so keyboard and gamepad both work.
 *
 * The top level lists the pages (Video, Audio, Controls, Gameplay, Colors) and Reset game / Quit game / Close.
 *
 *   Up/Down      choose a row           Left/Right   change the value (presets), or adjust a slider
 *   A / Start    open a page, or edit a custom colour   B / Esc   back one level (from the top level: close)
 */
#ifndef SPO_MENU_H
#define SPO_MENU_H
#include <stdint.h>

void menu_open(void);
void menu_close(void);
int menu_active(void);
int menu_state_slot(void);                  /* the save-state slot (1-9) chosen in the menu or with the number keys */
void menu_set_state_slot(int slot);
void menu_set_resolved_aspect(int aspect);   /* what the Auto aspect picked (ASPECT_*), for the row's label */
int menu_capturing(void);        /* true while the controls screen waits for a key press; hotkeys should be ignored */

enum { MENU_COLORS_CHANGED = 1, MENU_VIDEO_CHANGED = 2, MENU_RESET_GAME = 4, MENU_QUIT = 8, MENU_SAVE_STATE = 16, MENU_LOAD_STATE = 32 };

/* Feed one frame of input: 'pad' is the SNES pad mask ($4218 layout), 'esc' is true on the frame Esc is
   pressed. Returns MENU_COLORS_CHANGED (redraw the game frame) and/or MENU_VIDEO_CHANGED (the filter,
   widescreen or scaling setting changed; rebuild the video output), MENU_RESET_GAME (the player confirmed
   "reset game": power-cycle the emulated console, keeping the save file) or MENU_QUIT (confirmed "quit game"). */
int menu_update(uint16_t pad, int esc);

/* Draw the menu into 'ov' (w*h ARGB pixels). The buffer is cleared first; untouched pixels stay transparent. */
void menu_draw(uint32_t *ov, int w, int h);

/* A small text banner in the top-left corner (cleared first), e.g. "<< REWIND". */
void menu_draw_banner(uint32_t *ov, int w, int h, const char *txt);

/* Alpha-blend an overlay (as drawn by menu_draw) over a frame, in place; for screenshots/tests. */
void menu_composite(uint32_t *fb, const uint32_t *ov, int count);

#endif
