/* launcher.c -- libmain.so for RED GARDEN Android. Copied from SHANKPIT/android-og/launcher/launcher.c (keep in step);
 * only the names differ: logcat tag REDGARDEN, IDUNA source redgarden_android, game libredgarden.so.
 * libmain.so: the first native code the activity runs. Pure C, no Java of ours.
 * Two entry points, same body (og_run): SDL_main when SDL's SDLActivity hosts us, android_main (native_app_glue under the
 * framework's NativeActivity, OG_NATIVE build: no Java in the APK at all) otherwise.
 *
 * Why it exists: the game (libredgarden.so) is big and can die in ways nobody is watching -- a missing symbol at
 * load, a SIGSEGV in init -- and "tell me what happened" must not need a person with a USB cable. So this tiny shim
 *   1. routes the game's stdout/stderr into logcat,
 *   2. installs crash handlers that leave a backtrace file,
 *   3. on the NEXT start, uploads that file + our own logcat tail to IDUNA's unified log (type=client.log,
 *      source=redgarden_android) -- also when the last run died early with no handler (java/kernel kill),
 *   4. dlopen()s the game, reporting dlerror() if that fails, and calls its SDL_main.
 * Nothing here can block the game: uploads run on a detached thread with timeouts. */
#define _GNU_SOURCE
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include <unwind.h>
#include "report.h"

#define TAG "REDGARDEN"
#define APP "redgarden_android"
#define IDUNA_HOST "iam.okemily.com"
#ifndef OG_VERSION
#define OG_VERSION "dev"
#endif

static char g_dir[300];
static char g_crash[340], g_started[340], g_stable[340];

/* ---- 1. stdout/stderr -> logcat -------------------------------------------------------------------------- */
static void *pump(void *arg) {
    int fd = (int)(long)arg; char buf[1024]; size_t n = 0;
    for (;;) {
        char c; ssize_t r = read(fd, &c, 1);
        if (r <= 0) break;
        if (c == '\n' || n == sizeof buf - 1) { buf[n] = 0; __android_log_write(ANDROID_LOG_INFO, TAG, buf); n = 0; }
        else buf[n++] = c;
    }
    return NULL;
}
static void redirect_stdio(void) {
    int p[2]; if (pipe(p)) return;
    setvbuf(stdout, NULL, _IOLBF, 0); setvbuf(stderr, NULL, _IONBF, 0);
    dup2(p[1], 1); dup2(p[1], 2);
    pthread_t t; pthread_create(&t, NULL, pump, (void *)(long)p[0]); pthread_detach(t);
}

/* ---- 2. crash handler -------------------------------------------------------------------------------------- */
struct bt { int fd, n; };
static _Unwind_Reason_Code unwind_cb(struct _Unwind_Context *c, void *arg) {
    struct bt *b = arg; uintptr_t pc = _Unwind_GetIP(c);
    if (!pc || b->n >= 48) return _URC_END_OF_STACK;
    Dl_info di; char line[300]; int l;
    if (dladdr((void *)pc, &di) && di.dli_fname)
        l = snprintf(line, sizeof line, "  #%02d pc %p  %s (%s+%lu)\n", b->n, (void *)(pc - (uintptr_t)di.dli_fbase), di.dli_fname,
                     di.dli_sname ? di.dli_sname : "?", di.dli_saddr ? (unsigned long)(pc - (uintptr_t)di.dli_saddr) : 0UL);
    else l = snprintf(line, sizeof line, "  #%02d pc %p\n", b->n, (void *)pc);
    if (write(b->fd, line, (size_t)l) < 0) return _URC_END_OF_STACK;
    b->n++;
    return _URC_NO_REASON;
}
static void on_crash(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    int fd = open(g_crash, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) {
        char h[200]; int l = snprintf(h, sizeof h, "native crash: signal %d code %d fault_addr %p\n", sig, si->si_code, si->si_addr);
        if (write(fd, h, (size_t)l) < 0) {}
        struct bt b = {fd, 0}; _Unwind_Backtrace(unwind_cb, &b); close(fd);
    }
    signal(sig, SIG_DFL); raise(sig); /* let Android make its tombstone too */
}
static void install_handlers(void) {
    static char stack[64 * 1024]; stack_t ss = {.ss_sp = stack, .ss_size = sizeof stack}; sigaltstack(&ss, NULL);
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_crash; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigemptyset(&sa.sa_mask);
    int sigs[] = {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGTRAP};
    for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, NULL);
}

/* ---- 3. report on next start ------------------------------------------------------------------------------- */
static int exists(const char *p) { struct stat st; return stat(p, &st) == 0; }
static void touch(const char *p) { int fd = open(p, O_WRONLY | O_CREAT, 0600); if (fd >= 0) close(fd); }

static void device_string(char *out, size_t cap) {
    char m[PROP_VALUE_MAX] = "", r[PROP_VALUE_MAX] = "", a[PROP_VALUE_MAX] = "", s[PROP_VALUE_MAX] = "";
    __system_property_get("ro.product.model", m); __system_property_get("ro.build.version.release", r);
    __system_property_get("ro.product.cpu.abi", a); __system_property_get("ro.build.version.sdk", s);
    snprintf(out, cap, "%s android %s (sdk %s) %s", m, r, s, a);
}
static char *slurp_cmd(const char *cmd, size_t max) {
    FILE *f = popen(cmd, "r"); if (!f) return NULL;
    char *b = malloc(max + 1); size_t n = b ? fread(b, 1, max, f) : 0; pclose(f);
    if (b) b[n] = 0; return b;
}
static volatile int g_up_done;
static void *report_thread(void *arg) {
    const char *kind = arg;
    static const char *ca[] = {"/apex/com.android.conscrypt/cacerts", "/system/etc/security/cacerts", NULL};
    char dev[200]; device_string(dev, sizeof dev);
    size_t cap = 92000; char *all = malloc(cap); if (!all) return NULL;
    size_t n = 0;
    if (exists(g_crash)) {
        FILE *f = fopen(g_crash, "r");
        if (f) { n += fread(all + n, 1, 6000, f); fclose(f); }
        n += (size_t)snprintf(all + n, cap - n, "\n--- logcat ---\n");
    } else n += (size_t)snprintf(all + n, cap - n, "(no crash file; previous run ended before the game stabilised)\n--- logcat ---\n");
    char *lc = slurp_cmd("/system/bin/logcat -d -t 2500 2>&1", 600000);
    if (lc) { /* keep the NEWEST lines: the crash is at the end */
        size_t room = cap - n - 1, len = strlen(lc); const char *from = lc;
        if (len > room) { from = lc + (len - room); const char *nl = strchr(from, '\n'); if (nl) from = nl + 1; }
        snprintf(all + n, cap - n, "%s", from); free(lc);
    }
    int rc = og_report_upload(IDUNA_HOST, APP, OG_VERSION, kind, dev, all, ca);
    __android_log_print(ANDROID_LOG_INFO, TAG, "crash report upload rc=%d", rc);
    if (rc == 0) unlink(g_crash);
    free(all);
    g_up_done = 1;
    return NULL;
}
static void report_wait(int ms) { for (int i = 0; i < ms / 50 && !g_up_done; i++) usleep(50000); }
static void report_async(const char *kind) { pthread_t t; if (!pthread_create(&t, NULL, report_thread, (void *)kind)) pthread_detach(t); }

static void *stable_thread(void *arg) { (void)arg; sleep(20); touch(g_stable); return NULL; }

/* ---- 4. hand over to the game -------------------------------------------------------------------------------- */
static int og_run(int argc, char **argv) {
    char cmd[128] = ""; int fd = open("/proc/self/cmdline", O_RDONLY);
    if (fd >= 0) { ssize_t r = read(fd, cmd, sizeof cmd - 1); if (r > 0) cmd[r] = 0; close(fd); }
    snprintf(g_dir, sizeof g_dir, "/data/data/%s/files", cmd); mkdir(g_dir, 0700);
    snprintf(g_crash, sizeof g_crash, "%s/crash.txt", g_dir);
    snprintf(g_started, sizeof g_started, "%s/started.marker", g_dir);
    snprintf(g_stable, sizeof g_stable, "%s/stable.marker", g_dir);

    redirect_stdio();
    int unclean = exists(g_crash) || (exists(g_started) && !exists(g_stable));
    unlink(g_started); unlink(g_stable); touch(g_started);
    install_handlers();
    /* Upload BEFORE the game starts: a game that dies within a second or two would otherwise take the upload with it. Bounded wait. */
    if (unclean) { report_async("crash"); report_wait(12000); }
    { pthread_t t; if (!pthread_create(&t, NULL, stable_thread, NULL)) pthread_detach(t); }

    void *game = dlopen("libredgarden.so", RTLD_NOW | RTLD_LOCAL);
    if (!game) {
        static char err[1024]; snprintf(err, sizeof err, "dlopen libredgarden.so failed: %s", dlerror());
        __android_log_write(ANDROID_LOG_ERROR, TAG, err);
        FILE *f = fopen(g_crash, "w"); if (f) { fputs(err, f); fclose(f); }
        report_async("startup_failure"); report_wait(12000);
        return 1;
    }
    int (*game_main)(int, char **) = (int (*)(int, char **))dlsym(game, "SDL_main");
    if (!game_main) {
        FILE *f = fopen(g_crash, "w"); if (f) { fputs("libredgarden.so has no SDL_main", f); fclose(f); }
        report_async("startup_failure"); report_wait(12000);
        return 1;
    }
    return game_main(argc, argv);
}

#ifdef OG_NATIVE
#include <android_native_app_glue.h>
extern void OG_AttachApp(struct android_app *app);   /* og_sdl.c: our libSDL2.so */
void android_main(struct android_app *app) {
    OG_AttachApp(app);
    static char arg0[] = "redgarden"; char *argv[] = {arg0, NULL};
    int rc = og_run(1, argv);
    __android_log_print(ANDROID_LOG_INFO, TAG, "game returned %d", rc);
    ANativeActivity_finish(app->activity);
    while (!app->destroyRequested) {   /* native_app_glue: android_main must not return before the activity is torn down */
        int ev; struct android_poll_source *src;
        if (ALooper_pollAll(-1, NULL, &ev, (void **)&src) >= 0 && src) src->process(app, src);
    }
    exit(rc);   /* the game's statics are not re-entrant: a relaunch must be a fresh process */
}
#else
int SDL_main(int argc, char **argv) { return og_run(argc, argv); }
#endif
