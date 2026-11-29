/* rg_touch.c -- see rg_touch.h. Plumbing around PARENA's touch rules (packages/simulation/touch_rules.c, generated from
 * PARENA/stdlib/redgarden/touch_rules.prn): every "what does this finger mean" decision is a call into those rules; this
 * file only tracks fingers and turns the rules' answers into the SDL mouse/key/wheel events the desktop client already
 * understands. The arena's main.c stays the desktop code: it never sees a finger. */
#include "rg_touch.h"
#include "touch_rules.h"
#include <math.h>
#include <string.h>

#define ORBIT_SENS_PERMILLE 1500   /* two-finger orbit: touch travel is short, so a little more than 1:1 */

typedef struct { int active; SDL_FingerID id; float x0, y0, x, y; } Finger;

static int g_w = 1, g_h = 1;
static int g_reset_live;
static Uint8 g_keys[SDL_NUM_SCANCODES];

/* buttons: which finger holds which button */
static struct { int active; SDL_FingerID id; int btn; } g_held[RG_TOUCH_MAX_HELD];

/* world fingers: one = click/drag, two = zoom + orbit */
static Finger g_a, g_b;
static int g_a_dragging;        /* finger A passed the tap slop: the left button is down */
static int g_two;               /* the two-finger gesture is on (right button down on the virtual cursor) */
static int g_spent;             /* a two-finger gesture ended with one finger still down: ignore it until it lifts */
static float g_spread0;         /* finger distance at the last emitted wheel notch */
static float g_cx, g_cy;        /* virtual cursor the orbit drags (absolute, as main.c's right-drag reads it) */
static int g_mx, g_my;          /* where "the mouse" is: last world finger (hover, ground-target reticle) */
static Uint32 g_mbuttons;

static int short_edge(void) { return g_w < g_h ? g_w : g_h; }

static void push_motion(int x, int y) {
    SDL_Event m; SDL_zero(m);
    m.type = SDL_MOUSEMOTION; m.motion.which = 0; m.motion.state = g_mbuttons;
    m.motion.x = x; m.motion.y = y; m.motion.xrel = x - g_mx; m.motion.yrel = y - g_my;
    g_mx = x; g_my = y;
    SDL_PushEvent(&m);
}
static void push_button(Uint8 button, int down, int x, int y) {
    SDL_Event b; SDL_zero(b);
    b.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP; b.button.which = 0; b.button.button = button;
    b.button.state = down ? SDL_PRESSED : SDL_RELEASED; b.button.clicks = 1; b.button.x = x; b.button.y = y;
    if (down) g_mbuttons |= SDL_BUTTON(button); else g_mbuttons &= ~SDL_BUTTON(button);
    SDL_PushEvent(&b);
}
static void push_wheel(int y) {
    SDL_Event w; SDL_zero(w);
    w.type = SDL_MOUSEWHEEL; w.wheel.which = 0; w.wheel.y = y; w.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    SDL_PushEvent(&w);
}
/* Virtual cursor motion for the orbit drag: main.c diffs absolute x/y while the right button is down, and does not
 * care where the cursor is, so it lives on its own track and never moves the hover point. */
static void push_orbit(float dx, float dy) {
    SDL_Event m; SDL_zero(m);
    int ox = rgt_orbit_px((int)dx, ORBIT_SENS_PERMILLE), oy = rgt_orbit_px((int)dy, ORBIT_SENS_PERMILLE);
    if (!ox && !oy) return;
    g_cx += (float)ox; g_cy += (float)oy;
    m.type = SDL_MOUSEMOTION; m.motion.which = 0; m.motion.state = g_mbuttons;
    m.motion.x = (int)g_cx; m.motion.y = (int)g_cy; m.motion.xrel = ox; m.motion.yrel = oy;
    SDL_PushEvent(&m);
}

static const struct { SDL_Scancode sc; SDL_Keycode sym; } KEY_OF[] = {
    {SDL_SCANCODE_UNKNOWN, 0},
    {SDL_SCANCODE_Q, SDLK_q}, {SDL_SCANCODE_W, SDLK_w}, {SDL_SCANCODE_E, SDLK_e}, {SDL_SCANCODE_GRAVE, SDLK_BACKQUOTE},
    {SDL_SCANCODE_B, SDLK_b}, {SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}, {SDL_SCANCODE_TAB, SDLK_TAB}, {SDL_SCANCODE_R, SDLK_r},
};
static void push_key(int btn, int down) {
    if (btn <= 0 || btn >= (int)(sizeof KEY_OF / sizeof *KEY_OF)) return;
    SDL_Event k; SDL_zero(k);
    k.type = down ? SDL_KEYDOWN : SDL_KEYUP; k.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    k.key.keysym.scancode = KEY_OF[btn].sc; k.key.keysym.sym = KEY_OF[btn].sym;
    g_keys[KEY_OF[btn].sc] = (Uint8)down;
    SDL_PushEvent(&k);
}

static float spread(void) { float dx = (g_a.x - g_b.x) * g_w, dy = (g_a.y - g_b.y) * g_h; return sqrtf(dx * dx + dy * dy); }

static void end_two(void) {
    if (g_two) push_button(SDL_BUTTON_RIGHT, 0, (int)g_cx, (int)g_cy);
    g_two = 0;
}

void rg_touch_set_size(int w, int h) { if (w > 0 && h > 0) { g_w = w; g_h = h; } }
void rg_touch_set_reset_live(int live) { g_reset_live = live != 0; }

int rg_touch_handle(const SDL_Event *e) {
    if (e->type == SDL_WINDOWEVENT && (e->window.event == SDL_WINDOWEVENT_RESIZED || e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED))
        rg_touch_set_size(e->window.data1, e->window.data2);
    /* SDL's own touch->mouse emulation: the rules decide what a finger is, so those never reach the game. */
    if ((e->type == SDL_MOUSEMOTION && e->motion.which == SDL_TOUCH_MOUSEID) ||
        ((e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) && e->button.which == SDL_TOUCH_MOUSEID) ||
        (e->type == SDL_MOUSEWHEEL && e->wheel.which == SDL_TOUCH_MOUSEID))
        return 1;
    if (e->type != SDL_FINGERDOWN && e->type != SDL_FINGERMOTION && e->type != SDL_FINGERUP) return 0;

    const SDL_TouchFingerEvent *f = &e->tfinger;
    int px = (int)(f->x * (float)g_w), py = (int)(f->y * (float)g_h);

    if (e->type == SDL_FINGERDOWN) {
        int btn = rgt_button_at(px, py, g_w, g_h, g_reset_live);
        if (btn) {
            for (int i = 0; i < RG_TOUCH_MAX_HELD; i++)
                if (!g_held[i].active) { g_held[i].active = 1; g_held[i].id = f->fingerId; g_held[i].btn = btn; break; }
            push_key(btn, 1);
            return 1;
        }
        if (!g_a.active && !g_spent) {
            g_a = (Finger){1, f->fingerId, f->x, f->y, f->x, f->y}; g_a_dragging = 0;
            push_motion(px, py);                       /* hover follows the finger at once */
        } else if (g_a.active && !g_b.active && !g_spent) {
            g_b = (Finger){1, f->fingerId, f->x, f->y, f->x, f->y};
            if (g_a_dragging) { push_button(SDL_BUTTON_LEFT, 0, g_mx, g_my); g_a_dragging = 0; }   /* a drag became a gesture: end it where it was */
            g_two = 1; g_spread0 = spread();
            g_cx = (float)g_w * 0.5f; g_cy = (float)g_h * 0.5f;
            push_button(SDL_BUTTON_RIGHT, 1, (int)g_cx, (int)g_cy);
        }
        return 1;
    }

    if (e->type == SDL_FINGERMOTION) {
        if (g_two && ((g_a.active && f->fingerId == g_a.id) || (g_b.active && f->fingerId == g_b.id))) {
            Finger *m = f->fingerId == g_a.id ? &g_a : &g_b;
            float ox = (g_a.x + g_b.x) * 0.5f, oy = (g_a.y + g_b.y) * 0.5f;
            m->x = f->x; m->y = f->y;
            float nx = (g_a.x + g_b.x) * 0.5f, ny = (g_a.y + g_b.y) * 0.5f;
            push_orbit((nx - ox) * (float)g_w, (ny - oy) * (float)g_h);
            float s = spread();
            int steps = rgt_pinch_wheel_steps((int)(s - g_spread0), short_edge());
            if (steps) { push_wheel(steps); g_spread0 += (float)(steps * rgt_pinch_step_px(short_edge())); }
            return 1;
        }
        if (g_a.active && f->fingerId == g_a.id && !g_two) {
            g_a.x = f->x; g_a.y = f->y;
            int x0 = (int)(g_a.x0 * (float)g_w), y0 = (int)(g_a.y0 * (float)g_h);
            if (!g_a_dragging && !rgt_is_tap(px - x0, py - y0, short_edge())) {
                g_a_dragging = 1;                       /* box-select / slider: press where the finger landed */
                push_motion(x0, y0); push_button(SDL_BUTTON_LEFT, 1, x0, y0);
            }
            push_motion(px, py);
        }
        return 1;
    }

    /* SDL_FINGERUP */
    for (int i = 0; i < RG_TOUCH_MAX_HELD; i++)
        if (g_held[i].active && g_held[i].id == f->fingerId) { push_key(g_held[i].btn, 0); g_held[i].active = 0; return 1; }
    if (g_two && ((g_a.active && f->fingerId == g_a.id) || (g_b.active && f->fingerId == g_b.id))) {
        end_two();
        if (f->fingerId == g_a.id) g_a = g_b;
        memset(&g_b, 0, sizeof g_b);
        g_spent = g_a.active;                           /* the other finger stays down: it is not a new click */
        if (!g_spent) memset(&g_a, 0, sizeof g_a);
        return 1;
    }
    if (g_a.active && f->fingerId == g_a.id) {
        if (g_spent) { g_spent = 0; memset(&g_a, 0, sizeof g_a); return 1; }
        if (g_a_dragging) push_button(SDL_BUTTON_LEFT, 0, px, py);
        else { push_motion(px, py); push_button(SDL_BUTTON_LEFT, 1, px, py); push_button(SDL_BUTTON_LEFT, 0, px, py); }  /* the tap = one click */
        memset(&g_a, 0, sizeof g_a); g_a_dragging = 0;
    }
    return 1;
}

const Uint8 *rg_touch_keys(void) {
    static Uint8 merged[SDL_NUM_SCANCODES];
    const Uint8 *real = SDL_GetKeyboardState(NULL);
    for (int i = 0; i < SDL_NUM_SCANCODES; i++) merged[i] = (Uint8)(real[i] | g_keys[i]);
    return merged;
}

Uint32 rg_touch_mouse_state(int *x, int *y) {
    if (x) *x = g_mx;
    if (y) *y = g_my;
    return g_mbuttons;
}

int rg_touch_button_held(int btn) {
    for (int i = 0; i < RG_TOUCH_MAX_HELD; i++) if (g_held[i].active && g_held[i].btn == btn) return 1;
    return 0;
}
void rg_touch_size(int *w, int *h) { *w = g_w; *h = g_h; }
