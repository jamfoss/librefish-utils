#!/usr/bin/env bash
# run_img.sh - checks tools/librefish-img.py, the image helper that wraps
# librefish: every command but 'view -I' must behave exactly like plain
# librefish, and 'view -I' must turn the image blocks into pictures (or a
# one-line note) without breaking the text, the exit code or the editor.
#
# Usage: tests/tools/run_img.sh [librefish binary]   (default ./librefish)
# Needs: python3, script (util-linux, for a pseudo-terminal); chafa for the
# picture checks (they are skipped without it).
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
BIN="$(cd "$(dirname "${1:-$ROOT/librefish}")" && pwd)/$(basename "${1:-$ROOT/librefish}")"
HELPER="$ROOT/tools/librefish-img.py"
WORK="$(mktemp -d -t librefish-img.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
BAD=0
pass() { printf 'PASS  %s\n' "$1"; }
fail() { printf 'FAIL  %s\n' "$1"; BAD=$((BAD + 1)); }
strip() { sed 's/\x1b\[[0-9;?]*[a-zA-Z]//g'; }

for tool in python3 script; do
    command -v "$tool" >/dev/null || { echo "SKIP: $tool not found"; exit 0; }
done
[ -x "$BIN" ] || { echo "no librefish binary at $BIN"; exit 2; }

# A database whose fish 3 has a real 64x64 thumbnail
DB="$WORK/fish.db"
"$ROOT/tests/make_fixture.sh" "$BIN" "$DB"
python3 - "$WORK/thumb.png" <<'EOF'
import struct, sys, zlib
w = h = 64
raw = b"".join(b"\0" + b"".join(bytes((x * 4 % 256, y * 4 % 256, 160)) for x in range(w)) for y in range(h))
chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                              + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
EOF
printf '{"thumbnail": "%s"}\n' "$WORK/thumb.png" > "$WORK/thumb.json"
"$BIN" -p "$DB" -F fish modify 3 --from "$WORK/thumb.json" >/dev/null || { echo "setup failed"; exit 2; }

export LIBREFISH_BIN="$BIN"
# Runs the helper on a pseudo-terminal (a real tty for isatty()), 200 rows
# so 'less -F' quits at once; a timeout so a waiting pager can never hang
# the test (the pager test presses q itself).
# When the test runs from a terminal (make test typed at a prompt), script
# must not read that terminal: timeout runs it in the background, and a
# background program that changes the terminal's mode is stopped by the
# system until the timeout kills it. So stdin comes from /dev/null then;
# a pipe (the pager test's keypress) is passed through as it is.
on_tty() {
    if [ -t 0 ]; then
        timeout 30 script -qec "stty rows 200 cols 120; $*" /dev/null </dev/null
    else
        timeout 30 script -qec "stty rows 200 cols 120; $*" /dev/null
    fi
}

# 1. Any other command: the helper becomes librefish (identical output,
#    and not empty: two empty outputs would also be "identical")
OUT="$(on_tty "$HELPER -p $DB fish list")"
if echo "$OUT" | strip | grep -q 'Largemouth Bass' &&
    [ "$OUT" = "$(on_tty "$BIN -p $DB fish list")" ]; then
    pass "fish list: identical to plain librefish"
else fail "fish list differs through the helper"; fi

# 2. --json: untouched, valid JSON with the base64 kept
if on_tty "$HELPER -p $DB --json fish view 3 -I" | python3 -c \
    'import json,sys; assert "base64" in json.loads(sys.stdin.read())["thumbnail"]'; then
    pass "--json view -I: valid JSON, data kept"
else fail "--json view -I"; fi

# 3. modify -I opens the editor normally (never captured)
if EDITOR=true on_tty "$HELPER -p $DB fish modify 3 -I" | strip | grep -q 'no changes made'; then
    pass "modify -I: the editor runs normally"
else fail "modify -I"; fi

# 4. Not a terminal: passed through, the raw block is printed
if [ "$("$HELPER" -p "$DB" fish view 3 -I | grep -c '^-----BEGIN TERMINAL IMAGE thumbnail image/png thumb.png-----$')" = 1 ]; then
    pass "piped: raw image block passed through"
else fail "piped output"; fi

# 5. Errors keep their message and exit code
OUT="$(LIBREFISH_PAGER=0 on_tty "$HELPER -p $DB fish view 999 -I; echo exit=\$?" | strip)"
if echo "$OUT" | grep -q "no fish matching identifier '999'" && echo "$OUT" | grep -q 'exit=3'; then
    pass "missing fish: message and exit code 3 kept"
else fail "missing fish: $OUT"; fi

# 6. Without chafa: one line names the image, the text follows
mkdir -p "$WORK/nochafa"
ln -s "$(command -v python3)" "$WORK/nochafa/python3"
OUT="$(LIBREFISH_PAGER=0 on_tty "env PATH=$WORK/nochafa python3 $HELPER -p $DB fish view 3 -I" | strip)"
if echo "$OUT" | grep -q '^\[thumbnail: thumb.png, install chafa to see it\]' &&
    echo "$OUT" | grep -q 'Largemouth Bass'; then
    pass "no chafa: one-line note, then the fish"
else fail "no chafa: $(echo "$OUT" | head -2)"; fi

# 7. No LIBREFISH_BIN and nothing in PATH: the helper finds the build in
#    the repository root (the script in tools/, the program in ..)
mkdir -p "$WORK/repo/tools"
cp "$HELPER" "$WORK/repo/tools/" && cp "$BIN" "$WORK/repo/librefish"
if (unset LIBREFISH_BIN; cd "$WORK/repo" && PATH=/usr/bin:/bin \
    python3 tools/librefish-img.py -p "$DB" fish list) | grep -q 'Largemouth Bass'; then
    pass "finds ../librefish without LIBREFISH_BIN or PATH"
else fail "repository-root lookup"; fi

if command -v chafa >/dev/null; then
    # 8. With chafa: a picture (colored blocks), no raw block, no terminal
    #    queries (they would come back as junk typed at the prompt)
    OUT="$(LIBREFISH_PAGER=0 on_tty "$HELPER -p $DB fish view 3 -I")"
    if ! echo "$OUT" | grep -q 'BEGIN TERMINAL IMAGE' &&
        echo "$OUT" | grep -q $'\e\[38;2;' &&
        ! echo "$OUT" | grep -q $'\e\]10;?\|\e\[0c' &&
        echo "$OUT" | strip | grep -q 'Thumbnail .*thumb.png'; then
        pass "chafa: picture shown, text kept, no terminal queries"
    else fail "chafa picture"; fi

    # 9. Through the pager: text characters only (no sixel or kitty data)
    OUT="$( (sleep 2; printf q) | on_tty "$HELPER -p $DB fish view 3 -I")"
    if echo "$OUT" | strip | grep -q 'Largemouth Bass' && ! echo "$OUT" | grep -q $'\eP\|\e_G'; then
        pass "pager: everything shown, text characters only"
    else fail "pager output"; fi
else
    echo "SKIP  chafa not installed: picture checks skipped"
fi

[ "$BAD" -eq 0 ] && echo "ALL PASSED" || echo "$BAD FAILED"
exit $((BAD > 0))
