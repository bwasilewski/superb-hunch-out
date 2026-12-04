/* Picture shape: which aspect ratio the picture is shown in, and what that means for the renderer.
 *
 *   8:7    the original pixels, unstretched (256x224)
 *   4:3    the same 256x224 picture stretched to the shape it had on a TV
 *   16:9   widescreen: the PPU renders extra columns on each side (any ratio up to ASPECT_MAX via a custom target)
 *   auto   chosen from the screen's shape: portrait or close to 8:7 -> 8:7, close to 4:3 -> 4:3, wider -> widescreen
 *          matching the screen (up to 19:9; wider screens get thin bars)
 */
#ifndef SPO_ASPECT_H
#define SPO_ASPECT_H

enum { ASPECT_AUTO, ASPECT_8_7, ASPECT_4_3, ASPECT_16_9, ASPECT_COUNT };

#define ASPECT_MAX (19.0 / 9.0)        /* the backdrop art runs out past this */

typedef struct {
    int extra;                         /* columns the PPU adds on each side (0 = original 256 wide) */
    double display;                    /* width / height of the picture as shown */
    int resolved;                      /* the choice that was used (never ASPECT_AUTO) */
} AspectShape;

const char *aspect_name(int choice);   /* "auto", "8:7", "4:3", "16:9" */
int aspect_parse(const char *s);       /* -1 if unknown */

/* What Auto picks for a screen of this shape (width / height). */
int aspect_auto_choice(double screen);

/* The shape for a choice. 'screen' is the screen's width / height (used by Auto and to cap the widescreen ratio);
   'wide_target' is the widescreen ratio for ASPECT_16_9 (<= 0 means 16:9), or for Auto, a cap on the screen ratio. */
AspectShape aspect_shape(int choice, double screen, double wide_target);

#endif
