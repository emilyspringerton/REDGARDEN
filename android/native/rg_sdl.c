/* rg_sdl.c -- libSDL2.so for RED GARDEN's no-Java Android build. A copy of SHANKPIT/android-og/native/og_sdl.c (the build
 * that runs on the founder's tablet) plus the SDL calls the arena client adds: SDL_QueueAudio (it queues synthesized tones
 * instead of using a callback), cursors (no pointer on a phone: real objects, no effect) and SDL_GL_DeleteContext.
 * Keep the two in step: a fix in one is a fix for the other.
 *
 * Original header:
 * Founder: "NO JAVA JUST GIVE ME A NATIVE ANDROID WRAPPER". Real SDL2 on Android cannot run without its SDLActivity Java
 * (window, input, audio and assets all come through JNI calls into it). So this file is a drop-in libSDL2.so implementing
 * exactly the SDL2 calls the lobby makes, on the platform's own C APIs instead:
 *   window + GL   ANativeWindow + EGL (ES2 context, which gl4es then drives)
 *   input         AInputQueue via native_app_glue  -> SDL finger events (+ SDL-style mouse emulation for menus) and keys
 *   audio         AAudio callback stream           -> the lobby's SDL audio callback
 *   files         AAssetManager for relative paths (APK assets), stdio for absolute ones
 *   threads etc.  pthreads / clock_gettime / __atomic
 * The activity is the framework's android.app.NativeActivity (android:hasCode="false"): no Java in the APK at all.
 * The lobby source is unchanged; it still includes the real SDL2 headers for types and constants.
 *
 * Deliberate limits (see android-og/README.md): no game controllers (always 0 pads), no clipboard, text input is hardware/IME
 * key events only, the navigation bar stays visible (hiding it needs a UI-thread Java call). OS glue, not a core dep: plain C,
 * per the PARENA-first rule's "not a license to reimplement the OS" clause. */
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#undef SDL_CreateThread
#undef SDL_memset
#include <EGL/egl.h>
#include <aaudio/AAudio.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <android/window.h>
#include <android_native_app_glue.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define TAG "REDGARDEN"

static struct android_app *g_app;

/* ---- errors, logging, time, memory -------------------------------------------------------------------------------- */
static char g_err[256];
int SDL_SetError(SDL_PRINTF_FORMAT_STRING const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(g_err, sizeof g_err, fmt, ap); va_end(ap); return -1;
}
const char *SDL_GetError(void) { return g_err; }
void SDL_Log(SDL_PRINTF_FORMAT_STRING const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); __android_log_vprint(ANDROID_LOG_INFO, TAG, fmt, ap); va_end(ap);
}
void SDL_free(void *p) { free(p); }
void *SDL_malloc(size_t n) { return malloc(n); }
void *SDL_memset(void *d, int c, size_t n) { return memset(d, c, n); }

static struct timespec g_t0;
static void ensure_t0(void) { if (!g_t0.tv_sec && !g_t0.tv_nsec) clock_gettime(CLOCK_MONOTONIC, &g_t0); }
Uint32 SDL_GetTicks(void) {
    ensure_t0(); struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (Uint32)((t.tv_sec - g_t0.tv_sec) * 1000 + (t.tv_nsec - g_t0.tv_nsec) / 1000000);
}
Uint64 SDL_GetTicks64(void) { return SDL_GetTicks(); }
void SDL_Delay(Uint32 ms) { struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L}; while (nanosleep(&t, &t) != 0) {} }

static int g_touch_mouse = 1;
SDL_bool SDL_SetHint(const char *name, const char *value) {
    if (name && value && !strcmp(name, SDL_HINT_TOUCH_MOUSE_EVENTS)) g_touch_mouse = strcmp(value, "0") != 0;
    return SDL_TRUE;   /* orientation is the manifest's job; back is never trapped (the system finishes the activity) */
}
int SDL_Init(Uint32 f) { (void)f; ensure_t0(); return 0; }
int SDL_InitSubSystem(Uint32 f) { (void)f; return 0; }

/* ---- threads, mutexes, atomics --------------------------------------------------------------------------------- */
struct SDL_Thread { pthread_t t; SDL_ThreadFunction fn; void *data; int status; };
struct SDL_mutex { pthread_mutex_t m; };
static void *thread_tramp(void *a) { SDL_Thread *t = a; t->status = t->fn(t->data); return NULL; }
SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data) {
    SDL_Thread *t = calloc(1, sizeof *t); if (!t) return NULL;
    t->fn = fn; t->data = data;
    if (pthread_create(&t->t, NULL, thread_tramp, t)) { free(t); SDL_SetError("pthread_create failed"); return NULL; }
    if (name) pthread_setname_np(t->t, name);
    return t;
}
void SDL_DetachThread(SDL_Thread *t) { if (t) pthread_detach(t->t); /* the struct leaks by design: SDL's semantics */ }
void SDL_WaitThread(SDL_Thread *t, int *status) { if (!t) return; pthread_join(t->t, NULL); if (status) *status = t->status; free(t); }
SDL_mutex *SDL_CreateMutex(void) {
    SDL_mutex *m = calloc(1, sizeof *m); if (!m) return NULL;
    pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);  /* SDL's are recursive */
    pthread_mutex_init(&m->m, &a); pthread_mutexattr_destroy(&a); return m;
}
void SDL_DestroyMutex(SDL_mutex *m) { if (m) { pthread_mutex_destroy(&m->m); free(m); } }
int SDL_LockMutex(SDL_mutex *m) { return m ? pthread_mutex_lock(&m->m) : -1; }
int SDL_UnlockMutex(SDL_mutex *m) { return m ? pthread_mutex_unlock(&m->m) : -1; }
int SDL_AtomicSet(SDL_atomic_t *a, int v) { return __atomic_exchange_n(&a->value, v, __ATOMIC_SEQ_CST); }
int SDL_AtomicGet(SDL_atomic_t *a) { return __atomic_load_n(&a->value, __ATOMIC_SEQ_CST); }

/* ---- files: relative path = APK asset, absolute = disk ---------------------------------------------------------- */
static Sint64 rw_asset_size(SDL_RWops *c) { return AAsset_getLength64((AAsset *)c->hidden.unknown.data1); }
static Sint64 rw_asset_seek(SDL_RWops *c, Sint64 o, int w) { return AAsset_seek64((AAsset *)c->hidden.unknown.data1, o, w); }
static size_t rw_asset_read(SDL_RWops *c, void *p, size_t sz, size_t n) {
    if (!sz) return 0; int r = AAsset_read((AAsset *)c->hidden.unknown.data1, p, sz * n); return r > 0 ? (size_t)r / sz : 0;
}
static size_t rw_no_write(SDL_RWops *c, const void *p, size_t sz, size_t n) { (void)c; (void)p; (void)sz; (void)n; return 0; }
static int rw_asset_close(SDL_RWops *c) { AAsset_close((AAsset *)c->hidden.unknown.data1); free(c); return 0; }
static Sint64 rw_file_size(SDL_RWops *c) {
    FILE *f = c->hidden.unknown.data1; long at = ftell(f); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, at, SEEK_SET); return n;
}
static Sint64 rw_file_seek(SDL_RWops *c, Sint64 o, int w) { FILE *f = c->hidden.unknown.data1; return fseek(f, (long)o, w) ? -1 : ftell(f); }
static size_t rw_file_read(SDL_RWops *c, void *p, size_t sz, size_t n) { return fread(p, sz, n, c->hidden.unknown.data1); }
static size_t rw_file_write(SDL_RWops *c, const void *p, size_t sz, size_t n) { return fwrite(p, sz, n, c->hidden.unknown.data1); }
static int rw_file_close(SDL_RWops *c) { fclose(c->hidden.unknown.data1); free(c); return 0; }

SDL_RWops *SDL_RWFromFile(const char *path, const char *mode) {
    SDL_RWops *c = calloc(1, sizeof *c); if (!c) return NULL;
    if (path[0] != '/' && g_app) {
        AAsset *a = AAssetManager_open(g_app->activity->assetManager, path, AASSET_MODE_STREAMING);
        if (!a) { free(c); SDL_SetError("no asset %s", path); return NULL; }
        c->size = rw_asset_size; c->seek = rw_asset_seek; c->read = rw_asset_read; c->write = rw_no_write; c->close = rw_asset_close;
        c->hidden.unknown.data1 = a; return c;
    }
    FILE *f = fopen(path, mode);
    if (!f) { free(c); SDL_SetError("cannot open %s", path); return NULL; }
    c->size = rw_file_size; c->seek = rw_file_seek; c->read = rw_file_read; c->write = rw_file_write; c->close = rw_file_close;
    c->hidden.unknown.data1 = f; return c;
}
size_t SDL_RWread(SDL_RWops *c, void *p, size_t sz, size_t n) { return c->read(c, p, sz, n); }
int SDL_RWclose(SDL_RWops *c) { return c->close(c); }
void *SDL_LoadFile(const char *path, size_t *len) {
    SDL_RWops *c = SDL_RWFromFile(path, "rb"); if (!c) return NULL;
    size_t cap = 65536, n = 0; char *b = malloc(cap + 1);
    for (size_t r; b && (r = c->read(c, b + n, 1, cap - n)) > 0;) {
        n += r; if (n == cap) { char *nb = realloc(b, cap * 2 + 1); if (!nb) { free(b); b = NULL; break; } b = nb; cap *= 2; }
    }
    c->close(c);
    if (b) b[n] = 0;
    if (len) *len = n;
    return b;
}
const char *SDL_AndroidGetInternalStoragePath(void) { return g_app ? g_app->activity->internalDataPath : NULL; }
char *SDL_GetBasePath(void) { SDL_SetError("That operation is not supported"); return NULL; }  /* as real SDL on Android */

/* ---- events ----------------------------------------------------------------------------------------------------- */
#define QN 1024
static SDL_Event g_q[QN];
static int g_qh, g_qt;
static pthread_mutex_t g_qm = PTHREAD_MUTEX_INITIALIZER;
int SDL_PushEvent(SDL_Event *e) {
    pthread_mutex_lock(&g_qm);
    int nt = (g_qt + 1) % QN, ok = nt != g_qh;
    if (ok) { g_q[g_qt] = *e; if (!g_q[g_qt].common.timestamp) g_q[g_qt].common.timestamp = SDL_GetTicks(); g_qt = nt; }
    pthread_mutex_unlock(&g_qm);
    return ok ? 1 : 0;
}

static Uint8 g_keys[SDL_NUM_SCANCODES];
static SDL_Keymod g_mod;
static int g_text_on, g_rel_mouse;
static int g_mx, g_my; static Uint32 g_mbuttons;
const Uint8 *SDL_GetKeyboardState(int *n) { if (n) *n = SDL_NUM_SCANCODES; return g_keys; }
SDL_Keymod SDL_GetModState(void) { return g_mod; }
Uint32 SDL_GetMouseState(int *x, int *y) { if (x) *x = g_mx; if (y) *y = g_my; return g_mbuttons; }
int SDL_SetRelativeMouseMode(SDL_bool on) { g_rel_mouse = on ? 1 : 0; return 0; }
SDL_bool SDL_GetRelativeMouseMode(void) { return g_rel_mouse ? SDL_TRUE : SDL_FALSE; }
void SDL_StartTextInput(void) { g_text_on = 1; if (g_app) ANativeActivity_showSoftInput(g_app->activity, ANATIVEACTIVITY_SHOW_SOFT_INPUT_IMPLICIT); }
void SDL_StopTextInput(void) { g_text_on = 0; if (g_app) ANativeActivity_hideSoftInput(g_app->activity, 0); }

static SDL_Scancode scancode_of(int32_t k) {
    if (k >= AKEYCODE_A && k <= AKEYCODE_Z) return (SDL_Scancode)(SDL_SCANCODE_A + (k - AKEYCODE_A));
    if (k >= AKEYCODE_1 && k <= AKEYCODE_9) return (SDL_Scancode)(SDL_SCANCODE_1 + (k - AKEYCODE_1));
    if (k >= AKEYCODE_F1 && k <= AKEYCODE_F12) return (SDL_Scancode)(SDL_SCANCODE_F1 + (k - AKEYCODE_F1));
    switch (k) {
    case AKEYCODE_0: return SDL_SCANCODE_0;
    case AKEYCODE_SPACE: return SDL_SCANCODE_SPACE;          case AKEYCODE_ENTER: return SDL_SCANCODE_RETURN;
    case AKEYCODE_ESCAPE: return SDL_SCANCODE_ESCAPE;        case AKEYCODE_TAB: return SDL_SCANCODE_TAB;
    case AKEYCODE_DEL: return SDL_SCANCODE_BACKSPACE;        case AKEYCODE_FORWARD_DEL: return SDL_SCANCODE_DELETE;
    case AKEYCODE_DPAD_UP: return SDL_SCANCODE_UP;           case AKEYCODE_DPAD_DOWN: return SDL_SCANCODE_DOWN;
    case AKEYCODE_DPAD_LEFT: return SDL_SCANCODE_LEFT;       case AKEYCODE_DPAD_RIGHT: return SDL_SCANCODE_RIGHT;
    case AKEYCODE_SHIFT_LEFT: return SDL_SCANCODE_LSHIFT;    case AKEYCODE_SHIFT_RIGHT: return SDL_SCANCODE_RSHIFT;
    case AKEYCODE_CTRL_LEFT: return SDL_SCANCODE_LCTRL;      case AKEYCODE_CTRL_RIGHT: return SDL_SCANCODE_RCTRL;
    case AKEYCODE_ALT_LEFT: return SDL_SCANCODE_LALT;        case AKEYCODE_ALT_RIGHT: return SDL_SCANCODE_RALT;
    case AKEYCODE_LEFT_BRACKET: return SDL_SCANCODE_LEFTBRACKET; case AKEYCODE_RIGHT_BRACKET: return SDL_SCANCODE_RIGHTBRACKET;
    case AKEYCODE_MINUS: return SDL_SCANCODE_MINUS;          case AKEYCODE_EQUALS: return SDL_SCANCODE_EQUALS;
    case AKEYCODE_COMMA: return SDL_SCANCODE_COMMA;          case AKEYCODE_PERIOD: return SDL_SCANCODE_PERIOD;
    case AKEYCODE_SLASH: return SDL_SCANCODE_SLASH;          case AKEYCODE_SEMICOLON: return SDL_SCANCODE_SEMICOLON;
    case AKEYCODE_APOSTROPHE: return SDL_SCANCODE_APOSTROPHE; case AKEYCODE_GRAVE: return SDL_SCANCODE_GRAVE;
    case AKEYCODE_BACKSLASH: return SDL_SCANCODE_BACKSLASH;
    default: return SDL_SCANCODE_UNKNOWN;
    }
}
const char *SDL_GetScancodeName(SDL_Scancode s) {
    static char one[2];
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) { one[0] = (char)('A' + (s - SDL_SCANCODE_A)); return one; }
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) { one[0] = (char)('1' + (s - SDL_SCANCODE_1)); return one; }
    switch (s) {
    case SDL_SCANCODE_0: return "0"; case SDL_SCANCODE_SPACE: return "Space"; case SDL_SCANCODE_RETURN: return "Return";
    case SDL_SCANCODE_ESCAPE: return "Escape"; case SDL_SCANCODE_TAB: return "Tab"; case SDL_SCANCODE_LSHIFT: return "Left Shift";
    case SDL_SCANCODE_LCTRL: return "Left Ctrl"; case SDL_SCANCODE_LEFT: return "Left"; case SDL_SCANCODE_RIGHT: return "Right";
    case SDL_SCANCODE_UP: return "Up"; case SDL_SCANCODE_DOWN: return "Down";
    case SDL_SCANCODE_LEFTBRACKET: return "["; case SDL_SCANCODE_RIGHTBRACKET: return "]";
    default: return "";
    }
}
/* Printable ASCII for a key, for SDL_TEXTINPUT while text input is on (hardware keyboard / IMEs that send key events). */
static char ascii_of(SDL_Scancode s, int shift) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return (char)((shift ? 'A' : 'a') + (s - SDL_SCANCODE_A));
    static const char dig[] = "1234567890", sdig[] = "!@#$%^&*()";
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_0) return (shift ? sdig : dig)[s - SDL_SCANCODE_1];
    switch (s) {
    case SDL_SCANCODE_SPACE: return ' ';        case SDL_SCANCODE_MINUS: return shift ? '_' : '-';
    case SDL_SCANCODE_EQUALS: return shift ? '+' : '='; case SDL_SCANCODE_COMMA: return shift ? '<' : ',';
    case SDL_SCANCODE_PERIOD: return shift ? '>' : '.'; case SDL_SCANCODE_SLASH: return shift ? '?' : '/';
    case SDL_SCANCODE_SEMICOLON: return shift ? ':' : ';'; case SDL_SCANCODE_APOSTROPHE: return shift ? '"' : '\'';
    case SDL_SCANCODE_LEFTBRACKET: return shift ? '{' : '['; case SDL_SCANCODE_RIGHTBRACKET: return shift ? '}' : ']';
    default: return 0;
    }
}

/* ---- window + EGL ----------------------------------------------------------------------------------------------- */
struct SDL_Window { int id; };
static SDL_Window g_win = {1};
static int g_win_made;
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLConfig g_cfg;
static EGLSurface g_surf = EGL_NO_SURFACE;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static int g_cur;              /* our context is current (per SDL's view) */
static int g_w, g_h;           /* last size reported to the game */
static int g_attr_depth = 16, g_attr_stencil = 0, g_attr_major = 2, g_attr_samples = 0;

static void push_window_event(Uint8 what, int a, int b) {
    SDL_Event e; memset(&e, 0, sizeof e);
    e.type = SDL_WINDOWEVENT; e.window.windowID = 1; e.window.event = what; e.window.data1 = a; e.window.data2 = b;
    SDL_PushEvent(&e);
}
static void make_surface(void) {
    if (g_dpy == EGL_NO_DISPLAY || !g_app || !g_app->window || g_surf != EGL_NO_SURFACE) return;
    EGLint vis = 0; eglGetConfigAttrib(g_dpy, g_cfg, EGL_NATIVE_VISUAL_ID, &vis);
    ANativeWindow_setBuffersGeometry(g_app->window, 0, 0, vis);
    g_surf = eglCreateWindowSurface(g_dpy, g_cfg, g_app->window, NULL);
    if (g_surf == EGL_NO_SURFACE) { __android_log_print(ANDROID_LOG_ERROR, TAG, "eglCreateWindowSurface failed 0x%x", eglGetError()); return; }
    if (g_ctx != EGL_NO_CONTEXT) eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx);
}
static void drop_surface(void) {
    if (g_surf == EGL_NO_SURFACE) return;
    eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(g_dpy, g_surf); g_surf = EGL_NO_SURFACE;
}
static void cur_size(int *w, int *h) {
    *w = g_app && g_app->window ? ANativeWindow_getWidth(g_app->window) : g_w;
    *h = g_app && g_app->window ? ANativeWindow_getHeight(g_app->window) : g_h;
}

/* ---- input ------------------------------------------------------------------------------------------------------ */
#define MAXP 10
static struct { int32_t id; float x, y; int used; } g_ptr[MAXP];
static int32_t g_mouse_finger = -1;   /* the finger SDL-style mouse emulation follows */

static int ptr_slot(int32_t id, int make) {
    for (int i = 0; i < MAXP; i++) if (g_ptr[i].used && g_ptr[i].id == id) return i;
    if (!make) return -1;
    for (int i = 0; i < MAXP; i++) if (!g_ptr[i].used) { g_ptr[i].used = 1; g_ptr[i].id = id; return i; }
    return -1;
}
static void mouse_emul(Uint32 type, float px, float py) {
    if (!g_touch_mouse) return;
    SDL_Event m; memset(&m, 0, sizeof m);
    int x = (int)px, y = (int)py;
    if (type == SDL_MOUSEMOTION) {
        m.type = SDL_MOUSEMOTION; m.motion.windowID = 1; m.motion.which = SDL_TOUCH_MOUSEID;
        m.motion.x = x; m.motion.y = y; m.motion.xrel = x - g_mx; m.motion.yrel = y - g_my; m.motion.state = g_mbuttons;
    } else {
        if (type == SDL_MOUSEBUTTONDOWN) g_mbuttons |= SDL_BUTTON_LMASK; else g_mbuttons &= ~SDL_BUTTON_LMASK;
        m.type = type; m.button.windowID = 1; m.button.which = SDL_TOUCH_MOUSEID; m.button.button = SDL_BUTTON_LEFT;
        m.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED; m.button.clicks = 1; m.button.x = x; m.button.y = y;
    }
    g_mx = x; g_my = y;
    SDL_PushEvent(&m);
}
static void finger(Uint32 type, int32_t id, float px, float py, float pressure) {
    int w, h; cur_size(&w, &h); if (w <= 0 || h <= 0) return;
    int s = ptr_slot(id, type == SDL_FINGERDOWN); if (s < 0) return;
    float nx = px / (float)w, ny = py / (float)h;
    SDL_Event e; memset(&e, 0, sizeof e);
    e.type = type; e.tfinger.touchId = 1; e.tfinger.fingerId = id; e.tfinger.windowID = 1;
    e.tfinger.x = nx; e.tfinger.y = ny; e.tfinger.pressure = pressure;
    e.tfinger.dx = type == SDL_FINGERDOWN ? 0 : nx - g_ptr[s].x; e.tfinger.dy = type == SDL_FINGERDOWN ? 0 : ny - g_ptr[s].y;
    if (type == SDL_FINGERMOTION && e.tfinger.dx == 0 && e.tfinger.dy == 0) return;   /* MOVE batches carry still fingers too */
    g_ptr[s].x = nx; g_ptr[s].y = ny;
    if (type == SDL_FINGERUP) g_ptr[s].used = 0;
    SDL_PushEvent(&e);
    /* SDL's order: the finger event, then the emulated mouse event for the first finger down */
    if (type == SDL_FINGERDOWN && g_mouse_finger < 0) { g_mouse_finger = id; mouse_emul(SDL_MOUSEMOTION, px, py); mouse_emul(SDL_MOUSEBUTTONDOWN, px, py); }
    else if (id == g_mouse_finger && type == SDL_FINGERMOTION) mouse_emul(SDL_MOUSEMOTION, px, py);
    else if (id == g_mouse_finger && type == SDL_FINGERUP) { mouse_emul(SDL_MOUSEBUTTONUP, px, py); g_mouse_finger = -1; }
}
static int32_t on_input(struct android_app *app, AInputEvent *ev) {
    (void)app;
    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_MOTION) {
        int32_t a = AMotionEvent_getAction(ev), act = a & AMOTION_EVENT_ACTION_MASK;
        size_t idx = (size_t)((a & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        size_t n = AMotionEvent_getPointerCount(ev);
        switch (act) {
        case AMOTION_EVENT_ACTION_DOWN: case AMOTION_EVENT_ACTION_POINTER_DOWN:
            finger(SDL_FINGERDOWN, AMotionEvent_getPointerId(ev, idx), AMotionEvent_getX(ev, idx), AMotionEvent_getY(ev, idx), AMotionEvent_getPressure(ev, idx));
            break;
        case AMOTION_EVENT_ACTION_UP: case AMOTION_EVENT_ACTION_POINTER_UP:
            finger(SDL_FINGERUP, AMotionEvent_getPointerId(ev, idx), AMotionEvent_getX(ev, idx), AMotionEvent_getY(ev, idx), 0);
            break;
        case AMOTION_EVENT_ACTION_MOVE:
            for (size_t i = 0; i < n; i++)
                finger(SDL_FINGERMOTION, AMotionEvent_getPointerId(ev, i), AMotionEvent_getX(ev, i), AMotionEvent_getY(ev, i), AMotionEvent_getPressure(ev, i));
            break;
        case AMOTION_EVENT_ACTION_CANCEL:
            for (size_t i = 0; i < n; i++) finger(SDL_FINGERUP, AMotionEvent_getPointerId(ev, i), AMotionEvent_getX(ev, i), AMotionEvent_getY(ev, i), 0);
            break;
        default: break;
        }
        return 1;
    }
    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_KEY) {
        int32_t kc = AKeyEvent_getKeyCode(ev), ka = AKeyEvent_getAction(ev);
        SDL_Scancode sc = scancode_of(kc);
        if (sc == SDL_SCANCODE_UNKNOWN) return 0;   /* back, volume, power...: the system's */
        if (ka != AKEY_EVENT_ACTION_DOWN && ka != AKEY_EVENT_ACTION_UP) return 1;
        int down = ka == AKEY_EVENT_ACTION_DOWN;
        SDL_Keymod bit = sc == SDL_SCANCODE_LSHIFT ? KMOD_LSHIFT : sc == SDL_SCANCODE_RSHIFT ? KMOD_RSHIFT : sc == SDL_SCANCODE_LCTRL ? KMOD_LCTRL
                       : sc == SDL_SCANCODE_RCTRL ? KMOD_RCTRL : sc == SDL_SCANCODE_LALT ? KMOD_LALT : sc == SDL_SCANCODE_RALT ? KMOD_RALT : KMOD_NONE;
        g_mod = down ? (SDL_Keymod)(g_mod | bit) : (SDL_Keymod)(g_mod & ~bit);
        SDL_Event e; memset(&e, 0, sizeof e);
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP; e.key.windowID = 1; e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        e.key.repeat = (down && g_keys[sc]) ? 1 : 0;
        e.key.keysym.scancode = sc; e.key.keysym.sym = SDL_SCANCODE_TO_KEYCODE(sc); e.key.keysym.mod = (Uint16)g_mod;
        if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) e.key.keysym.sym = 'a' + (sc - SDL_SCANCODE_A);
        else if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) e.key.keysym.sym = '1' + (sc - SDL_SCANCODE_1);
        else if (sc == SDL_SCANCODE_0) e.key.keysym.sym = '0';
        else if (sc == SDL_SCANCODE_SPACE) e.key.keysym.sym = SDLK_SPACE;
        else if (sc == SDL_SCANCODE_RETURN) e.key.keysym.sym = SDLK_RETURN;
        else if (sc == SDL_SCANCODE_ESCAPE) e.key.keysym.sym = SDLK_ESCAPE;
        else if (sc == SDL_SCANCODE_BACKSPACE) e.key.keysym.sym = SDLK_BACKSPACE;
        else if (sc == SDL_SCANCODE_TAB) e.key.keysym.sym = SDLK_TAB;
        g_keys[sc] = (Uint8)down;
        SDL_PushEvent(&e);
        char ch = down && g_text_on ? ascii_of(sc, (g_mod & KMOD_SHIFT) != 0) : 0;
        if (ch) { SDL_Event t; memset(&t, 0, sizeof t); t.type = SDL_TEXTINPUT; t.text.windowID = 1; t.text.text[0] = ch; SDL_PushEvent(&t); }
        return 1;
    }
    return 0;
}

/* ---- audio (declared here, used by app-cmd pause/resume) --------------------------------------------------------- */
static AAudioStream *g_stream;
static int g_audio_playing;

static void on_cmd(struct android_app *app, int32_t cmd) {
    (void)app;
    switch (cmd) {
    case APP_CMD_INIT_WINDOW: make_surface(); break;
    case APP_CMD_TERM_WINDOW: drop_surface(); break;
    case APP_CMD_GAINED_FOCUS: push_window_event(SDL_WINDOWEVENT_FOCUS_GAINED, 0, 0); break;
    case APP_CMD_LOST_FOCUS:
        memset(g_keys, 0, sizeof g_keys); g_mod = KMOD_NONE;
        push_window_event(SDL_WINDOWEVENT_FOCUS_LOST, 0, 0); break;
    case APP_CMD_PAUSE: if (g_stream && g_audio_playing) AAudioStream_requestPause(g_stream); break;
    case APP_CMD_RESUME: if (g_stream && g_audio_playing) AAudioStream_requestStart(g_stream); break;
    case APP_CMD_DESTROY: { SDL_Event q; memset(&q, 0, sizeof q); q.type = SDL_QUIT; SDL_PushEvent(&q); } break;
    default: break;
    }
}

/* Called by the launcher (libmain.so) before it hands over to the game. */
void OG_AttachApp(struct android_app *app) {
    g_app = app; app->onAppCmd = on_cmd; app->onInputEvent = on_input; ensure_t0();
    ANativeActivity_setWindowFlags(app->activity, AWINDOW_FLAG_KEEP_SCREEN_ON | AWINDOW_FLAG_FULLSCREEN, 0);
}

static void pump(int timeout_ms) {
    int events; struct android_poll_source *src;
    while (ALooper_pollAll(timeout_ms, NULL, &events, (void **)&src) >= 0) {
        if (src) src->process(g_app, src);
        if (g_app->destroyRequested) return;
        timeout_ms = 0;
    }
}
/* Block until the game has a window to draw into (first launch, or back from the background). Rendering with no surface would
 * run gl4es against no context -- the same failure as the device black screen -- so the game simply does not get a frame. */
static void wait_for_window(void) {
    while (g_app && !g_app->destroyRequested && (!g_app->window || (g_ctx != EGL_NO_CONTEXT && g_surf == EGL_NO_SURFACE))) {
        pump(250);
        if (g_app->window && g_ctx != EGL_NO_CONTEXT) make_surface();
    }
}

int SDL_PollEvent(SDL_Event *out) {
    if (g_app) {
        pump(0);
        if (g_win_made) {
            wait_for_window();
            int w, h; cur_size(&w, &h);
            if (w > 0 && h > 0 && (w != g_w || h != g_h)) { g_w = w; g_h = h; push_window_event(SDL_WINDOWEVENT_RESIZED, w, h); push_window_event(SDL_WINDOWEVENT_SIZE_CHANGED, w, h); }
        }
    }
    pthread_mutex_lock(&g_qm);
    int have = g_qh != g_qt;
    if (have) { if (out) *out = g_q[g_qh]; g_qh = (g_qh + 1) % QN; }
    pthread_mutex_unlock(&g_qm);
    return have;
}

int SDL_GL_SetAttribute(SDL_GLattr a, int v) {
    switch (a) {
    case SDL_GL_DEPTH_SIZE: g_attr_depth = v; break;
    case SDL_GL_STENCIL_SIZE: g_attr_stencil = v; break;
    case SDL_GL_CONTEXT_MAJOR_VERSION: g_attr_major = v; break;
    case SDL_GL_MULTISAMPLESAMPLES: g_attr_samples = v; break;
    default: break;
    }
    return 0;
}
int SDL_GL_GetAttribute(SDL_GLattr a, int *v) {
    EGLint x = 0;
    if (g_dpy != EGL_NO_DISPLAY) {
        if (a == SDL_GL_MULTISAMPLEBUFFERS) eglGetConfigAttrib(g_dpy, g_cfg, EGL_SAMPLE_BUFFERS, &x);
        else if (a == SDL_GL_MULTISAMPLESAMPLES) eglGetConfigAttrib(g_dpy, g_cfg, EGL_SAMPLES, &x);
        else if (a == SDL_GL_DEPTH_SIZE) eglGetConfigAttrib(g_dpy, g_cfg, EGL_DEPTH_SIZE, &x);
        else if (a == SDL_GL_STENCIL_SIZE) eglGetConfigAttrib(g_dpy, g_cfg, EGL_STENCIL_SIZE, &x);
    }
    if (v) *v = x;
    return 0;
}

SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags) {
    (void)title; (void)x; (void)y; (void)w; (void)h; (void)flags;
    if (!g_app) { SDL_SetError("no NativeActivity attached"); return NULL; }
    while (!g_app->window && !g_app->destroyRequested) pump(250);
    if (!g_app->window) { SDL_SetError("activity destroyed before a window appeared"); return NULL; }
    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY || !eglInitialize(g_dpy, NULL, NULL)) { SDL_SetError("eglInitialize failed 0x%x", eglGetError()); return NULL; }
    /* Try what was asked, then step down: no MSAA, then 16-bit depth, then no stencil. */
    int tries[4][3] = {{g_attr_depth, g_attr_stencil, g_attr_samples}, {g_attr_depth, g_attr_stencil, 0}, {16, g_attr_stencil, 0}, {16, 0, 0}};
    EGLint n = 0;
    for (int t = 0; t < 4 && n == 0; t++) {
        EGLint at[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                       EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                       EGL_DEPTH_SIZE, tries[t][0], EGL_STENCIL_SIZE, tries[t][1],
                       EGL_SAMPLE_BUFFERS, tries[t][2] ? 1 : 0, EGL_SAMPLES, tries[t][2], EGL_NONE};
        if (!eglChooseConfig(g_dpy, at, &g_cfg, 1, &n)) n = 0;
    }
    if (n == 0) { SDL_SetError("no EGL config"); return NULL; }
    make_surface();
    if (g_surf == EGL_NO_SURFACE) { SDL_SetError("no EGL surface"); return NULL; }
    cur_size(&g_w, &g_h);
    g_win_made = 1;
    __android_log_print(ANDROID_LOG_INFO, TAG, "og_sdl: window %dx%d (NativeActivity, no Java)", g_w, g_h);
    return &g_win;
}
void SDL_DestroyWindow(SDL_Window *w) { (void)w; drop_surface(); g_win_made = 0; }
void SDL_GetWindowSize(SDL_Window *w, int *x, int *y) { (void)w; int a, b; cur_size(&a, &b); if (x) *x = a; if (y) *y = b; }
void SDL_GL_GetDrawableSize(SDL_Window *w, int *x, int *y) { SDL_GetWindowSize(w, x, y); }
int SDL_SetWindowFullscreen(SDL_Window *w, Uint32 f) { (void)w; (void)f; return 0; }
SDL_Window *SDL_GetMouseFocus(void) { return g_win_made ? &g_win : NULL; }

SDL_GLContext SDL_GL_CreateContext(SDL_Window *w) {
    (void)w;
    EGLint at[] = {EGL_CONTEXT_CLIENT_VERSION, g_attr_major >= 3 ? 3 : 2, EGL_NONE};
    g_ctx = eglCreateContext(g_dpy, g_cfg, EGL_NO_CONTEXT, at);
    if (g_ctx == EGL_NO_CONTEXT) { SDL_SetError("eglCreateContext failed 0x%x", eglGetError()); return NULL; }
    if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) { SDL_SetError("eglMakeCurrent failed 0x%x", eglGetError()); return NULL; }
    g_cur = 1;
    return (SDL_GLContext)g_ctx;
}
/* Always a real eglMakeCurrent (no "already current" shortcut): gl4es's probe unbinds behind our back. */
int SDL_GL_MakeCurrent(SDL_Window *w, SDL_GLContext c) {
    if (!w || !c) { g_cur = 0; return eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) ? 0 : -1; }
    g_cur = 1;
    return eglMakeCurrent(g_dpy, g_surf, g_surf, (EGLContext)c) ? 0 : SDL_SetError("eglMakeCurrent failed 0x%x", eglGetError());
}
SDL_GLContext SDL_GL_GetCurrentContext(void) { return g_cur ? (SDL_GLContext)g_ctx : NULL; }
SDL_Window *SDL_GL_GetCurrentWindow(void) { return g_cur ? &g_win : NULL; }
int SDL_GL_SetSwapInterval(int i) { return eglSwapInterval(g_dpy, i) ? 0 : -1; }
void SDL_GL_DeleteContext(SDL_GLContext c) {
    if (!c || g_dpy == EGL_NO_DISPLAY) return;
    if ((EGLContext)c == g_ctx) { eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); g_cur = 0; g_ctx = EGL_NO_CONTEXT; }
    eglDestroyContext(g_dpy, (EGLContext)c);
}
void SDL_GL_SwapWindow(SDL_Window *w) { (void)w; if (g_surf != EGL_NO_SURFACE) eglSwapBuffers(g_dpy, g_surf); }
/* GL entry points come from gl4es (libGL.so) first, so extension lookups go through the same translator as the rest. */
void *SDL_GL_GetProcAddress(const char *name) {
    static void *gl;
    if (!gl) gl = dlopen("libGL.so", RTLD_NOW | RTLD_NOLOAD);
    void *p = gl ? dlsym(gl, name) : NULL;
    return p ? p : (void *)eglGetProcAddress(name);
}

/* ---- audio ------------------------------------------------------------------------------------------------------- */
static SDL_AudioSpec g_spec;
/* SDL_QueueAudio: a byte ring the AAudio callback drains when the game gave no callback of its own. 4 MiB: the arena queues
 * short tones (tens of ms each), so this only fills if the stream stalls -- then new audio is dropped, never blocked on. */
#define AQ_CAP (4u << 20)
static Uint8 *g_aq;
static Uint32 g_aq_head, g_aq_len;
static pthread_mutex_t g_aqm = PTHREAD_MUTEX_INITIALIZER;
static void aq_pull(Uint8 *out, Uint32 n) {
    pthread_mutex_lock(&g_aqm);
    Uint32 take = n < g_aq_len ? n : g_aq_len;
    for (Uint32 i = 0; i < take; i++) out[i] = g_aq[(g_aq_head + i) % AQ_CAP];
    g_aq_head = (g_aq_head + take) % AQ_CAP; g_aq_len -= take;
    pthread_mutex_unlock(&g_aqm);
}
int SDL_QueueAudio(SDL_AudioDeviceID d, const void *data, Uint32 len) {
    (void)d;
    if (!g_aq && !(g_aq = malloc(AQ_CAP))) return SDL_SetError("out of memory");
    pthread_mutex_lock(&g_aqm);
    if (len > AQ_CAP - g_aq_len) len = AQ_CAP - g_aq_len;
    for (Uint32 i = 0; i < len; i++) g_aq[(g_aq_head + g_aq_len + i) % AQ_CAP] = ((const Uint8 *)data)[i];
    g_aq_len += len;
    pthread_mutex_unlock(&g_aqm);
    return 0;
}
Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID d) { (void)d; pthread_mutex_lock(&g_aqm); Uint32 n = g_aq_len; pthread_mutex_unlock(&g_aqm); return n; }
void SDL_ClearQueuedAudio(SDL_AudioDeviceID d) { (void)d; pthread_mutex_lock(&g_aqm); g_aq_len = 0; pthread_mutex_unlock(&g_aqm); }
static aaudio_data_callback_result_t audio_cb(AAudioStream *s, void *u, void *data, int32_t frames) {
    (void)s; (void)u;
    int bytes = frames * g_spec.channels * (int)(SDL_AUDIO_BITSIZE(g_spec.format) / 8);
    memset(data, g_spec.silence, (size_t)bytes);
    if (g_spec.callback) g_spec.callback(g_spec.userdata, data, bytes);
    else if (g_aq) aq_pull(data, (Uint32)bytes);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *dev, int cap, const SDL_AudioSpec *want, SDL_AudioSpec *have, int allowed) {
    (void)dev; (void)cap; (void)allowed;
    if (g_stream) { SDL_SetError("audio already open"); return 0; }
    g_spec = *want;
    if (g_spec.format != AUDIO_F32SYS) g_spec.format = AUDIO_S16SYS;   /* the two formats AAudio speaks */
    g_spec.silence = 0;
    AAudioStreamBuilder *b;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) { SDL_SetError("AAudio builder failed"); return 0; }
    AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSampleRate(b, g_spec.freq);
    AAudioStreamBuilder_setChannelCount(b, g_spec.channels);
    AAudioStreamBuilder_setFormat(b, g_spec.format == AUDIO_F32SYS ? AAUDIO_FORMAT_PCM_FLOAT : AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(b, audio_cb, NULL);
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &g_stream);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK) { g_stream = NULL; SDL_SetError("AAudio open failed: %s", AAudio_convertResultToText(r)); return 0; }
    g_spec.freq = AAudioStream_getSampleRate(g_stream);       /* we asked for exact values; report what we got */
    g_spec.channels = (Uint8)AAudioStream_getChannelCount(g_stream);
    g_spec.size = (Uint32)(g_spec.samples * g_spec.channels * (SDL_AUDIO_BITSIZE(g_spec.format) / 8));
    if (have) *have = g_spec;
    return 2;   /* SDL's first output device id */
}
void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int pause) {
    (void)d; if (!g_stream) return;
    g_audio_playing = !pause;
    if (pause) AAudioStream_requestPause(g_stream); else AAudioStream_requestStart(g_stream);
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID d) { (void)d; if (g_stream) { AAudioStream_close(g_stream); g_stream = NULL; g_audio_playing = 0; } }

/* ---- game controllers: none on this build ------------------------------------------------------------------------- */
int SDL_NumJoysticks(void) { return 0; }
SDL_bool SDL_IsGameController(int i) { (void)i; return SDL_FALSE; }
SDL_GameController *SDL_GameControllerOpen(int i) { (void)i; SDL_SetError("no game controllers on the no-Java build"); return NULL; }
void SDL_GameControllerClose(SDL_GameController *g) { (void)g; }
Uint8 SDL_GameControllerGetButton(SDL_GameController *g, SDL_GameControllerButton b) { (void)g; (void)b; return 0; }
Sint16 SDL_GameControllerGetAxis(SDL_GameController *g, SDL_GameControllerAxis a) { (void)g; (void)a; return 0; }
SDL_Joystick *SDL_GameControllerGetJoystick(SDL_GameController *g) { (void)g; return NULL; }
SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *j) { (void)j; return -1; }

void SDL_Quit(void) {
    SDL_CloseAudioDevice(2);
    if (g_dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_ctx != EGL_NO_CONTEXT) eglDestroyContext(g_dpy, g_ctx);
        drop_surface(); eglTerminate(g_dpy);
        g_ctx = EGL_NO_CONTEXT; g_dpy = EGL_NO_DISPLAY;
    }
    g_win_made = 0;
}

/* ---- what has no meaning on a phone: PARENA runtime's desktop bindings (a second SDL window + software renderer for the
 * Pellegrino OS menu, and the clipboard). They fail the way real SDL fails, so the callers' error paths run. ---------- */
void SDL_GetWindowPosition(SDL_Window *w, int *x, int *y) { (void)w; if (x) *x = 0; if (y) *y = 0; }
void SDL_SetWindowPosition(SDL_Window *w, int x, int y) { (void)w; (void)x; (void)y; }
char *SDL_GetClipboardText(void) { char *s = malloc(1); if (s) *s = 0; return s; }
int SDL_SetClipboardText(const char *t) { (void)t; return SDL_SetError("no clipboard on the no-Java build"); }
SDL_Surface *SDL_CreateRGBSurfaceWithFormat(Uint32 f, int w, int h, int d, Uint32 fmt) {
    (void)f; (void)w; (void)h; (void)d; (void)fmt; SDL_SetError("no software surfaces on the no-Java build"); return NULL;
}
void SDL_FreeSurface(SDL_Surface *s) { (void)s; }
SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int i, Uint32 f) { (void)w; (void)i; (void)f; SDL_SetError("no SDL renderer on the no-Java build"); return NULL; }
SDL_Renderer *SDL_CreateSoftwareRenderer(SDL_Surface *s) { (void)s; SDL_SetError("no SDL renderer on the no-Java build"); return NULL; }
void SDL_DestroyRenderer(SDL_Renderer *r) { (void)r; }
int SDL_RenderClear(SDL_Renderer *r) { (void)r; return -1; }
int SDL_RenderFillRect(SDL_Renderer *r, const SDL_Rect *rc) { (void)r; (void)rc; return -1; }
void SDL_RenderPresent(SDL_Renderer *r) { (void)r; }
int SDL_RenderSetScale(SDL_Renderer *r, float x, float y) { (void)r; (void)x; (void)y; return -1; }
int SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 a, Uint8 b, Uint8 c, Uint8 d) { (void)r; (void)a; (void)b; (void)c; (void)d; return -1; }

/* ---- cursors: no pointer on a phone. Real (non-NULL) objects so the game's cursor swaps are harmless no-ops. ------------ */
struct SDL_Cursor { int id; };
SDL_Cursor *SDL_CreateSystemCursor(SDL_SystemCursor id) { SDL_Cursor *c = calloc(1, sizeof *c); if (c) c->id = (int)id; return c; }
void SDL_SetCursor(SDL_Cursor *c) { (void)c; }
void SDL_FreeCursor(SDL_Cursor *c) { free(c); }
