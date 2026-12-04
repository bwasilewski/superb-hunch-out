/* Persistent video settings (~/.config/spo/video.cfg).
 *
 *     filter = crt            nearest | smooth | sharp | scanlines | crt
 *     aspect = auto           auto | 8:7 | 4:3 | 16:9   (auto: from the screen's shape; see aspect.h)
 *     face_buttons = auto     auto | swapped | normal   (pad reports A/B/X/Y by label, Nintendo-style, or by position)
 *     touch_controls = auto   auto | on | off   (on-screen buttons: auto = hidden while a gamepad is attached)
 *     integer_scale = off     on | off   (only whole-number scale factors, with black borders)
 *     rewind = 20             seconds of history kept for rewinding (0 = off)
 *     fast_forward = 4        speed while the fast-forward button is held: 2, 4 or 8
 *     pause_unfocused = off   on | off   (pause the game while the window is in the background)
 */
#ifndef SPO_SETTINGS_H
#define SPO_SETTINGS_H

typedef enum { FILTER_NEAREST, FILTER_SMOOTH, FILTER_SHARP, FILTER_SCANLINES, FILTER_CRT, FILTER_COUNT } Filter;

enum { FACE_AUTO, FACE_SWAP, FACE_NORMAL, FACE_COUNT };
enum { TOUCH_AUTO, TOUCH_ON, TOUCH_OFF, TOUCH_COUNT };
typedef struct { int filter, aspect, integer_scale, rewind, fast_forward, pause_unfocused, touch_controls, face_buttons; } Settings;   /* rewind: seconds of history, 0 = off */
extern Settings settings;


void settings_init(const char *path);      /* defaults, then the file (NULL = standard location) */
void settings_save(void);
const char *filter_name(int f);
int filter_parse(const char *name);        /* -1 if unknown */
const char *face_mode_name(int m);         /* "auto", "swapped", "normal" */
const char *touch_mode_name(int m);        /* "auto", "on", "off" */

#endif
