/* rg_android.c -- see rg_android.h. Ported from SHANKPIT's apps/lobby/src/android_platform.c (the build that runs on the
 * founder's tablet), same three lessons:
 *   1. the client opens its data with plain fopen() on relative paths ("assets/goldenband/..."), so the APK's assets are
 *      copied once per build stamp into internal storage and the process chdir()s there;
 *   2. gl4es translates the client's GL (fixed-function HUD + GLSL 1.20 shaders) to GLES2, so the context must be ES2;
 *   3. gl4es's hardware probe unbinds the EGL context (gl4es hardext.c) -- re-bind it right after initialize_gl4es(),
 *      or every glCreateShader returns 0 and the screen stays black (SHANKPIT_OG's device black screen, fixed e36fbe8). */
#include "rg_android.h"
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TAG "REDGARDEN"
extern void initialize_gl4es(void);              /* gl4es, built with NO_INIT_CONSTRUCTOR: once, after the context is current */
extern void *gl4es_GetProcAddress(const char *); /* gl4es's own lookup: every GL call must go through the translator */

static void mkdirs(char *path) {
    for (char *p = path + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(path, 0755); *p = '/'; }
}
static int copy_asset(const char *rel, const char *root) {
    SDL_RWops *in = SDL_RWFromFile(rel, "rb");
    if (!in) return 0;
    char dest[1024]; snprintf(dest, sizeof dest, "%s/%s", root, rel); mkdirs(dest);
    FILE *out = fopen(dest, "wb");
    if (!out) { SDL_RWclose(in); return 0; }
    char buf[65536]; size_t n;
    while ((n = SDL_RWread(in, buf, 1, sizeof buf)) > 0) fwrite(buf, 1, n, out);
    fclose(out); SDL_RWclose(in);
    return 1;
}

void rg_android_pre_init(void) {
    const char *root = SDL_AndroidGetInternalStoragePath();
    if (!root) { SDL_Log("redgarden: no internal storage path (%s)", SDL_GetError()); return; }
    char data[1024], stamp_path[1100];
    snprintf(data, sizeof data, "%s/data", root);
    snprintf(stamp_path, sizeof stamp_path, "%s/.assets_stamp", data);
    mkdir(data, 0755);
    size_t mlen = 0;
    char *manifest = (char *)SDL_LoadFile("asset_manifest.txt", &mlen);
    if (!manifest) SDL_Log("redgarden: asset_manifest.txt missing from the APK -- running without bundled data");
    else {
        char stamp[256] = {0}, have[256] = {0};
        char *save = NULL, *line = strtok_r(manifest, "\n", &save);
        if (line) snprintf(stamp, sizeof stamp, "%s", line);
        stamp[strcspn(stamp, "\r\n")] = 0;
        FILE *sf = fopen(stamp_path, "rb");
        if (sf) { if (fgets(have, sizeof have, sf)) have[strcspn(have, "\r\n")] = 0; fclose(sf); }
        if (strcmp(stamp, have) != 0) {
            int ok = 0, bad = 0;
            while ((line = strtok_r(NULL, "\n", &save))) {
                line[strcspn(line, "\r")] = 0;
                if (!*line) continue;
                if (copy_asset(line, data)) ok++; else bad++;
            }
            SDL_Log("redgarden: unpacked %d data files (%d failed) into %s", ok, bad, data);
            if (bad == 0 && (sf = fopen(stamp_path, "wb"))) { fputs(stamp, sf); fclose(sf); }
        }
        SDL_free(manifest);
    }
    if (chdir(data) != 0) SDL_Log("redgarden: chdir(%s) failed: %s", data, strerror(errno));
    mkdir("var", 0755);
    mkdir("var/matches", 0755);   /* the local match log (arena_log_open) */
}

void rg_android_pre_window(void) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "0");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");   /* rg_touch.c (PARENA touch rules) makes every click itself */
    setenv("LIBGL_ES", "2", 1);
    setenv("LIBGL_LOGSHADERERROR", "1", 1);          /* a failing shader logs source + error: reaches IDUNA in the crash report */
}

static SDL_Window *g_win;
static SDL_GLContext g_ctx;

void *rg_android_gl_proc(const char *name) { return gl4es_GetProcAddress(name); }

void rg_android_gl_frame(void) {
    static int n;
    static void *egl;
    if (!egl) egl = dlopen("libEGL.so", RTLD_NOW);
    void *(*cur)(void) = egl ? (void *(*)(void))dlsym(egl, "eglGetCurrentContext") : 0;
    if (cur && !cur() && g_win && g_ctx) {
        __android_log_print(ANDROID_LOG_WARN, TAG, "[rg-diag] frame %d: EGL has no current context, re-making current", n);
        SDL_GL_MakeCurrent(NULL, NULL);
        SDL_GL_MakeCurrent(g_win, g_ctx);
    }
    if (n < 3 || n % 1800 == 0)
        __android_log_print(ANDROID_LOG_INFO, TAG, "[rg-diag] frame %d eglctx=%p", n, cur ? cur() : (void *)0);
    n++;
}

void rg_android_post_context(SDL_Window *w, int *win_w, int *win_h) {
    g_win = w; g_ctx = SDL_GL_GetCurrentContext();
    initialize_gl4es();
    SDL_GL_MakeCurrent(NULL, NULL);    /* SDL still believes its context is current: go through NULL to force a real re-bind */
    SDL_GL_MakeCurrent(w, g_ctx);
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(w, &dw, &dh);
    if (dw > 0 && dh > 0) { *win_w = dw; *win_h = dh; }
    SDL_GL_SetSwapInterval(1);
}
