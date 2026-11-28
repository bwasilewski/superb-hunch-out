/* Player gloves / shorts colour customisation: parsing, config file, preset cycling.
 *
 * Config file (~/.config/spo/colors.cfg, or --colors-config FILE):
 *     gloves = red
 *     shorts = #ff8800
 * A value is "original", a preset name (see colors_preset_names), or a hex colour (RRGGBB, optional #).
 * --gloves X / --shorts X on the command line override the file.
 */
#ifndef SPO_COLORS_H
#define SPO_COLORS_H

/* Parse a colour spec to RGB555. Returns 1 and sets *out (-1 = original) on success. */
int colors_parse(const char *spec, int *out);

/* Load the config file (NULL = standard location), then apply the command-line overrides (may be NULL). */
void colors_init(const char *cfg_path, const char *gloves_arg, const char *shorts_arg);

/* Step to the next/previous preset for 0 = gloves, 1 = shorts; prints and saves the choice. */
void colors_cycle(int which, int dir);

const char *colors_describe(int which);       /* current value as text */
int colors_get(int which);                    /* current RGB555, or -1 for the original */
int colors_preset_count(void);
const char *colors_preset_name(int i);
int colors_preset_index(int which);           /* index of the current value among the presets, or -1 if custom */
void colors_set_preset(int which, int idx);   /* select a preset and save */
void colors_set_rgb555_ex(int which, int rgb555, int save);   /* select a custom colour (save to the config or not) */
void colors_list_presets(void);

#endif
