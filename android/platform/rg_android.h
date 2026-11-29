#ifndef REDGARDEN_RG_ANDROID_H
#define REDGARDEN_RG_ANDROID_H
/* rg_android.h -- what the Android build of the arena client needs that the desktop build does not: game data out of the
 * APK into a real directory, a GLES2 context for gl4es, gl4es itself, and GL entry points that go through gl4es. */
#include <SDL2/SDL.h>
void rg_android_pre_init(void);                                  /* first thing in main(): assets -> internal storage, chdir there */
void rg_android_pre_window(void);                                /* after the desktop's GL attributes: ask for GLES2 instead */
void rg_android_post_context(SDL_Window *w, int *win_w, int *win_h); /* after SDL_GL_CreateContext: gl4es + EGL re-bind + real size */
void *rg_android_gl_proc(const char *name);                      /* GL 2/3 entry points, from gl4es (never straight from the driver) */
void rg_android_gl_frame(void);                                  /* once per swap: heal a lost EGL context, log GL health early on */
#endif
