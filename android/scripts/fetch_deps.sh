#!/usr/bin/env bash
# fetch_deps.sh -- pinned third-party sources for the native Android build (cloned, never committed: third_party/ is
# gitignored). Same pins as SHANKPIT/android-og. SDL2: headers for every build, plus SDLActivity for the -PrgNative=false
# fallback; gl4es: the client's GL -> GLES2; mbedTLS: the launcher's crash upload.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p third_party
clone() { # name url ref
    if [ -d "third_party/$1/.git" ]; then return 0; fi
    git clone -q --depth 1 --branch "$3" --recurse-submodules --shallow-submodules "$2" "third_party/$1"
}
clone SDL2      https://github.com/libsdl-org/SDL.git      release-2.30.9
if [ ! -d third_party/gl4es/.git ]; then
    git clone -q https://github.com/ptitSeb/gl4es.git third_party/gl4es
    git -C third_party/gl4es checkout -q 8b1a3da5d2331d0f88b70be25963182d46eed857
fi
# mbedTLS: the crash reporter (launcher/) talks HTTPS to IDUNA from plain C; the NDK has no C TLS API.
clone mbedtls   https://github.com/Mbed-TLS/mbedtls.git    v3.6.2
# the client includes <SDL2/SDL.h>; SDL ships its headers flat, so give them the SDL2/ prefix
mkdir -p third_party/inc/SDL2
cp -f third_party/SDL2/include/*.h third_party/inc/SDL2/
echo "deps ready in $(pwd)/third_party"
