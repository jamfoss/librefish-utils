#!/usr/bin/env bash
# run_unit.sh - build and run the unit tests with gcc and clang, under
# AddressSanitizer and UndefinedBehaviorSanitizer.
# Usage: tests/unit/run_unit.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
WORK="$(mktemp -d -t librefish-unit.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
FLAGS="-std=c99 -Wall -Wextra -Wpedantic -Wshadow -g -fsanitize=address,undefined"
# error.c prints through style.c/sanitty and builds JSON with cJSON.
DEPS=("$ROOT/src/error.c" "$ROOT/src/output.c" "$ROOT/src/style.c"
    "$ROOT/vendor/sanitty.c" "$ROOT/vendor/metrimp.c" "$ROOT/vendor/cJSON.c")
rc=0
for cc in gcc clang; do
    command -v "$cc" >/dev/null || continue
    $cc $FLAGS "$ROOT/tests/unit/test_error.c" "${DEPS[@]}" -lm \
        -o "$WORK/test_error_$cc"
    echo "== test_error ($cc)"
    "$WORK/test_error_$cc" 2>/dev/null || rc=1
    $cc $FLAGS "$ROOT/tests/unit/test_metrimp.c" "$ROOT/vendor/metrimp.c" -lm \
        -o "$WORK/test_metrimp_$cc"
    echo "== test_metrimp ($cc)"
    "$WORK/test_metrimp_$cc" || rc=1
    $cc $FLAGS "$ROOT/tests/unit/test_b64lite.c" "$ROOT/vendor/b64lite.c" \
        -o "$WORK/test_b64lite_$cc"
    echo "== test_b64lite ($cc)"
    "$WORK/test_b64lite_$cc" || rc=1
done
exit $rc
