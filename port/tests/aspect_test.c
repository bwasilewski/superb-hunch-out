/* What the Auto aspect picks for various screens, and the shapes the fixed choices give. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../aspect.h"

static int near(double a, double b) { return fabs(a - b) < 0.01; }

int main(void) {
    assert(aspect_auto_choice(9.0 / 20) == ASPECT_8_7);       /* portrait phone */
    assert(aspect_auto_choice(1240.0 / 1080) == ASPECT_8_7);  /* AYN Thor's lower screen */
    assert(aspect_auto_choice(4.0 / 3) == ASPECT_4_3);
    assert(aspect_auto_choice(16.0 / 10) == ASPECT_16_9);
    assert(aspect_auto_choice(16.0 / 9) == ASPECT_16_9);

    AspectShape s = aspect_shape(ASPECT_AUTO, 16.0 / 9, 0);
    assert(s.resolved == ASPECT_16_9 && s.extra > 0 && near(s.display, 16.0 / 9));
    s = aspect_shape(ASPECT_AUTO, 20.0 / 9, 0);               /* wider than the art: capped at 19:9, thin bars */
    assert(s.resolved == ASPECT_16_9 && near(s.display, 19.0 / 9));
    s = aspect_shape(ASPECT_AUTO, 0.45, 0);                   /* portrait */
    assert(s.resolved == ASPECT_8_7 && s.extra == 0 && near(s.display, 8.0 / 7));
    s = aspect_shape(ASPECT_AUTO, 4.0 / 3, 0);
    assert(s.resolved == ASPECT_4_3 && s.extra == 0 && near(s.display, 4.0 / 3));

    s = aspect_shape(ASPECT_8_7, 16.0 / 9, 0);                /* fixed choices ignore the screen */
    assert(s.extra == 0 && near(s.display, 8.0 / 7));
    s = aspect_shape(ASPECT_4_3, 0.5, 0);
    assert(s.extra == 0 && near(s.display, 4.0 / 3));
    s = aspect_shape(ASPECT_16_9, 1.0, 0);
    assert(s.extra > 0 && near(s.display, 16.0 / 9));
    s = aspect_shape(ASPECT_16_9, 1.0, 21.0 / 9);             /* a custom target may go past 19:9 */
    assert(s.extra == 128 && s.display > 19.0 / 9);         /* (21:9 needs more than the renderer's 512 columns, so it stops there) */

    assert(aspect_parse("8:7") == ASPECT_8_7 && aspect_parse("AUTO") == ASPECT_AUTO && aspect_parse("5:4") < 0);
    printf("aspect test: ok\n");
    return 0;
}
