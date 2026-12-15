#!/bin/sh
# run_yaml.sh - checks tools/librefish-yaml: the template, YAML <-> JSON
# round trips (values YAML 1.1 tools would change must stay as written),
# check (good files pass; bad values, anchors, tags and broken YAML are
# refused) and build (a staging database from a data folder).
#
# Usage: tests/tools/run_yaml.sh [librefish binary]   (default ./librefish)
# Needs: yq (mikefarah); skipped without it.
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
BIN=${1:-$ROOT/librefish}
TOOL="$ROOT/tools/librefish-yaml"
BAD=0
pass() { printf 'PASS  %s\n' "$1"; }
fail() { printf 'FAIL  %s\n' "$1"; BAD=$((BAD + 1)); }

command -v yq >/dev/null 2>&1 && yq --version 2>/dev/null | grep -q mikefarah ||
    { echo "SKIP: mikefarah's yq is not installed"; exit 0; }
[ -x "$BIN" ] || { echo "no librefish binary at $BIN"; exit 2; }
LIBREFISH_BIN=$(CDPATH= cd -- "$(dirname -- "$BIN")" && pwd)/$(basename -- "$BIN")
export LIBREFISH_BIN

WORK=$(mktemp -d "${TMPDIR:-/tmp}/librefish-yamltest.XXXXXX") || exit 2
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 2
mkdir -p data/fish/centrarchidae data/rods data/families bad/data/fish/x

# 1. The template: every field, all empty, and it parses
if "$TOOL" template fish >tpl.yaml &&
    [ "$("$TOOL" to-json tpl.yaml | yq -p=json -o=yaml '[.[] | select(. != null)] | length')" = 0 ] &&
    grep -q '^water_type:  # one of: marine, freshwater, brackish' tpl.yaml; then
    pass "template fish: every field empty, word lists in comments"
else fail "template fish"; fi

# 2. Round trip: values YAML 1.1 would change stay as written
cat >traps.yaml <<'YAML'
country: NO
answer: yes
time: 1:30
hook: "6"
quote: "it's 20 °C — “warm”"
months: [4, 5, 6]
YAML
"$TOOL" to-json traps.yaml >traps.json && "$TOOL" to-yaml traps.json >back.yaml &&
    "$TOOL" to-json back.yaml >back.json
if cmp -s traps.json back.json &&
    [ "$(yq -p=json -o=tsv '[.country, .answer, .time, .hook]' traps.json)" = "$(printf 'NO\tyes\t1:30\t6')" ] &&
    [ "$(yq -p=json -o=yaml '.hook | type' traps.json)" = '!!str' ]; then
    pass "round trip: NO, yes, 1:30 and \"6\" stay text, identical both ways"
else fail "round trip"; fi

# 3. check: good files pass
cat >data/families/centrarchidae.yaml <<'YAML'
name: Centrarchidae
YAML
cat >data/rods/spin.yaml <<'YAML'
name: 7 ft medium spinning
reel_type: spinning
YAML
cat >data/fish/centrarchidae/testus_fishus.yaml <<'YAML'
scientific_name: Testus fishus
common_name: Test fish
water_type: freshwater
water_temp_min: 10
water_temp_max: 30
active_months: [4, 5, 6]
family: Centrarchidae
rods: [7 ft medium spinning]
geo:
  - {latitude: 26.9, longitude: -80.8, radius_meters: 50000, label: "Lake Okeechobee, FL", country: US}
YAML
if "$TOOL" check data/families/centrarchidae.yaml data/rods/spin.yaml \
    data/fish/centrarchidae/testus_fishus.yaml >out.txt 2>&1; then
    pass "check: good files pass"
else fail "check good files: $(cat out.txt)"; fi

# 4. check: every kind of bad file is refused, with the reason
printf 'scientific_name: Hotus fishus\ncommon_name: H\nwater_temp_max: 99\n' >bad/data/fish/x/range.yaml
printf 'scientific_name: Wordus fishus\ncommon_name: W\nwater_type: salty\n' >bad/data/fish/x/word.yaml
printf 'scientific_name: &n Aliasus fishus\ncommon_name: *n\n' >bad/data/fish/x/alias.yaml
printf 'scientific_name: Tagus fishus\ncommon_name: !!str Tag\n' >bad/data/fish/x/tag.yaml
printf 'scientific_name: [unclosed\n' >bad/data/fish/x/broken.yaml
for case in range:invalid word:salty alias:anchors tag:tags broken:valid; do
    name=${case%%:*}
    expect=${case#*:}
    if "$TOOL" check "bad/data/fish/x/$name.yaml" >out.txt 2>&1; then
        fail "check $name: accepted"
    elif grep -q "$expect" out.txt; then
        pass "check $name: refused"
    else fail "check $name: $(cat out.txt)"; fi
done

# 5. build: a staging database from the folder, in the right order
if "$TOOL" build data staging.db >out.txt 2>&1 &&
    "$LIBREFISH_BIN" -p staging.db fish view 'Testus fishus' | grep -q 'Lake Okeechobee'; then
    pass "build: families, rods, then fish; the fish has its geo area"
else fail "build: $(cat out.txt)"; fi

# 6. build refuses to overwrite an existing database
if "$TOOL" build data staging.db >out.txt 2>&1; then
    fail "build overwrote an existing database"
else pass "build refuses an existing database"; fi

# 7. --help is not an error; a missing or unknown command is
"$TOOL" --help >help.txt 2>err.txt
HELP=$?
if [ "$HELP" = 0 ] && grep -q '^Usage:' help.txt && [ ! -s err.txt ]; then
    pass "--help: usage on standard output, exit 0"
else fail "--help: exit $HELP"; fi
"$TOOL" bogus >out.txt 2>err.txt
if [ "$?" = 2 ] && [ ! -s out.txt ] && grep -q '^Usage:' err.txt; then
    pass "unknown command: usage on standard error, exit 2"
else fail "unknown command"; fi

[ "$BAD" -eq 0 ] && echo "ALL PASSED" || echo "$BAD FAILED"
exit $((BAD > 0))
