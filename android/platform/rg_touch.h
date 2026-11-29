#ifndef REDGARDEN_RG_TOUCH_H
#define REDGARDEN_RG_TOUCH_H
/* rg_touch.h -- fingers -> the mouse/keys/wheel the arena client already reads. Decisions: PARENA's touch rules
 * (PARENA/stdlib/redgarden/touch_rules.prn). Android only; main.c reaches this through the __ANDROID__ block at its top. */
#include <SDL2/SDL.h>

#define RG_TOUCH_MAX_HELD 8

int rg_touch_handle(const SDL_Event *e);          /* 1 = consumed (finger events, SDL's own touch-mouse emulation) */
const Uint8 *rg_touch_keys(void);                 /* SDL_GetKeyboardState + held on-screen buttons (Tab) */
Uint32 rg_touch_mouse_state(int *x, int *y);      /* the last world finger, not the last button press */
void rg_touch_set_size(int w, int h);
void rg_touch_size(int *w, int *h);
void rg_touch_set_reset_live(int live);           /* host: is the match over (the reset button exists)? */
int rg_touch_button_held(int btn);                /* for drawing pressed buttons */
#endif
