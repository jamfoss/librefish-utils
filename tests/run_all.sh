#!/bin/sh
# run_all.sh - every test that can run on this machine (what 'make test' runs).
#
# Usage: tests/run_all.sh BINARY      (an ASan build is best: make asan)
#
# Needs only a shell and a C compiler for the unit tests; the tests that
# need python3 (smoke, contract, words) or script (image helper) are
# skipped, with the reason, when those are missing.
# Exit status: 0 when everything that ran passed.
BIN="$1"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
WORK="$ROOT/build/tests"
FAILED=0
# A fresh folder each run: tests write files (export -o ...) that must not
# exist yet
rm -rf "$WORK"
mkdir -p "$WORK"

have() { command -v "$1" >/dev/null 2>&1; }
run() {
    printf '\n== %s\n' "$1"
    shift
    "$@" || FAILED=$((FAILED + 1))
}
skip() { printf '\n== %s\nSKIP: %s\n' "$1" "$2"; }

run "Unit tests" "$HERE/unit/run_unit.sh"
run "Shell completions (against the program's help)" \
    "$HERE/tools/run_completions.sh" "$BIN"
run "YAML tool (tools/librefish-yaml)" "$HERE/tools/run_yaml.sh" "$BIN"
if have python3; then
    # (the smoke test makes its special database files with python3)
    run "Smoke test (every command, against the recorded outputs)" \
        env LF_BIN="$BIN" "$HERE/smoke/run_smoke.sh" check
    mkdir -p "$WORK/contract" "$WORK/words"
    "$HERE/make_fixture.sh" "$BIN" "$WORK/fixture.db"
    run "JSON contract (--json on every command)" python3 \
        "$HERE/smoke/json_contract.py" "$BIN" "$WORK/fixture.db" "$WORK/contract"
    run "Word lists (words.c against the schema)" python3 \
        "$HERE/smoke/check_words.py" "$BIN" "$WORK/words"
    run "Shell completions (pressing Tab in real shells)" python3 \
        "$HERE/tools/run_completions_tab.py"
    run "Photo cleaner (scripts/librefish-clean.py)" "$HERE/tools/run_clean.sh"
    if have script; then
        run "Image helper (tools/librefish-img.py)" "$HERE/tools/run_img.sh" "$BIN"
    else
        skip "Image helper (tools/librefish-img.py)" "'script' (util-linux) is not installed"
    fi
else
    skip "Smoke test, JSON contract, word lists, photo cleaner, image helper" \
        "python3 is not installed"
fi

echo
if [ "$FAILED" -eq 0 ]; then
    echo "ALL TESTS THAT RAN PASSED"
else
    echo "$FAILED TEST GROUP(S) FAILED"
fi
exit $((FAILED > 0))
