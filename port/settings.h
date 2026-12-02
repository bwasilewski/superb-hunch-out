/* Persistent video settings (~/.config/spo/video.cfg).
 *
 *     filter = crt            nearest | smooth | sharp | scanlines | crt
 *     widescreen = on         on | off   (16:9 picture; off = the original 4:3)
 *     integer_scale = off     on | off   (only whole-number scale factors, with black borders)
 *     rewind = 20             seconds of history kept for rewinding (0 = off)
 *     fast_forward = 4        speed while the fast-forward button is held: 2, 4 or 8
 *     pause_unfocused = off   on | off   (pause the game while the window is in the background)
 */
#ifndef SPO_SETTINGS_H
#define SPO_SETTINGS_H

typedef enum { FILTER_NEAREST, FILTER_SMOOTH, FILTER_SHARP, FILTER_SCANLINES, FILTER_CRT, FILTER_COUNT } Filter;

typedef struct { int filter, widescreen, integer_scale, rewind, fast_forward, pause_unfocused; } Settings;   /* rewind: seconds of history, 0 = off */
extern Settings settings;

/* >= 0 while the front end has switched widescreen off by itself (portrait view): the value to write to the file
   instead, so the automatic change never overwrites the user's own choice. -1 otherwise. */
extern int settings_wide_override;

void settings_init(const char *path);      /* defaults, then the file (NULL = standard location) */
void settings_save(void);
const char *filter_name(int f);
int filter_parse(const char *name);        /* -1 if unknown */

#endif
