# RED GARDEN for Android — the arena client as a native app

The same C arena client the desktop builds (`apps/arena/src/main.c` and the files `scripts/build_arena.sh` compiles), built with
the NDK into an Android app: package `industrial.einhorn.redgarden`, label **RED GARDEN**. It uses the technique proven by
SHANKPIT_OG (`SHANKPIT/android-og`, running on the founder's tablet): no Java of ours, gl4es for GL, a crash-reporting
launcher, and PARENA rules for touch. `.github/workflows/android.yml` builds it on every push (called by `ci.yml`), and the APKs
ship in the same `vX.Y.0` release as the Windows client.

| APK | Activity | SDL | Java in the APK |
|---|---|---|---|
| `RedGarden_Android_build_*.apk` (**default**) | the framework's `android.app.NativeActivity` | `native/rg_sdl.c` | **none** (`hasCode="false"`) |
| `RedGarden_Android_SDL_build_*.apk` (fallback) | SDL2's `SDLActivity` | real SDL2 | SDL's own glue (none of ours) |

On first launch it plays a **local match against the built-in bots**, the same as running the desktop client with no arguments.
Online play (`--queue`) isn't wired into the app yet.

## Controls (touch)
| Finger | Does |
|---|---|
| Tap | a left click: move, attack, select, buy in the shop, pick in the draft |
| One-finger drag | left-button drag (Tyler's box-select, the volume slider) |
| Two-finger pinch | zoom (mouse wheel); pinch all the way in for first person |
| Two fingers moved together | orbit the camera (right-drag) |
| **Q W E** buttons | abilities |
| **ITEM / SHOP / MENU** | `` ` `` (active item) / `B` / `Esc` (settings) |
| **TAB** (hold) | scoreboard |
| **RESET** (end screen only) | `R`, restart the local match |

Every decision behind this table (button positions and sizes, tap-versus-drag slop, pinch step, orbit clamp) is
`PARENA/stdlib/redgarden/touch_rules.prn` → `packages/simulation/touch_rules.c` (`scripts/gen_touch_rules.sh`; 29 hand-derived
checks in `scripts/test_touch_rules.sh`). `platform/rg_touch.c` is plumbing. It turns fingers into the SDL mouse, wheel and key
events `main.c` already handles, so the game code doesn't know about touch.

## How it fits together
- **`launcher/`** builds `libmain.so`, a copy of SHANKPIT_OG's launcher. It routes stdout/stderr to logcat and installs crash
  handlers, then `dlopen`s the game (`libredgarden.so`). After an unclean run, the next start uploads the backtrace and the
  logcat tail to IDUNA's unified log (`POST /api/v1/client-logs`, source `redgarden_android`). Read them with
  `EMILY/scripts/clientlogs.sh redgarden_android`.
- **`native/rg_sdl.c`** is the no-Java build's `libSDL2.so`: SHANKPIT_OG's `og_sdl.c` (EGL, AInputQueue, AAudio,
  AAssetManager) plus `SDL_QueueAudio`, cursors and `SDL_GL_DeleteContext`, which the arena also uses. Keep the two in step.
- **`platform/rg_android.c`** unpacks the APK's `assets/` into internal storage once per build and `chdir`s there (the client
  `fopen`s relative paths). It asks for a GLES2 context, starts gl4es, and **re-binds the EGL context afterwards**: gl4es's
  hardware probe unbinds it, which was SHANKPIT_OG's black screen. It also hands out GL entry points through gl4es.
- **`main.c`** stays the desktop file. Its `__ANDROID__` hooks: the four shaders in GLSL 1.20 (gl4es only translates 1.20),
  input through `rg_touch`, the button overlay drawn inside the swap, and no `redgarden_arena.log` (logcat has it).
  `-DRG_TOUCH_PREVIEW` builds the same touch layer and GLSL 1.20 shaders on the desktop, so both can be checked without a device.

## Build
```bash
android/scripts/fetch_deps.sh                       # SDL2, gl4es, mbedTLS (pinned, same as SHANKPIT_OG) -> android/third_party/
cd android && gradle assembleRelease                # no-Java build. JDK 17, SDK 34, NDK 26.3.11579264, cmake 3.22.1, Gradle 8.7
cd android && gradle -PrgNative=false assembleRelease   # SDLActivity fallback
```
Env knobs: `REDGARDEN_ANDROID_VERSION_CODE/NAME`, `REDGARDEN_ANDROID_KEYSTORE` (+`_PASSWORD`, `_KEY_ALIAS`, `_KEY_PASSWORD`).
Without a keystore the APK is signed with the debug key, so each CI build has a different signature and installing one over
another needs an uninstall first. A release keystore fixes that.

## Honest status (2026-11-29)
- **Verified here:** both APKs build. Every SDL and GL symbol the game and launcher import resolves against the libraries in the
  APK. The no-Java manifest is `hasCode=false` + NativeActivity. The 29 touch-rule checks pass. On the desktop (Xvfb, Mesa),
  the `RG_TOUCH_PREVIEW` build renders the GLSL 1.20 shaders the same as the 1.50 originals, the buttons clear the HUD, and
  injected finger events walk the hero (tap on ground) and open the shop (SHOP button).
- **Not yet verified:** a run on an Android device. gl4es on a real GPU, AAudio playback of the queued tones, and multi-touch
  pinch and orbit on glass have not been exercised.
- **Limits:** arm64 only; local play only (no online queue or IDUNA sign-in in the app yet: the account flow shells out to
  `curl` and a desktop browser); no controllers; the navigation bar stays visible on the no-Java build.
