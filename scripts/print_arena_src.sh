#!/usr/bin/env bash
# print_arena_src.sh -- the arena client's sources as build_arena.sh compiles them, for other build systems (android/CMakeLists.txt).
#   print_arena_src.sh files      the .c files, repo-relative, one per line
#   print_arena_src.sh includes   the -include'd headers (the PARENA mod hosts), repo-relative, one per line
# build_arena.sh stays the single source of truth: this only reads it.
set -euo pipefail
src="$(cd "$(dirname "$0")" && pwd)/build_arena.sh"
case "${1:-files}" in
    files)    sed -n 's#^[[:space:]]*"${ROOT_DIR}/\([^"]*\.c\)".*#\1#p' "$src" ;;
    includes) sed -n 's#^[[:space:]]*-include "${ROOT_DIR}/\([^"]*\)".*#\1#p' "$src" ;;
    *) echo "usage: $0 files|includes" >&2; exit 2 ;;
esac
