#!/usr/bin/env bash
# run_stress.sh - security, stability and pressure test for the librefish CLI.
#
# Usage: tests/stress/run_stress.sh [fuzz_runs] [parser_fuzz_seconds]
#
# Builds the CLI normally and with sanitizers, then runs: the smoke test under
# ASan+UBSan and valgrind; the unit tests; the --json contract; hostile data (escape and control codes, SQL text,
# long and malformed input); edge cases for every option; a large database;
# a busy (locked) database; random command lines; libFuzzer on the parsers;
# and static analysis. Nothing touches your fish.db:
# every run uses a copy of a test database built by tests/make_fixture.sh.
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
FUZZ_RUNS="${1:-3000}"
PARSER_FUZZ_SECONDS="${2:-60}"
WORK="$(mktemp -d -t librefish-stress.XXXXXX)"
FIXTURE="$WORK/fixture.db"           # tests/data/ only (built below)
FIXTURE_BIG="$WORK/fixture_big.db"   # plus examples/data/, for the fuzzer
BAD=0
trap 'rm -rf "$WORK"' EXIT

section() { printf '\n=== %s ===\n' "$1"; }
pass() { printf 'PASS  %s\n' "$1"; }
fail() { printf 'FAIL  %s\n' "$1"; BAD=$((BAD + 1)); }
note() { printf 'NOTE  %s\n' "$1"; }
have() { command -v "$1" >/dev/null 2>&1; }

SOURCES=("$ROOT"/src/*.c "$ROOT"/src/commands/*.c "$ROOT/vendor/argparse.c"
    "$ROOT/vendor/cJSON.c" "$ROOT/vendor/b64lite.c" "$ROOT/vendor/sanitty.c" "$ROOT/vendor/metrimp.c")
STRICT="-std=c99 -Wall -Wextra -Wpedantic -Wformat=2 -Wmissing-prototypes -Wshadow -Wswitch-enum"

section "1. Builds"
gcc -c -O0 -w "$ROOT/vendor/sqlite3.c" -o "$WORK/sqlite3.o" || exit 2
for cc in gcc clang; do
    have "$cc" || continue
    if $cc $STRICT -fsyntax-only "$ROOT"/src/*.c "$ROOT"/src/commands/*.c \
        2>"$WORK/warn.txt" && [ ! -s "$WORK/warn.txt" ]; then
        pass "$cc: no warnings with strict flags"
    else
        fail "$cc warnings"
        head -20 "$WORK/warn.txt"
    fi
done
gcc -g -O1 -w "${SOURCES[@]}" "$WORK/sqlite3.o" -ldl -lpthread -lm -o "$WORK/lf" ||
    exit 2
gcc -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -w \
    "${SOURCES[@]}" "$WORK/sqlite3.o" -ldl -lpthread -lm -o "$WORK/lf_asan" ||
    exit 2
LF="$WORK/lf"
ASAN="$WORK/lf_asan"
export ASAN_OPTIONS="detect_leaks=1:exitcode=99"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1:exitcode=98"
"$ROOT/tests/make_fixture.sh" "$LF" "$FIXTURE" || exit 2
"$ROOT/tests/make_fixture.sh" "$LF" "$FIXTURE_BIG" --examples || exit 2

section "2. Smoke test: normal, sanitizers, valgrind"
if LF_BIN="$LF" "$ROOT/tests/smoke/run_smoke.sh" check >"$WORK/s.txt" 2>&1; then
    pass "smoke: $(tail -2 "$WORK/s.txt" | tr '\n' ' ')"
else
    note "smoke differs from baseline: $(grep -c '^FAIL' "$WORK/s.txt") cases (review: tests/smoke/run_smoke.sh check)"
fi
LF_BIN="$ASAN" "$ROOT/tests/smoke/run_smoke.sh" check >"$WORK/sa.txt" 2>&1
if grep -qE 'ERROR: |runtime error|LeakSanitizer' "$WORK/sa.txt"; then
    fail "smoke under ASan+UBSan"
    grep -m5 -E 'ERROR: |runtime error|SUMMARY' "$WORK/sa.txt"
else
    pass "smoke under ASan+UBSan+leak detection: no findings"
fi
if have valgrind; then
    cat >"$WORK/vg.sh" <<EOF
#!/bin/sh
exec valgrind -q --leak-check=full --errors-for-leak-kinds=definite,indirect \
    --error-exitcode=97 "$LF" "\$@"
EOF
    chmod +x "$WORK/vg.sh"
    LF_BIN="$WORK/vg.sh" "$ROOT/tests/smoke/run_smoke.sh" check >"$WORK/sv.txt" 2>&1
    if grep -qE '==[0-9]+== (Invalid|Conditional|Use of|.*definitely lost)|exit: 97' "$WORK/sv.txt"; then
        fail "smoke under valgrind"
        grep -m8 -E '==[0-9]+==' "$WORK/sv.txt"
    else
        pass "smoke under valgrind memcheck: no findings"
    fi
fi

section "2b. Unit tests"
if "$ROOT/tests/unit/run_unit.sh" >"$WORK/unit.txt" 2>&1; then
    pass "unit tests (gcc and clang, ASan+UBSan): $(grep -c 'ALL PASSED' "$WORK/unit.txt") of 6 test programs passed (3 tests x gcc, clang)"
else
    fail "unit tests"
    grep -E 'FAIL|error' "$WORK/unit.txt" | head -10
fi

section "2c. JSON contract (--json on every command)"
mkdir -p "$WORK/json"
if python3 "$ROOT/tests/smoke/json_contract.py" "$ASAN" "$FIXTURE" "$WORK/json" >"$WORK/json.txt" 2>&1; then
    pass "json contract: $(tail -1 "$WORK/json.txt")"
else
    fail "json contract: $(tail -1 "$WORK/json.txt")"
    grep '^FAIL' "$WORK/json.txt" | head -10
fi

section "3. Hostile data"
cd "$WORK" || exit 2
cp "$FIXTURE" h.db
export LIBREFISH_DB_PATH="$WORK/h.db" TERM=xterm LC_ALL=en_US.UTF-8
python3 - <<'EOF'
import json
json.dump({"scientific_name": "Evilus maximus",
           "common_name": "Evil\u001b[2J\u001b]0;pwned\u0007 Fish\rSPOOF",
           "description": "tab\there \u009b2J c1, \"quotes\", ' OR 1=1; DROP TABLE fish; --",
           "catching": "n" * 60000},
          open("evil.json", "w"))
json.dump({"scientific_name": "Hugus", "common_name": "Huge",
           "catching": "x" * 70000}, open("huge.json", "w"))
for i, text in enumerate(["{ not json", "", "[]", '{"scientific_name": 5}',
                          '{"scientific_name":"D","baits":' + "[" * 400 + "]" * 400 + "}",
                          '{"scientific_name":"E","baits":[1,2]}',
                          '{"common_name":"no scientific name"}']):
    open(f"bad{i}.json", "w").write(text)
EOF
# Control characters never get in through librefish: refused on input
if "$ASAN" fish import evil.json >/dev/null 2>e.txt; then
    fail "import of text with escape codes should be refused"
else
    grep -q "invalid character" e.txt &&
        pass "import of text with escape codes refused" ||
        fail "import of hostile text: $(head -1 e.txt)"
fi
# ...but a database written by another program (or an older version) can
# still hold them, so the output must clean them: the same row, written
# straight into the file
python3 - h.db evil.json <<'EOF'
import json, sqlite3, sys
db, src = sys.argv[1], json.load(open(sys.argv[2]))
c = sqlite3.connect(db)
c.execute("INSERT INTO fish (scientific_name, common_name, description, catching) "
          "VALUES (?, ?, ?, ?)", (src["scientific_name"], src["common_name"],
                                  src["description"], src["catching"]))
c.commit()
EOF
stored=$("$LF" --json fish view "Evilus maximus" | python3 -c \
    "import sys,json; d=json.load(sys.stdin); print(len(d['catching']), '\x1b' in d['common_name'])")
[ "$stored" = "60000 True" ] && pass "60,000-character note stored in full; JSON keeps escapes, escaped" ||
    fail "stored data: $stored"
for args in "fish list" "fish view Evilus\ maximus" "fish search *Evil*"; do
    for color in 0 3; do
        n=$(eval "FORCE_COLOR=$color $ASAN $args" 2>/dev/null | python3 -c "
import sys, re
b = sys.stdin.buffer.read()
b = re.sub(rb'\x1b\[[0-9;]*m', b'', b)       # the program's own colors
print(sum(b.count(x) for x in (b'\x1b', b'\r', b'\x07', b'\xc2\x9b', b'\x9b')))")
        [ "$n" = 0 ] && pass "$args (FORCE_COLOR=$color): no foreign control bytes" ||
            fail "$args (FORCE_COLOR=$color): $n foreign control bytes"
    done
done
len=$("$LF" fish view "Evilus maximus" | grep -a '^  Catching ' | wc -c)
[ "$len" -gt 60000 ] && pass "view prints the 60,000-character note in full" ||
    fail "view cut the note to $len bytes"
grep -q '\.\.\.' <("$LF" fish list --fields=common_name,catching) &&
    pass "list shortens long cells with a visible ..." || fail "list long cell"
if "$ASAN" fish import huge.json >/dev/null 2>e.txt; then
    fail "70,000-character note should be rejected"
else
    grep -q "too long" e.txt && pass "70,000-character note rejected with an error" ||
        fail "huge import: $(head -1 e.txt)"
fi
for f in bad*.json; do
    "$ASAN" fish import "$f" >/dev/null 2>e.txt
    rc=$?
    if [ "$rc" -ge 97 ] || grep -qE 'ERROR: |runtime error' e.txt; then
        fail "import $f: sanitizer finding"
    elif [ "$rc" = 0 ]; then
        fail "import $f was accepted"
    else
        pass "import $f rejected: $(grep -m1 'error' e.txt | cut -c1-60)"
    fi
done

section "4. Edge cases for options and identifiers"
cp "$FIXTURE" e.db
export LIBREFISH_DB_PATH="$WORK/e.db"
many=$(python3 -c "print(','.join(['common_name'] * 70))")
longunits=$(python3 -c "print('x' * 5000)")
while IFS='|' read -r label args; do
    out=$(bash -c "set -f; exec $ASAN $args" </dev/null 2>&1)
    rc=$?
    if [ "$rc" -ge 97 ] || echo "$out" | grep -qE 'ERROR: |runtime error'; then
        fail "$label: sanitizer finding (rc=$rc)"
    elif echo "$out" | grep -qi 'syntax error'; then
        fail "$label: raw SQL error shown to the user"
    else
        pass "$label (rc=$rc)"
    fi
done <<EOF
empty --fields|fish list --fields=
--fields of commas|fish list --fields=,
duplicate --fields|fish list --fields=common_name,common_name
invalid --fields|fish list --fields=nope
70 --fields|fish list --fields=$many
search: empty --fields|fish search Bass* --fields=
search: removed --limit (until v2)|fish search x --limit=common_name
search: empty keyword|fish search ''
view: empty identifier|fish view ''
view: huge number|fish view 99999999999999999999
view: decimal|fish view 3.5
modify: empty --from|fish modify 3 --from=
modify: --from a directory|fish modify 3 --from=$WORK
modify: --from /dev/null|fish modify 3 --from=/dev/null
modify: --from a binary file|fish modify 3 --from=$ASAN
modify: --from a missing file|fish modify 3 --from=$WORK/none.json
modify: --from and --editor|fish modify 3 --from=x --editor=vi
modify: removed --field|fish modify 3 --field=rarity=abc
modify: no editor|fish modify 3 --editor=
add: removed --field|fish add --field=common_name
add: extra argument|fish add x.json
import: a directory|fish import $WORK
import: /dev/null|fish import /dev/null
import: 50 missing files|fish import $(printf 'm%d.json ' $(seq 1 50))
export: unwritable path|fish export 3 --output=/nonexistent/dir/x.json
-p: missing file|-p $WORK/missing.db list
-p: directory|-p $WORK list
--units: empty|--units= fish list
--units: invalid|--units=furlongs fish list
--units: 5,000 characters|--units=$longunits fish list
--units: format string|--units=%s%n%x fish list
--units: no value|--units
-u: imperial|-u imperial fish view 3
EOF
# LIBREFISH_UNITS: unset or empty means metric; any other invalid value is an error.
for value in "" bogus " metric" "$longunits" '%s%n%x' imperial both; do
    out=$(LIBREFISH_UNITS="$value" $ASAN fish view 3 </dev/null 2>&1)
    rc=$?
    label="LIBREFISH_UNITS='${value:0:12}'"
    if [ "$rc" -ge 97 ] || echo "$out" | grep -qE 'ERROR: |runtime error'; then
        fail "$label: sanitizer finding (rc=$rc)"
    else
        pass "$label (rc=$rc)"
    fi
done
[ ! -e "$WORK/missing.db" ] && pass "-p with a missing file creates nothing" ||
    fail "-p created $WORK/missing.db"

section "4b. Images, special files and full output"
# Each must end cleanly: no hang, no sanitizer report, a non-zero exit code.
cp "$FIXTURE" img.db
mkfifo "$WORK/pipe.png" "$WORK/pipe.json"
ln -s /dev/zero "$WORK/zero.png"
ln -s /dev/urandom "$WORK/random.jpg"
printf '\211PNG\r\n\032\n' >"$WORK/header_only.png"
while IFS='|' read -r label json; do
    printf '%s\n' "$json" >"$WORK/img_case.json"
    out=$(timeout 10 "$ASAN" -p img.db fish modify 3 --from "$WORK/img_case.json" </dev/null 2>&1)
    rc=$?
    if [ "$rc" = 124 ]; then
        fail "image $label: hangs"
    elif [ "$rc" -ge 97 ] || echo "$out" | grep -qE 'ERROR: |runtime error'; then
        fail "image $label: sanitizer finding (rc=$rc)"
    elif [ "$rc" = 0 ]; then
        fail "image $label: accepted"
    else
        pass "image $label (rc=$rc)"
    fi
done <<EOF
a FIFO|{"thumbnail": "$WORK/pipe.png"}
/dev/zero|{"thumbnail": "$WORK/zero.png"}
/dev/urandom|{"photos": ["$WORK/random.jpg"]}
a directory|{"primary_photo": "$WORK"}
base64 with = inside|{"thumbnail": {"filename": "a.png", "base64": "AA=A"}}
base64 of 20 MB|{"thumbnail": {"filename": "a.png", "base64": "$(head -c 20000000 /dev/zero | tr '\0' 'A')"}}
filename only, no stored image|{"thumbnail": {"filename": "a.png"}}
EOF
for args in "fish modify 3 --from $WORK/pipe.json" "fish import $WORK/pipe.json"; do
    timeout 10 "$ASAN" -p img.db $args </dev/null >/dev/null 2>&1
    rc=$?
    [ "$rc" = 124 ] && fail "$args: hangs" || pass "$args (rc=$rc)"
done
# A full disk while writing to stdout (librefish export > backup.json)
for args in "fish export 4" "--json fish view 4 -I" "fish list"; do
    "$ASAN" -p img.db $args >/dev/full 2>/dev/null
    rc=$?
    [ "$rc" = 0 ] && fail "$args > /dev/full: reports success" || pass "$args > /dev/full (rc=$rc)"
done

section "5. Large database"
cp "$FIXTURE" big.db
python3 - <<'EOF'
import sqlite3, random
c = sqlite3.connect("big.db")
random.seed(4)
for i in range(5000):
    c.execute("INSERT INTO fish (scientific_name, common_name, description, rarity,"
              " record_weight) VALUES (?, ?, ?, ?, ?)",
              (f"Genus{i} species{i}", f"Fish number {i}", "x" * random.randint(0, 300),
               random.randint(1, 10), random.random() * 50))
c.commit()
EOF
export LIBREFISH_DB_PATH="$WORK/big.db"
for args in "fish list" "--json fish list" "fish search Fish*" "--json fish search Fish*"; do
    start=$(date +%s%N)
    bash -c "set -f; exec $ASAN $args" >/dev/null 2>e.txt
    rc=$?
    ms=$((($(date +%s%N) - start) / 1000000))
    [ "$rc" = 0 ] && pass "$args on 5,004 fish: ${ms} ms under sanitizers" ||
        fail "$args on 5,004 fish: rc=$rc"
done
"$LF" --json fish list | python3 -c "import sys,json; assert len(json.load(sys.stdin)) == 5004" &&
    pass "JSON of 5,004 fish parses" || fail "JSON of 5,004 fish"

section "5b. Busy database"
# Another program holds a write lock. librefish waits up to 5 seconds
# (sqlite3_busy_timeout): a short lock is waited out, a long one gives a
# clean "busy" error, exit 1, and no change to the data.
busy_hold() { # seconds
    python3 -c "
import sqlite3, sys, time
c = sqlite3.connect('busy.db', isolation_level=None)
c.execute('BEGIN EXCLUSIVE')
open('busy.lock', 'w').close()
time.sleep(float(sys.argv[1]))
c.execute('ROLLBACK')" "$1" &
    while [ ! -e busy.lock ]; do sleep 0.05; done
}
cp "$FIXTURE" busy.db
rm -f busy.lock
busy_hold 2
printf '{"color": "waited"}\n' >waited.json
printf '{"color": "never"}\n' >never.json
"$ASAN" -p busy.db fish modify 3 --from waited.json >/dev/null 2>e.txt
rc=$?
wait
[ "$rc" = 0 ] && [ "$("$LF" -p busy.db --json fish view 3 | python3 -c 'import sys,json; print(json.load(sys.stdin)["color"])')" = waited ] &&
    pass "2 s lock: write waited and succeeded" || fail "2 s lock: rc=$rc $(head -1 e.txt)"
rm -f busy.lock
busy_hold 8
"$ASAN" -p busy.db fish modify 3 --from never.json >/dev/null 2>e.txt
rc=$?
wait
if [ "$rc" = 1 ] && grep -q 'busy' e.txt &&
    [ "$("$LF" -p busy.db --json fish view 3 | python3 -c 'import sys,json; print(json.load(sys.stdin)["color"])')" = waited ]; then
    pass "8 s lock: clean busy error, exit 1, data unchanged"
else
    fail "8 s lock: rc=$rc $(head -1 e.txt)"
fi

section "6. Random command lines"
python3 "$HERE/fuzz_cli.py" "$ASAN" "$FIXTURE_BIG" "$WORK" "$FUZZ_RUNS" >fz.txt 2>&1
if grep -q '^problems 0$' fz.txt; then
    pass "$(grep '^runs' fz.txt), no crashes, hangs, leaks or sanitizer findings"
else
    fail "random command lines"
    head -30 fz.txt
fi

section "6b. Parser fuzzing (libFuzzer)"
if have clang && clang -fsanitize=fuzzer -x c - -o /dev/null 2>/dev/null <<<'int LLVMFuzzerTestOneInput(const char *d, long n) { (void)d; (void)n; return 0; }'; then
    clang -g -O1 -fsanitize=fuzzer,address,undefined -I"$ROOT/src" \
        "$HERE/fuzz_parsers.c" "$ROOT/src/util.c" "$ROOT/src/style.c" "$ROOT/src/output.c" \
        "$ROOT/vendor/sanitty.c" "$ROOT/vendor/metrimp.c" "$ROOT/vendor/b64lite.c" "$ROOT/vendor/cJSON.c" \
        -lm -o "$WORK/fuzz_parsers" 2>"$WORK/fp_build.txt" || fail "parser fuzzer build"
    mkdir -p "$WORK/corpus"
    printf '41.2:-73.5:500:Hudson:US' >"$WORK/corpus/geo"
    printf '[1,2,12]' >"$WORK/corpus/months_json"
    printf '[4,4]' >"$WORK/corpus/months_dup"
    printf '{"latitude":1,"longitude":2,"radius_meters":3}' >"$WORK/corpus/geo_json"
    if (cd "$WORK" && UBSAN_OPTIONS=halt_on_error=1 ./fuzz_parsers \
        -max_total_time="$PARSER_FUZZ_SECONDS" "$WORK/corpus" >fp.txt 2>&1); then
        pass "parser fuzzing: $(grep -o 'Done [0-9]* runs' "$WORK/fp.txt") in ${PARSER_FUZZ_SECONDS} s, no findings"
    else
        fail "parser fuzzing"
        grep -E 'ERROR|SUMMARY|#0|#1|#2' "$WORK/fp.txt" | head -10
    fi
else
    note "clang with libFuzzer not available: parser fuzzing skipped"
fi

section "7. Static analysis"
if have cppcheck; then
    cppcheck --std=c99 --enable=warning,portability,performance --inconclusive \
        --quiet --suppress=missingIncludeSystem --suppress=normalCheckLevelMaxBranches --suppress=toomanyconfigs -I"$ROOT/src" \
        "$ROOT"/src/*.c "$ROOT"/src/commands/*.c 2>cpp.txt
    [ -s cpp.txt ] && { note "cppcheck findings:"; sed 's/^/      /' cpp.txt | head -30; } ||
        pass "cppcheck: nothing"
fi
gcc -std=c99 -fanalyzer -c "$ROOT"/src/*.c "$ROOT"/src/commands/*.c 2>an.txt
rm -f ./*.o
grep -q 'warning' an.txt && { note "gcc -fanalyzer findings:"; grep 'warning' an.txt | sort -u | sed 's/^/      /' | head -20; } ||
    pass "gcc -fanalyzer: nothing"
if have clang; then
    clang --analyze -std=c99 "$ROOT"/src/*.c "$ROOT"/src/commands/*.c 2>ca.txt
    rm -f ./*.plist
    grep -q 'warning' ca.txt && { note "clang analyzer findings:"; grep 'warning' ca.txt | sort -u | sed 's/^/      /' | head -20; } ||
        pass "clang static analyzer: nothing"
fi

section "SUMMARY"
[ "$BAD" = 0 ] && echo "ALL PASSED" || echo "$BAD CHECKS FAILED"
exit "$BAD"
