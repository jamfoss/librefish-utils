#!/usr/bin/env bash
# demo_6_tables.sh - the shared tables: rods, lures, baits, families and
# genera are entries of their own, used by many fish. Change one once and
# every fish that uses it sees the change. Also shows bundles and the
# meanings of the word-list fields. Starts a new demo database.
set -euo pipefail
source "$(dirname "$0")/common.sh"

FISH='Micropterus salmoides'

step "1. A fish names its rods, lures and baits"
fresh_db
run --units both fish view "$FISH"
note "the names point to entries of their own tables"
run rod list
run lure list

step "2. One entry, used by many fish"
run --units both rod view '7 ft medium spinning'
note "change it once: every fish that uses it sees the change"
json='{"name": "7 ft medium spinning rod", "description": "Light lures, drop shot and live bait."}'
show_json "$json"
printf '%s' "$json" | run rod modify '7 ft medium spinning' --from -
lf fish view "$FISH" | grep Rods

step "3. A new name in a fish creates a bare entry"
json='{"rods": ["7 ft medium-heavy baitcasting", "10 ft surf spinning"]}'
show_json "$json"
printf '%s' "$json" | run fish modify "$FISH" --from -
run rod view '10 ft surf spinning'
note "fill it in later; the fish already links to it"
json='{"reel_type": "spinning", "technique": "surf casting", "rod_length_min": 305,
  "rod_length_max": 305, "line_type": "braid", "line_test_min": 9, "line_test_max": 13.6}'
show_json "$json"
printf '%s' "$json" | run rod modify '10 ft surf spinning' --from -
run --units imperial rod view '10 ft surf spinning'

step "4. Entries have images too"
json=$(jq -n --arg t "$IMAGES/bluegill_thumb.webp" --arg p "$IMAGES/bluegill.png" \
    '{thumbnail: $t, photos: [{file: $p, caption: "a favorite target"}]}')
show_json "$json"
printf '%s' "$json" | run lure modify spinnerbait --from -
run lure view spinnerbait

step "5. What the words mean"
run -H reel_type
run -H diet
note "a word that is not on the list is refused, with the list"
printf '%s' '{"reel_type": "spinny"}' | run_fails rod modify '10 ft surf spinning' --from -

step "6. Bundles: a fish with its gear, or the whole database"
note "a plain export only names the rods; --with-links brings them along"
lf fish export "$FISH" --with-links --no-images | jq -c '{fish: [.fish[].scientific_name], rods: [.rods[].name], lures: (.lures | length)}'
OUT="$HERE/demo_out"
mkdir -p "$OUT"
note "with the images: a --no-images file names images it cannot restore"
run export -o "$OUT/everything.json"
SECOND="$OUT/second.db"
rm -f "$SECOND"
"$LIBREFISH" -p "$SECOND" init >/dev/null
printf '\n%s$ librefish -p second.db import everything.json%s\n' "$BOLD" "$RESET"
"$LIBREFISH" -p "$SECOND" import "$OUT/everything.json"
note "importing it again: the same data is skipped (different data would ask first)"
"$LIBREFISH" -p "$SECOND" import "$OUT/everything.json" 2>&1 | tail -2

step "7. Each table imports its own exports"
run rod export '10 ft surf spinning' -o "$OUT/surf_rod.json"
note "the same data again: skipped"
run rod import "$OUT/surf_rod.json"
note "a list of entries in one file works too"
printf '%s' '[{"name": "inline spinner", "lure_type": "spinner"}, {"name": "drop shot rig", "lure_type": "soft_plastic"}]' >"$OUT/two_lures.json"
run lure import "$OUT/two_lures.json" --check
run lure import "$OUT/two_lures.json"

step "8. The whole database at once"
note "'list' and 'search' with no table go over every table"
run search '*spin*'
note "filters: every --where must match"
run fish list --where water_type=freshwater --where diet=piscivore
run fish list --where 'fight>=7' --where rod='8 ft medium-heavy spinning, wire leader'
note "look-alike fish, linked both ways"
printf '%s' '{"similar_species": ["Morone saxatilis"]}' | run fish modify "$FISH" --from -
lf fish view 'Morone saxatilis' | grep Similar
note "check: damage, and what is worth filling in"
run check
note "every table has a help page"
run rod -h

printf '\nThe files are in %s; delete it when done.\n' "$OUT"
