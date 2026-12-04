#include "aspect.h"
#include <string.h>
#include <strings.h>

#define MAX_EXTRA 128                  /* PPU_MAX_EXTRA */

static const char *names[ASPECT_COUNT] = { "auto", "8:7", "4:3", "16:9" };
const char *aspect_name(int c) { return c >= 0 && c < ASPECT_COUNT ? names[c] : "?"; }
int aspect_parse(const char *s) {
    for (int i = 0; i < ASPECT_COUNT; i++) if (!strcasecmp(s, names[i])) return i;
    return -1;
}

int aspect_auto_choice(double screen) {
    if (screen < 1.22) return ASPECT_8_7;          /* portrait, square, or near 8:7 (the AYN Thor's lower screen) */
    if (screen < 1.5) return ASPECT_4_3;
    return ASPECT_16_9;
}

static AspectShape wide(double target, int resolved, int cap) {
    if (target < 8.0 / 7.0) target = 8.0 / 7.0;
    if (cap && target > ASPECT_MAX) target = ASPECT_MAX;
    int ex = (int)((224.0 * target - 256) / 2 + 0.5);
    if (ex < 0) ex = 0;
    if (ex > MAX_EXTRA) ex = MAX_EXTRA;
    AspectShape s = { ex, (256 + 2 * ex) / 224.0, resolved };
    return s;
}

AspectShape aspect_shape(int choice, double screen, double wide_target) {
    if (screen <= 0) screen = 16.0 / 9;
    if (choice == ASPECT_AUTO) {
        choice = aspect_auto_choice(screen);
        if (choice == ASPECT_16_9) return wide(screen, choice, 1);       /* match the screen, up to the art's limit */
    }
    if (choice == ASPECT_8_7) { AspectShape s = { 0, 256.0 / 224, choice }; return s; }
    if (choice == ASPECT_4_3) { AspectShape s = { 0, 4.0 / 3, choice }; return s; }
    return wide(wide_target > 0 ? wide_target : 16.0 / 9, ASPECT_16_9, 0);
}
