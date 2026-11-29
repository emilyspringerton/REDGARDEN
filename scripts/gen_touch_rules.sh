#!/usr/bin/env bash
# gen_touch_rules.sh -- regenerate packages/simulation/touch_rules.c from PARENA.
#
# Every decision about what a finger on the glass means in the Android arena client (on-screen buttons, tap vs drag,
# pinch zoom, two-finger orbit) lives in PARENA/stdlib/redgarden/touch_rules.prn; android/rg_touch.c is plumbing.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
parena_dir="${PARENA_DIR:-$root/../PARENA}"
if [ -x "$parena_dir/.parena-bootstrap" ]; then
    parena_bin="$parena_dir/.parena-bootstrap"
elif [ -x "$parena_dir/parena" ]; then
    parena_bin="$parena_dir/parena"
else
    (cd "$parena_dir" && make .parena-bootstrap >/dev/null)
    parena_bin="$parena_dir/.parena-bootstrap"
fi
"$parena_bin" build "$parena_dir/stdlib/redgarden/touch_rules.prn" -o "$root/packages/simulation/touch_rules.c"
echo "regenerated packages/simulation/touch_rules.c"
