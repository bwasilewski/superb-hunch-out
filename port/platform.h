/* Where per-user files live. Header-only so the standalone test builds need no extra object.
 *
 * Config files: $SPO_CONFIG_DIR/NAME if set (the Android front end sets it to the app's private storage, and tests
 * can use it to stay out of ~/.config), else $XDG_CONFIG_HOME/spo/NAME, else ~/.config/spo/NAME, else ./NAME.
 * On Windows: %APPDATA%\spo\NAME (SPO_CONFIG_DIR still wins), else ./NAME. */
#ifndef PLATFORM_H
#define PLATFORM_H
#include <stdio.h>
#include <stdlib.h>

static inline void platform_config_path(char *out, size_t n, const char *name) {
    const char *d = getenv("SPO_CONFIG_DIR");
#ifdef _WIN32
    const char *a = getenv("APPDATA");
    if (d && *d) snprintf(out, n, "%s/%s", d, name);
    else if (a && *a) snprintf(out, n, "%s/spo/%s", a, name);
    else snprintf(out, n, "%s", name);
#else
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (d && *d) snprintf(out, n, "%s/%s", d, name);
    else if (x && *x) snprintf(out, n, "%s/spo/%s", x, name);
    else if (h && *h) snprintf(out, n, "%s/.config/spo/%s", h, name);
    else snprintf(out, n, "%s", name);
#endif
}
#endif
