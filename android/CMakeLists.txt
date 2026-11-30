# RED GARDEN for Android: the same C arena client the desktop builds (apps/arena), compiled with the NDK.
# Same shape as SHANKPIT/android-og (SHANKPIT_OG, which runs on the founder's tablet): gl4es for GL, libmain.so = crash-reporting
# launcher that dlopen()s the game, and either real SDL2 + SDLActivity or (RG_NATIVE) our own libSDL2.so on NativeActivity, no Java.
cmake_minimum_required(VERSION 3.22)
project(redgarden_android C)

get_filename_component(RG ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
set(DEPS ${CMAKE_CURRENT_LIST_DIR}/third_party)
if(NOT EXISTS ${DEPS}/gl4es/CMakeLists.txt)
    message(FATAL_ERROR "run android/scripts/fetch_deps.sh first")
endif()

option(RG_NATIVE "NativeActivity + native/rg_sdl.c (no Java) instead of SDLActivity + SDL2" ON)
set(GLUE ${ANDROID_NDK}/sources/android/native_app_glue)
if(RG_NATIVE)
    add_library(SDL2 SHARED native/rg_sdl.c)
    target_include_directories(SDL2 PRIVATE ${DEPS}/inc ${GLUE})
    target_compile_options(SDL2 PRIVATE -O2 -Wall -Wno-unused-parameter)
    target_link_libraries(SDL2 PRIVATE EGL aaudio android log dl)
else()
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    add_subdirectory(${DEPS}/SDL2 SDL2 EXCLUDE_FROM_ALL)
endif()

# gl4es: the client's GL (fixed-function HUD + GLSL 1.20 shaders on Android) -> GLES2. NO_INIT_CONSTRUCTOR: initialised after the
# context exists (rg_android_post_context), which also exports initialize_gl4es.
set(NOX11 ON CACHE BOOL "" FORCE)
set(USE_ANDROID_LOG ON CACHE BOOL "" FORCE)
set(STATICLIB OFF CACHE BOOL "" FORCE)
add_compile_definitions(NO_INIT_CONSTRUCTOR)
add_subdirectory(${DEPS}/gl4es gl4es EXCLUDE_FROM_ALL)
set_target_properties(GL PROPERTIES SUFFIX ".so" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")

# --- the arena client: scripts/build_arena.sh stays the single source of truth (read via scripts/print_arena_src.sh) -------
foreach(kind files includes)
    execute_process(COMMAND bash ${RG}/scripts/print_arena_src.sh ${kind}
                    OUTPUT_VARIABLE OUT OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE RC)
    if(NOT RC EQUAL 0)
        message(FATAL_ERROR "scripts/print_arena_src.sh ${kind} failed")
    endif()
    string(REPLACE "\n" ";" OUT "${OUT}")
    set(ARENA_${kind} "")
    foreach(f ${OUT})
        if(kind STREQUAL "files")
            list(APPEND ARENA_files ${RG}/${f})
        else()
            list(APPEND ARENA_includes "SHELL:-include ${RG}/${f}")
        endif()
    endforeach()
endforeach()
set(ARENA_FILES ${ARENA_files})
set(ARENA_INCLUDES ${ARENA_includes})
list(LENGTH ARENA_FILES N_ARENA)
if(N_ARENA LESS 10)
    message(FATAL_ERROR "could not read the arena file list from scripts/build_arena.sh (got ${N_ARENA})")
endif()

add_library(redgarden SHARED
    ${ARENA_FILES}
    ${RG}/packages/simulation/touch_rules.c        # PARENA mod: what a finger means
    ${CMAKE_CURRENT_LIST_DIR}/platform/rg_touch.c
    ${CMAKE_CURRENT_LIST_DIR}/platform/rg_android.c
    ${CMAKE_CURRENT_LIST_DIR}/platform/rg_https.c)     # IDUNA account calls over mbedTLS (no curl on Android)
target_include_directories(redgarden PRIVATE ${RG}/packages ${RG}/packages/simulation ${DEPS}/inc ${DEPS}/gl4es/include)
target_compile_definitions(redgarden PRIVATE _DEFAULT_SOURCE RG_ACCOUNT_PLATFORM_HTTP)
target_compile_options(redgarden PRIVATE -std=c99 -O2 -w -fno-strict-aliasing ${ARENA_INCLUDES})
target_link_libraries(redgarden PRIVATE SDL2 GL m log android dl mbedtls mbedx509 mbedcrypto)  # mbedtls: added below

# --- the launcher: libmain.so. Crash capture + automatic upload to IDUNA, then dlopen()s the game -----------------------------
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory(${DEPS}/mbedtls mbedtls EXCLUDE_FROM_ALL)
add_library(main SHARED launcher/launcher.c launcher/report.c)
target_include_directories(main PRIVATE launcher)
target_compile_definitions(main PRIVATE OG_VERSION="$ENV{REDGARDEN_ANDROID_VERSION_NAME}")
target_link_libraries(main PRIVATE mbedtls mbedx509 mbedcrypto log)
if(RG_NATIVE)
    target_sources(main PRIVATE ${GLUE}/android_native_app_glue.c)
    target_include_directories(main PRIVATE ${GLUE})
    target_compile_definitions(main PRIVATE OG_NATIVE=1)
    target_link_libraries(main PRIVATE SDL2 android)
    target_link_options(main PRIVATE -u ANativeActivity_onCreate)
endif()
add_dependencies(main redgarden)
