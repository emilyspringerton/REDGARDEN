#!/usr/bin/env bash
# test_touch_rules.sh -- host test of the PARENA touch rules the Android client uses (no SDL, no Android).
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/rg_touch_rules_test"
gcc -std=c99 -Wall -Wextra -pedantic -I"$root/packages/simulation" \
    "$root/packages/simulation/touch_rules_test.c" "$root/packages/simulation/touch_rules.c" -o "$out" -lm
"$out"
