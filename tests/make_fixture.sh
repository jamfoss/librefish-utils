#!/bin/sh
# make_fixture.sh - builds the test database from the text files in
# tests/data/, with the librefish being tested (so it always has the
# current schema). No database file is kept in the repository.
#
# Usage: tests/make_fixture.sh BINARY OUTPUT.db [--examples]
#
#   --examples  also import everything in examples/data/ (more, and more
#               varied, data for the fuzzer and stress run; never used for
#               the recorded-output tests, so examples can change freely)
#
# The recorded outputs (tests/smoke/golden/) name rows by id, so the order
# below is fixed: the bundle first (families, genera, gear, then fish 1-4
# in order), then fish 4's images, then rod 1's thumbnail (image ids 1-5).
# tests/data/ is frozen: change it only together with re-recorded goldens.
set -e
BIN="$1"
OUT="$2"
DATA="$(cd "$(dirname "$0")/data" && pwd)"
EXAMPLES="$(cd "$(dirname "$0")/../examples/data" && pwd)"

[ -n "$BIN" ] && [ -n "$OUT" ] || {
    echo "usage: $0 BINARY OUTPUT.db [--examples]" >&2
    exit 2
}
# Both paths are used after the cd below, so make them absolute first
case "$BIN" in */*) BIN="$(cd "$(dirname "$BIN")" && pwd)/$(basename "$BIN")" ;; esac
case "$OUT" in /*) ;; *) OUT="$(pwd)/$OUT" ;; esac
rm -f "$OUT"

# Image paths in the JSON are relative to tests/data/
cd "$DATA"
"$BIN" -p "$OUT" init >/dev/null
"$BIN" -p "$OUT" import fixture.json >/dev/null
"$BIN" -p "$OUT" fish modify 4 --from fish4_photos.json >/dev/null
"$BIN" -p "$OUT" fish modify 4 --from fish4_thumbnail_primary.json >/dev/null
"$BIN" -p "$OUT" rod modify 1 --from rod1_thumbnail.json >/dev/null

if [ "${3:-}" = --examples ]; then
    cd "$EXAMPLES"
    "$BIN" -p "$OUT" --force import gear_bundle.json >/dev/null
    for fish in fish/*.json; do
        "$BIN" -p "$OUT" --force fish import "$fish" >/dev/null
    done
fi
