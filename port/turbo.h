/* Turbo (auto-repeat) and a one-slot button macro. Pure logic on pad masks (SNES $4218 layout), no SDL, so it can be
 * unit-tested. The front end feeds it the live pad once per *emulated* frame, so timing is frame-accurate even in
 * fast-forward.
 *
 * Config (~/.config/spo/turbo.cfg):
 *     enabled = off            on | off   turbo master switch (the "turbo" action toggles it)
 *     buttons = y b            SNES buttons that auto-repeat while held: up down left right b a y x l r select start
 *     rate = 3                 frames pressed, then the same released (1-10; 3 = 10 presses a second)
 *     macro = 0000*5 8000*3    the recorded macro as MASK*FRAMES runs (hex mask, decimal frames); written by the game
 *
 * Using turbo or a macro counts as assisted play.
 */
#ifndef SPO_TURBO_H
#define SPO_TURBO_H
#include <stdint.h>

typedef struct { int enabled, rate; uint16_t mask; } TurboCfg;
extern TurboCfg turbo_cfg;

#define MACRO_MAX_FRAMES 3600           /* one minute */

void turbo_init(const char *path);      /* defaults, then the file (NULL = standard location) */
void turbo_save(void);

/* Once per main-loop iteration while the game is running: the held state of the three actions (edge detected here). */
void turbo_actions(int toggle_held, int rec_held, int play_held);
/* Once per emulated frame: takes the live pad, returns the pad the game should see. */
uint16_t turbo_frame(uint16_t live);
/* A short message about what the last action did ("TURBO ON", "MACRO SAVED"), or NULL. Reading it clears it. */
const char *turbo_message(void);

int turbo_recording(void);
int turbo_playing(void);
int turbo_macro_frames(void);           /* length of the stored macro, 0 = none */
void turbo_macro_clear(void);           /* forget the macro (saved) */
void turbo_reset(void);                 /* stop recording / playing and clear the repeat phase (state load, rewind, ...) */
int turbo_assisted(void);               /* turbo is on, or a macro is playing */

/* Pad-mask <-> names, shared with the menu. */
const char *turbo_mask_name(uint16_t mask);          /* "Y B", "ALL FACE", ... for the menu's presets, else "CUSTOM" */
extern const uint16_t turbo_presets[];
extern const int turbo_preset_count;

#endif
