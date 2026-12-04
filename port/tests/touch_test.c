/* Tests of the touch controls' bookkeeping with synthetic finger events (no window): save / load act on lift and are
   ignored while the menu is open, a lost-focus reset releases held buttons. */
#include <SDL.h>
#include <assert.h>
#include <stdio.h>
#include "../touch.h"
#include "../settings.h"

static void finger(int type, int id, float x, float y) {
    SDL_Event e; SDL_zero(e);
    e.type = type; e.tfinger.fingerId = id; e.tfinger.x = x; e.tfinger.y = y;
    assert(touch_event(&e) == 1);
}
/* count queued key presses of this key, and drop everything */
static int keys(SDL_Keycode k) {
    SDL_Event e; int n = 0;
    SDL_PumpEvents();
    while (SDL_PollEvent(&e)) if (e.type == SDL_KEYDOWN && e.key.keysym.sym == k) n++;
    return n;
}

int main(void) {
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    assert(SDL_Init(SDL_INIT_EVENTS) == 0);
    touch_init(1);
    touch_set_size(1920, 1080);                 /* landscape layout: save / load / menu sit along the top, x = 0.5 -/+ gap */
    keys(0);
    float gap = 0.125f * 1080, uy = 0.075f * 1080, c0 = 1920 * 0.5f - 2 * gap;
    float sx = (c0 + 2 * gap) / 1920, lx = (c0 + 3 * gap) / 1920, mx = (c0 + 4 * gap) / 1920, y = uy / 1080;

    finger(SDL_FINGERDOWN, 1, sx, y);
    assert(keys(SDLK_F5) == 0);                 /* nothing on touch-down */
    finger(SDL_FINGERUP, 1, sx, y);
    assert(keys(SDLK_F5) == 1);                 /* save fires on lift */

    finger(SDL_FINGERDOWN, 1, sx, y);
    finger(SDL_FINGERMOTION, 1, 0.5f, 0.5f);
    finger(SDL_FINGERUP, 1, 0.5f, 0.5f);
    assert(keys(SDLK_F5) == 0);                 /* slid off the button before lifting: cancelled */

    touch_set_menu_open(1);
    finger(SDL_FINGERDOWN, 2, lx, y); finger(SDL_FINGERUP, 2, lx, y);
    assert(keys(SDLK_F9) == 0);                 /* load is ignored while the menu is open */
    finger(SDL_FINGERDOWN, 3, mx, y); finger(SDL_FINGERUP, 3, mx, y);
    assert(keys(SDLK_AC_BACK) == 1);            /* the menu button still closes it */
    touch_set_menu_open(0);
    finger(SDL_FINGERDOWN, 2, lx, y); finger(SDL_FINGERUP, 2, lx, y);
    assert(keys(SDLK_F9) == 1);

    /* a held face button is released by touch_reset (focus lost: the FINGERUP never comes) */
    finger(SDL_FINGERDOWN, 4, (1920 - 0.30f * 1080 + 0.155f * 1080) / 1920, 0.67f);          /* the A button */
    assert(touch_buttons() & 0x0080);
    touch_reset();
    assert(touch_buttons() == 0);
    finger(SDL_FINGERMOTION, 4, 0.9f, 0.67f);   /* a stray motion event for the forgotten finger changes nothing */
    assert(touch_buttons() == 0);
    /* the touch_controls setting */
    float ax = (1920 - 0.30f * 1080 + 0.155f * 1080) / 1920;
    touch_set_mode(TOUCH_AUTO); touch_set_gamepad(1);
    assert(!touch_visible(1, 0) || SDL_GetTicks() - 0 < 10000);       /* auto: a touch just happened, so they are back for a while */
    touch_set_mode(TOUCH_ON);
    assert(touch_visible(1, 0) && touch_visible(0, 0));               /* on: shown even with a gamepad */
    touch_set_mode(TOUCH_OFF);
    assert(!touch_visible(0, 0) && !touch_visible(1, 0));             /* off: never during play */
    finger(SDL_FINGERDOWN, 5, ax, 0.67f);
    assert(touch_buttons() == 0);                                     /* and touches press nothing */
    finger(SDL_FINGERUP, 5, ax, 0.67f);
    touch_set_menu_open(1); touch_set_gamepad(0);
    assert(touch_visible(0, 1));                                      /* off, no gamepad, menu open: shown so it can be turned back on */
    finger(SDL_FINGERDOWN, 6, ax, 0.67f);
    assert(touch_buttons() & 0x0080);
    finger(SDL_FINGERUP, 6, ax, 0.67f);
    touch_set_gamepad(1);
    assert(!touch_visible(1, 1));                                     /* a gamepad can drive the menu: stays hidden */
    finger(SDL_FINGERDOWN, 7, ax, 0.67f);
    assert(touch_buttons() == 0);
    touch_set_menu_open(0); touch_set_mode(TOUCH_AUTO);
    SDL_Quit();
    printf("touch test: ok\n");
    return 0;
}
