#!/usr/bin/env bash
# run_smoke.sh - golden-output smoke test for the librefish CLI.
#
# Usage: tests/smoke/run_smoke.sh record   save current behavior as the baseline
#        tests/smoke/run_smoke.sh check    compare against the baseline (default)
#
# Every case runs the CLI on a copy of the test database (built from tests/data/
# by tests/make_fixture.sh at the start of the run) and saves its exit code, stdout and
# stderr. During a refactor, "check" must keep passing: same input, same output.
# When a change in output is intended, review the diff, then "record" again.
#
# Set LF_BIN to test an already-built binary instead of building one. ASAN_OPTIONS
# and UBSAN_OPTIONS pass through, for a binary built with sanitizers.
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GOLDEN="$HERE/golden"
# The test database, built below from the frozen tests/data/, so the
# baseline never depends on the fish.db you work with. Never modify it:
# every case runs on a copy.
MODE="${1:-check}"
WORK="$(mktemp -d -t librefish-smoke.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

case "$MODE" in
record | check) ;;
*)
    echo "usage: $0 [record|check]" >&2
    exit 2
    ;;
esac

if [ -n "${LF_BIN:-}" ]; then
    BIN="$LF_BIN"
else
    BIN="$WORK/librefish"
    echo "building..."
    (cd "$ROOT" && gcc -c -O0 -w vendor/sqlite3.c -o "$WORK/sqlite3.o" &&
        gcc -g -O0 -w src/*.c $(ls src/commands/*.c 2>/dev/null) vendor/argparse.c vendor/cJSON.c vendor/b64lite.c \
            vendor/sanitty.c vendor/metrimp.c "$WORK/sqlite3.o" -ldl -lpthread -lm -o "$BIN") ||
        {
            echo "build failed" >&2
            exit 2
        }
fi

FIXTURE="$WORK/fixture.db"
"$ROOT/tests/make_fixture.sh" "$BIN" "$FIXTURE" || {
    echo "could not build the test database" >&2
    exit 2
}

mkdir -p "$WORK/out" "$WORK/tmp"
[ "$MODE" = record ] && rm -rf "$GOLDEN" && mkdir -p "$GOLDEN"
FAILED=0
COUNT=0

# run_case NAME DB_MODE [VAR=value ...] -- ARGS...
#   DB_MODE "shared" reuses one read-only copy; "fresh" gets its own copy, for
#   commands that change the database. Lines from files named in CAT_FILES are
#   appended to the output, so commands that write files are checked too.
#   STDIN_TEXT is typed into the program, for answering prompts. AFTER is a
#   second command run on the same database afterward, to check a write.
run_case() {
    local name="$1" db_mode="$2"
    shift 2
    local envs=()
    while [ "$1" != "--" ]; do
        envs+=("$1")
        shift
    done
    shift

    local dir="$WORK/run/$name"
    mkdir -p "$dir"
    local db="$WORK/shared.db"
    if [ "$db_mode" = fresh ]; then
        db="$dir/fish.db"
        cp "$FIXTURE" "$db"
    fi

    local result="$WORK/out/$name.txt"
    (
        cd "$dir" || exit 2
        env -i PATH="$PATH" HOME="$WORK" TMPDIR="$WORK/tmp" TERM=xterm \
            LC_ALL=en_US.UTF-8 LIBREFISH_DB_PATH="$db" EDITOR=true \
            ${ASAN_OPTIONS:+ASAN_OPTIONS="$ASAN_OPTIONS"} \
            ${UBSAN_OPTIONS:+UBSAN_OPTIONS="$UBSAN_OPTIONS"} \
            "${envs[@]}" "$BIN" "$@" <<<"${STDIN_TEXT:-}" >stdout.txt 2>stderr.txt
        echo "--- exit: $?"
        echo "--- stdout"
        cat stdout.txt
        echo "--- stderr"
        cat stderr.txt
        if [ -n "${AFTER:-}" ]; then
            # Read the database back, to prove a write really happened.
            # The case's extra variables (e.g. LC_ALL=C) apply here too.
            echo "--- after: $AFTER"
            # shellcheck disable=SC2086
            env -i PATH="$PATH" HOME="$WORK" TERM=xterm LC_ALL=en_US.UTF-8 \
                LIBREFISH_DB_PATH="$db" "${envs[@]}" "$BIN" $AFTER \
                </dev/null 2>&1
            echo "--- after exit: $?"
        fi
        for f in ${CAT_FILES:-}; do
            echo "--- file: $f"
            cat "$f" 2>&1
        done
    ) >"$result"

    # Paths, process IDs and timestamps differ on every run.
    sed -i -e "s#$WORK#<WORK>#g" -e "s#$ROOT#<ROOT>#g" -e 's#librefish_edit_[0-9]*#librefish_edit_<PID>#g' \
        -e 's#librefish_template_[0-9]*#librefish_template_<PID>#g' \
        -e 's#[0-9]\{4\}-[0-9][0-9]-[0-9][0-9] [0-9][0-9]:[0-9][0-9]:[0-9][0-9]#<TIME>#g' \
        "$result"

    COUNT=$((COUNT + 1))
    if [ "$MODE" = record ]; then
        cp "$result" "$GOLDEN/$name.txt"
    elif ! diff -u "$GOLDEN/$name.txt" "$result" >"$WORK/diff.txt" 2>&1; then
        FAILED=$((FAILED + 1))
        echo "FAIL $name"
        head -40 "$WORK/diff.txt"
    fi
}

cp "$FIXTURE" "$WORK/shared.db"

# An "editor" that changes the file it is given, like a user saving an edit.
EDIT_SCRIPT="$WORK/edit.sh"
printf '#!/bin/sh\nsed -i -e "s/Plain Fish/Edited Fish/" -e "s/\"edible\"/\"inedible\"/" "$1"\n' >"$EDIT_SCRIPT"
chmod +x "$EDIT_SCRIPT"
BREAK_SCRIPT="$WORK/break.sh"
printf '#!/bin/sh\necho "{ not json" >"$1"\n' >"$BREAK_SCRIPT"
chmod +x "$BREAK_SCRIPT"
# An "editor" that saves the file named in FAKE_SRC (typing a whole fish).
COPY_SCRIPT="$WORK/copy.sh"
printf '#!/bin/sh\ncp "$FAKE_SRC" "$1"\n' >"$COPY_SCRIPT"
chmod +x "$COPY_SCRIPT"
# An "editor" that changes only whitespace: the text differs, the JSON not.
SPACE_SCRIPT="$WORK/space.sh"
printf '#!/bin/sh\nprintf "\\n" >>"$1"\n' >"$SPACE_SCRIPT"
chmod +x "$SPACE_SCRIPT"
# JSON input files for the cases (modify --from, import, add's editor).
IN="$WORK/in"
mkdir -p "$IN"
T="$ROOT/tests/data"

# ---- Global options ----
run_case help shared -- --help
run_case help_all shared -- -H all
run_case help_all_json shared -- --json -H all
run_case version shared -- --version
run_case no_command shared --
run_case unknown_command shared -- nope
run_case bad_path shared LIBREFISH_DB_PATH= -- list
run_case no_command shared LIBREFISH_DB_PATH= --
run_case help_no_db shared LIBREFISH_DB_PATH= -- fish search --help
run_case meta_help shared -- meta --help
run_case init_no_path shared LIBREFISH_DB_PATH= -- init
run_case meta_extra_arg shared -- meta extra
run_case path_flag shared -- --path "$WORK/shared.db" list
run_case color_forced shared -- --color list
run_case color_env shared FORCE_COLOR=3 -- list
run_case no_color shared FORCE_COLOR=3 -- --no-color list
run_case debug_flag shared -- --debug list

# ---- Reading ----
run_case list shared -- list
run_case list_json shared -- --json fish list
run_case list_fields shared -- fish list --fields=scientific_name,common_name
run_case list_skip_null_removed shared -- fish list --skip-null
run_case list_include_null shared -- -N fish list --fields=id,rarity
run_case list_include_null_env shared LIBREFISH_INCLUDE_NULL=1 -- fish list --fields=id,rarity
run_case list_include_null_env_off shared LIBREFISH_INCLUDE_NULL=0 -- fish list --fields=id,rarity
run_case list_bad_option shared -- fish list --nope
run_case search_exact shared -- fish search "Micropterus salmoides"
run_case search_glob shared -- fish search "*Bass*"
run_case search_json shared -- --json fish search "*fish*"
run_case search_limit shared -- fish search "Plain*" --limit=common_name
run_case search_no_glob shared -- fish search Bass --disable-globbing
run_case search_none shared -- fish search "zzz*"
run_case verbose_removed shared -- --verbose fish search "*Bass*"
run_case view_id shared -- fish view 3
run_case view_name shared -- fish view "Micropterus salmoides"
run_case view_skip_null_removed shared -- fish view 3 --skip-null
run_case view_include_null shared -- --include-null fish view 3
run_case view_include_null_json shared -- --json -N fish view 3
run_case view_json shared -- --json fish view 3
run_case view_missing shared -- fish view 999
run_case info shared -- fish info 1
run_case alias_ls shared -- ls
run_case alias_mod_help shared -- fish mod --help
run_case export_id shared -- fish export 3
run_case export_missing shared -- fish export 999
CAT_FILES=fish.json run_case export_file shared -- fish export 3 --output=fish.json
run_case meta shared -- meta
run_case meta_json shared -- --json meta
# ---- Display units: flag > LIBREFISH_UNITS > metric (JSON is never converted) ----
run_case units_flag_imperial shared -- --units=imperial fish view 3
run_case units_flag_both shared -- -u both fish view 3
run_case units_flag_upper shared -- --units=METRIC fish view 3
run_case units_flag_bad shared -- --units=furlongs fish view 3
run_case units_flag_empty shared -- --units= fish view 3
run_case units_env_imperial shared LIBREFISH_UNITS=imperial -- fish view 3
run_case units_env_empty shared LIBREFISH_UNITS= -- fish view 3
run_case units_env_bad shared LIBREFISH_UNITS=bogus -- fish view 3
run_case units_flag_beats_env shared LIBREFISH_UNITS=bogus -- --units=metric fish view 3
run_case units_json shared -- --units=imperial --json fish view 3
# Phase 1.5 piece I: all input is JSON. modify <id> --from <file> applies a
# file (a given field is set, null clears it, a missing one is untouched);
# from_case writes the JSON to a file and runs modify on it.
from_case() { # NAME FISH_ID JSON [VAR=value ...]
    local name="$1" id="$2" json="$3"
    shift 3
    printf '%s\n' "$json" >"$IN/$name.json"
    run_case "$name" fresh "$@" -- fish modify "$id" --from "$IN/$name.json"
}
# Phase 1.5 piece A: lengths are stored in cm and shown as cm and/or
# inches; hook_size and line_test left the fish table (they move to rods).
AFTER="-u both fish info 3" from_case length_both 3 \
    '{"common_length_min": 30, "common_length_max": 55.5, "record_length": 97.2}'
AFTER="-u imperial fish info 3" from_case length_imperial 3 '{"record_length": 97.2}'
AFTER="--json fish info 3" from_case length_json 3 '{"record_length": 97.2}'
from_case hook_size_removed 3 '{"hook_size": "2/0"}'
from_case line_test_removed 3 '{"line_test": 10}'
# Water temperature is stored in Celsius and shown as degrees C and/or F.
# Temperatures are points, so -40 is the same in both scales, 0 C is 32 F,
# and a below-zero value checks the offset math.
AFTER="fish info 3" from_case temp_metric 3 '{"water_temp_min": -2.5, "water_temp_max": 24}'
AFTER="-u imperial fish info 3" from_case temp_imperial 3 '{"water_temp_min": 0, "water_temp_max": 40}'
AFTER="-u both fish info 3" from_case temp_both 3 '{"water_temp_min": -5, "water_temp_max": 20}'
AFTER="--json fish info 3" from_case temp_json 3 '{"water_temp_min": -2.5, "water_temp_max": 24}'
# Without a UTF-8 locale, printty turns the degree sign into spaces.
AFTER="-u both fish info 3" from_case temp_c_locale 3 \
    '{"water_temp_min": -2.5, "water_temp_max": 24}' LC_ALL=C
from_case temp_not_number 3 '{"water_temp_min": "warm"}'
# A number given as a JSON string is accepted when it parses fully.
AFTER="--json fish view 3" from_case temp_number_string 3 '{"water_temp_min": "12.5"}'
# Phase 1.5 piece C fish fields. Fields with one main answer keep a
# fixed word list (CHECK ... IN); list-like fields are plain lowercase text
# (CHECK x = lower(trim(x))). SQLite enforces both, no C involved.
AFTER="--json fish view 1" from_case fields_new_ok 1 '{"activity": "nocturnal",
  "structure": "rocks, timber", "danger": "venomous", "fight": 10,
  "lifespan": 1000, "catching_techniques": "casting, jigging",
  "other_gear": "boat, net", "identification": "Two dorsal fins, red eyes"}'
from_case activity_bad_word 3 '{"activity": "dawn"}'
from_case structure_mixed_case 3 '{"structure": "Weeds"}'
from_case structure_leading_space 3 '{"structure": " weeds"}'
from_case techniques_upper 3 '{"catching_techniques": "Trolling"}'
from_case danger_bad_word 3 '{"danger": "poisonous"}'
from_case fight_too_high 3 '{"fight": 11}'
from_case lifespan_zero 3 '{"lifespan": 0}'
from_case feeding_type_renamed 3 '{"feeding_type": "carnivore"}'
from_case diet_bad_word 3 '{"diet": "carnivore"}'
from_case gear_renamed 3 '{"gear": "boat"}'
from_case depth_level_removed 3 '{"depth_level": "shallow"}'
AFTER="fish view 3" from_case fish_new_fields 3 '{"water_type": "marine", "migration": "anadromous",
  "depth_min": 0.5, "depth_max": 30, "hunting_strategy": "pursuit", "feeding_zone": "benthopelagic",
  "diet": "invertivore", "social_structure": "shoaling", "other_gear": "boat"}'
from_case depth_min_over_max 3 '{"depth_min": 30, "depth_max": 2}'
from_case depth_negative 3 '{"depth_min": -1}'
from_case time_of_day_renamed 3 '{"time_of_day": "diurnal"}'
from_case habitat_info_renamed 3 '{"habitat_info": "x"}'
# Search finds one word inside a plain-text list: with a glob, or with
# --disable-globbing (which wraps the word in % itself). A bare word is an
# exact match, so it finds nothing here.
run_case search_list_glob shared -- fish search --limit structure "*docks*"
run_case search_list_no_glob shared -- fish search --limit structure docks \
    --disable-globbing
run_case search_list_exact shared -- fish search --limit structure docks
# A freshly made database records schema version 1 (meta reads it back).
AFTER="--json meta" run_case init_schema_version fresh -- --force init
# active_months: JSON input is an array of month numbers 1-12; the
# database keeps a 12-bit mask (bit 0 = January) that users never see.
# Each case sets it with modify --from, then reads it back with info.
months_case() { # NAME JSON_VALUE
    AFTER="fish info 3" from_case "months_$1" 3 "{\"active_months\": $2}"
}
months_case one '[4]'
months_case list '[4, 5, 6, 9, 10]'
months_case ends '[1, 12]'
months_case all '[1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]'
months_case clear 'null'
# Rejected: error + hint, the stored value must stay unchanged.
months_case bad_zero '[0]'
months_case bad_13 '[13]'
months_case bad_negative '[-1]'
months_case bad_old_mask '4095'
months_case bad_word '["apr"]'
months_case bad_fraction '[4.5]'
months_case bad_mixed '[4, "banana"]'
months_case bad_empty '[]'
months_case bad_string '"4,5"'
months_case bad_nested '[4, [5]]'
# Each month may be listed once (2026-11-25), so more than 12 is a repeat.
months_case bad_dup '[4, 4, 5]'
months_case bad_too_many '[1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 1]'

# Editing: modify <id> opens the fish as JSON in $EDITOR. Saving it as it
# was is "no changes made", and so is a whitespace-only change (editors add
# a final newline or re-indent): the edit is compared as parsed JSON, not as
# text, so nothing is written and date_updated stays as it was.
AFTER="fish info 3" run_case months_edit_unchanged fresh -- fish modify 3
AFTER="fish info 3" run_case months_edit_same fresh EDITOR="$SPACE_SCRIPT" -- fish modify 3
# An edit that writes a bad value: error, the file is kept, value unchanged.
months_edit_case() { # NAME JSON_VALUE
    local script="$WORK/months_edit_$1.sh"
    printf '#!/bin/sh\nsed -i '"'"'s/"active_months":.*\\],/"active_months": %s,/'"'"' "$1"\n' \
        "$2" >"$script"
    chmod +x "$script"
    AFTER="fish info 3" run_case "months_edit_$1" fresh EDITOR="$script" -- fish modify 3
}
months_edit_case change '[6, 7, 8]'
months_edit_case bad_13 '[13]'
months_edit_case bad_zero '[0]'
months_edit_case bad_fraction '[4.5]'
months_edit_case bad_word '["apr"]'
months_edit_case bad_empty '[]'
months_edit_case bad_old_mask '4095'
months_edit_case bad_string '"4,5"'
months_edit_case bad_dup '[6, 6]'
# import: export fish 3, rename it, import the copy (full round trip).
LIBREFISH_DB_PATH="$WORK/shared.db" "$BIN" fish export 3 2>/dev/null |
    sed 's/Micropterus salmoides/Micropterus copia/' >"$WORK/months_copy.json"
AFTER="fish info 5" run_case months_import_copy fresh -- fish import "$WORK/months_copy.json"
months_import_case() { # NAME JSON_VALUE
    printf '{"common_name": "Import %s", "scientific_name": "Testus %s", "active_months": %s}\n' \
        "$1" "$1" "$2" >"$WORK/months_import_$1.json"
    AFTER="fish info 5" run_case "months_import_$1" fresh -- fish import "$WORK/months_import_$1.json"
}
months_import_case list '[4, 5, 6]'
months_import_case bad_13 '[13]'
months_import_case bad_fraction '[4.5]'
months_import_case bad_empty '[]'
months_import_case bad_old_mask '4095'
months_import_case bad_nested '[4, [5]]'
months_import_case bad_dup '[4, 4]'
run_case templates shared -- fish template
CAT_FILES=template.json run_case templates_file shared -- fish template --output=template.json

# ---- Writing (each on its own copy) ----
# add opens the template in $EDITOR; COPY_SCRIPT "types" the file named in
# FAKE_SRC (the fixture holds fish 1-4, so a new fish is 5).
printf '{"scientific_name": "Testus fishus", "common_name": "Test Fish"}\n' >"$IN/add_ok.json"
printf '{"scientific_name": "Testus mensis", "common_name": "Months Fish", "active_months": [6, 7, 8]}\n' >"$IN/add_months.json"
printf '{"scientific_name": "Testus malus", "common_name": "Bad Months", "active_months": [0]}\n' >"$IN/add_months_bad.json"
printf '{"nope": 1}\n' >"$IN/add_bad_field.json"
AFTER="fish list" run_case add_editor fresh EDITOR="$COPY_SCRIPT" FAKE_SRC="$IN/add_ok.json" -- fish add
AFTER="fish info 5" run_case months_add fresh EDITOR="$COPY_SCRIPT" FAKE_SRC="$IN/add_months.json" -- fish add
run_case months_add_bad fresh EDITOR="$COPY_SCRIPT" FAKE_SRC="$IN/add_months_bad.json" -- fish add
run_case add_bad_field fresh EDITOR="$COPY_SCRIPT" FAKE_SRC="$IN/add_bad_field.json" -- fish add
AFTER="fish list" run_case add_unchanged fresh -- fish add
run_case add_broken fresh EDITOR="$BREAK_SCRIPT" -- fish add
run_case add_extra_arg fresh -- fish add "$IN/add_ok.json"
run_case add_no_editor fresh EDITOR= -- fish add
run_case add_editor_missing fresh EDITOR="$WORK/no_such_editor" -- fish add
run_case modify_editor_missing fresh EDITOR="$WORK/no_such_editor" -- fish modify 1
AFTER="fish list" run_case add_editor_flag fresh FAKE_SRC="$IN/add_ok.json" --  \
    fish add --editor "$COPY_SCRIPT"
# --from-json was removed (2026-11-16): pin the "unknown option" error and
# check (via the list afterwards) that nothing was added.
AFTER="fish list" run_case add_json fresh -- fish add --from-json=largemouth_bass.json
AFTER="fish list" run_case import fresh -- fish import "$T/plain_fish.json"
run_case import_mystery fresh -- fish import "$T/mystery_fish.json"
run_case import_missing fresh -- fish import "$WORK/none.json"
run_case import_no_file fresh -- fish import
# Several files: imported in order, the first failure stops the command;
# the files before it stay imported, the ones after it are not tried.
printf '{"common_name": "Multi One", "scientific_name": "Multus unus"}\n' >"$IN/multi_1.json"
printf '{"common_name": "Multi Two", "scientific_name": "Multus duo"}\n' >"$IN/multi_2.json"
printf '{"common_name": "Multi Three", "scientific_name": "Multus tres"}\n' >"$IN/multi_3.json"
printf '{ not json\n' >"$IN/multi_bad.json"
AFTER="fish list" run_case import_multi fresh -- fish import "$IN/multi_1.json" \
    "$IN/multi_2.json" "$IN/multi_3.json"
AFTER="fish list" run_case import_multi_stop fresh -- fish import "$IN/multi_2.json" \
    "$IN/multi_bad.json" "$IN/multi_3.json"
AFTER="fish list" run_case import_multi_missing fresh -- fish import "$IN/multi_2.json" \
    "$WORK/none.json" "$IN/multi_3.json"
AFTER="fish list" run_case import_multi_same fresh -- fish import "$IN/multi_2.json" \
    "$IN/multi_2.json"
from_case modify_bad_type 3 '{"rarity": "common"}'
AFTER="--json fish view 3" from_case modify_field 3 '{"rarity": 5, "color": "green"}'
AFTER="--json fish view 3" from_case modify_clear 3 '{"habitat": null}'
# A given list replaces the old one, null clears it, a missing key keeps it.
AFTER="--json fish view 3" from_case modify_baits_replace 3 '{"baits": ["worm"]}'
AFTER="--json fish view 3" from_case modify_baits_clear 3 '{"baits": null, "lures": null}'
AFTER="--json fish view 3" from_case modify_family_new 3 '{"family": "Testidae"}'
from_case modify_empty_object 3 '{}'
from_case modify_not_object 3 '[1, 2]'
from_case modify_bad_json 3 '{ not json'
from_case modify_date_added 3 '{"date_added": "2020-01-01"}'
from_case modify_missing_fish 999 '{"color": "blue"}'
run_case modify_from_missing fresh -- fish modify 3 --from "$WORK/none.json"
run_case modify_from_and_editor fresh -- fish modify 3 --from "$WORK/none.json" --editor vi
run_case modify_no_id fresh -- fish modify
run_case modify_extra_arg fresh -- fish modify Micropterus salmoides
run_case modify_edit fresh -- fish modify 1
run_case delete_prompt fresh -- fish delete 1
AFTER="fish view 1" run_case delete_force fresh -- --force fish delete 1
run_case delete_missing fresh -- --force fish delete 999
run_case init_prompt fresh -- init
run_case init_help fresh -- init --help
run_case init_extra_arg fresh -- init extra
run_case delete_help shared -- fish delete --help
AFTER="fish list" run_case init_force fresh -- --force init

# ---- JSON mode: one JSON document on stdout, errors as {"error": {...}} ----
run_case json_not_found shared -- --json fish view 999
run_case json_no_command shared -- --json
run_case json_unknown_command shared -- --json nope
run_case json_bad_units shared -- --json --units=furlongs list
run_case json_bad_fields shared -- --json fish list --fields=nope
run_case json_missing_db shared LIBREFISH_DB_PATH="$WORK/none.db" -- --json list
run_case json_search_none shared -- --json fish search "zzz*"
run_case json_search_usage shared -- --json fish search
run_case json_version shared -- --json --version
run_case json_delete_needs_force fresh -- --json fish delete 1
AFTER="--json fish view 1" run_case json_delete_force fresh -- --json --force fish delete 1
AFTER="--json fish view 5" run_case json_add fresh EDITOR="$COPY_SCRIPT" \
    FAKE_SRC="$IN/add_ok.json" -- --json fish add
run_case json_add_unchanged fresh -- --json fish add
printf '{"color": "blue"}\n' >"$IN/json_modify.json"
AFTER="--json fish view 1" run_case json_modify fresh -- --json fish modify 1 --from "$IN/json_modify.json"
run_case json_modify_unchanged fresh -- --json fish modify 1
run_case json_modify_broken fresh EDITOR="$BREAK_SCRIPT" -- --json fish modify 1
run_case json_import_duplicate fresh -- --json --force fish import "$T/plain_fish.json"
run_case json_import_multi fresh -- --json fish import "$IN/multi_2.json" "$IN/multi_3.json"
run_case json_import_multi_stop fresh -- --json fish import "$IN/multi_2.json" \
    "$IN/multi_bad.json" "$IN/multi_3.json"
CAT_FILES=out.json run_case json_export_file shared -- --json fish export 3 --output=out.json
run_case json_export_unwritable shared -- --json fish export 3 --output=/nonexistent/x.json
run_case json_init_needs_force fresh -- --json init

# ---- Input checks (phase 1 fix round) ----
LONG=$(printf 'x%.0s' $(seq 1 200))
printf '{"common_name":"Test","scientific_name":"Speedus textus","speed_max":"fast"}\n' >"$WORK/str_for_num.json"
printf '{"common_name":"Test","scientific_name":"Speedus numerus","speed_max":"12.5"}\n' >"$WORK/str_num_ok.json"
printf '{"common_name":"Test","scientific_name":"Baitus emptius","baits":["worm",""]}\n' >"$WORK/bait_empty.json"
printf '{"common_name":"Test","scientific_name":"Baitus longus","baits":"%s"}\n' "$LONG" >"$WORK/bait_long.json"
printf '{"common_name":"Test","scientific_name":"Baitus duplus","baits":["a"],"baits":["b"]}\n' >"$WORK/bait_dup.json"
printf '{"common_name":"Test","scientific_name":"Baitus plenus","baits":[%s"x"]}\n' "$(printf '"b%d",' $(seq 1 64))" >"$WORK/bait_65.json"
# Geo areas grow with realloc() (16, 32, 64, ...): 40 areas take two
# reallocs; 100001 is one over LIBREFISH_INPUT_MAX_GEO.
geo_json() {
    awk -v n="$1" -v sci="$2" 'BEGIN {
        printf "{\"common_name\":\"Test\",\"scientific_name\":\"%s\",\"geo\":[", sci
        for (i = 0; i < n; i++)
            printf "%s{\"latitude\":%.4f,\"longitude\":-80,\"radius_meters\":1000,\"label\":\"P%d\"}",
                (i ? "," : ""), 30 + i / 10000, i
        print "]}"
    }'
}
geo_json 40 "Geous multus" >"$WORK/geo_40.json"
geo_json 100001 "Geous nimius" >"$WORK/geo_100001.json"
from_case input_dup_field 3 '{"color": "blue", "color": "red"}'
AFTER="--json fish view 3" from_case input_dup_baits 3 '{"baits": "worm", "baits": "minnow"}'
AFTER="--json fish view 3" from_case input_bait_list 3 '{"baits": ["worm", "minnow"], "lures": "jig"}'
from_case input_bait_long_modify 3 "{\"baits\": [\"worm\", \"$LONG\"]}"
from_case input_date_updated 3 '{"date_updated": "2020"}'
run_case input_json_str_for_num fresh -- fish import "$WORK/str_for_num.json"
AFTER="--json fish view 5" run_case input_json_str_num_ok fresh --  \
    fish import "$WORK/str_num_ok.json"
run_case input_json_bait_empty fresh -- fish import "$WORK/bait_empty.json"
run_case input_json_bait_long fresh -- fish import "$WORK/bait_long.json"
run_case input_json_bait_dup fresh -- fish import "$WORK/bait_dup.json"
run_case input_json_bait_65 fresh -- fish import "$WORK/bait_65.json"
AFTER="fish view 5" run_case input_json_geo_40 fresh -- fish import "$WORK/geo_40.json"
AFTER="fish view 5" run_case input_json_geo_over fresh -- fish import "$WORK/geo_100001.json"
from_case input_text_too_long 3 "{\"description\": \"$(printf 'd%.0s' $(seq 1 70000))\"}"
run_case export_full_disk shared -- fish export 3 --output=/dev/full

# ---- Answering prompts, and editing ----
STDIN_TEXT=y AFTER="fish view 1" run_case delete_confirm_yes fresh -- fish delete 1
STDIN_TEXT=n AFTER="fish view 1" run_case delete_confirm_no fresh -- fish delete 1
STDIN_TEXT=y run_case init_confirm_yes fresh -- init
AFTER="--json fish view 1" run_case modify_edit_change fresh \
    EDITOR="$EDIT_SCRIPT" -- fish modify 1
AFTER="--json fish view 1" run_case modify_edit_broken fresh EDITOR="$BREAK_SCRIPT" --  \
    fish modify 1
AFTER="--json fish view 1" run_case modify_editor_flag fresh -- fish modify 1 \
    --editor="$EDIT_SCRIPT"
run_case templates_edit shared -- fish template --edit

# ---- Images (piece D2): fish 4 in the fixture has a thumbnail (png), a
# primary photo (jpg) and photos 1 (webp) and 2 (png, captioned) ----
IMG="$HERE/images"
run_case img_view shared -- fish view 4
run_case img_view_json shared -- --json fish view 4
run_case img_view_json_data shared -- --json fish view 4 -I
# Text mode with -I: the thumbnail as a marked base64 block above the
# heading (tools/librefish-img.py turns it into a picture)
run_case img_view_text_block shared -- fish view 4 -I
run_case img_view_text_no_flag shared -- fish view 4
run_case img_export shared -- fish export 4
run_case img_export_no_images shared -- fish export 4 --no-images
run_case img_list_columns shared -- fish list --fields=id,thumbnail,primary_photo
run_case img_list_columns_null shared -- -N fish list --fields=id,thumbnail,primary_photo
run_case img_list_json shared -- --json fish list --fields=id,thumbnail,primary_photo
run_case img_search_columns shared -- fish search "poop*" --fields=id,thumbnail,primary_photo
run_case img_search_json shared -- --json fish search "poop*" --fields=id,thumbnail
run_case img_list_old_columns shared -- fish list --fields=id,thumbnail_blob
run_case img_search_limit_image shared -- fish search "x" --limit thumbnail
img_case() { # NAME FISH_ID JSON [VAR=value ...]: modify --from, then show the fish
    local name="$1" id="$2" json="$3"
    shift 3
    # run_case runs in its own directory, so image paths are written as
    # @IMG@/<file> and filled in here
    printf '%s\n' "${json//@IMG@/$IMG}" >"$IN/$name.json"
    AFTER="fish view $id" run_case "$name" fresh "$@" -- fish modify "$id" --from "$IN/$name.json"
}
img_case img_add_files 3 "{\"thumbnail\": \"@IMG@/fish.png\", \"primary_photo\": \"@IMG@/fish.jpg\", \"photos\": [\"@IMG@/fish.webp\", {\"file\": \"@IMG@/fish.png\", \"caption\": \"top\"}]}"
img_case img_file_object 3 "{\"thumbnail\": {\"file\": \"@IMG@/fish.png\", \"filename\": \"renamed.png\"}}"
img_case img_base64 3 '{"thumbnail": {"filename": "/some/dir/b64.png", "base64": "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGNgYGAAAAAEAAH2FzhVAAAAAElFTkSuQmCC"}}'
img_case img_base64_mime_warn 3 '{"thumbnail": {"filename": "x.jpg", "mime": "image/jpeg", "base64": "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGNgYGAAAAAEAAH2FzhVAAAAAElFTkSuQmCC"}}'
img_case img_base64_bad 3 '{"thumbnail": {"filename": "x.png", "base64": "!!!!"}}'
img_case img_base64_not_image 3 '{"thumbnail": {"filename": "x.png", "base64": "aGVsbG8gd29ybGQ="}}'
img_case img_base64_no_filename 3 '{"thumbnail": {"base64": "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGNgYGAAAAAEAAH2FzhVAAAAAElFTkSuQmCC"}}'
# Base64 split across lines (the base64 command wraps at 76 columns),
# with \r\n, tabs and spaces: whitespace is dropped before decoding. The
# export shows the stored base64 joined back into one line.
printf '%s\n' '{"thumbnail": {"filename": "wrapped.png", "base64": "iVBORw0KGgoAAAANSUhE\nUgAAAAEAAAABCAIAAACQ\r\nd1PeAAAADElEQVR4nGNg\tYGAAAAAEAAH2FzhV \n AAAAAElFTkSuQmCC\n"}}' >"$IN/img_base64_wrapped.json"
AFTER="fish export 3" run_case img_base64_wrapped fresh -- fish modify 3 --from "$IN/img_base64_wrapped.json"
img_case img_base64_whitespace_only 3 '{"thumbnail": {"filename": "x.png", "base64": " \n\t\r\n "}}'
img_case img_mime_unsupported 4 '{"thumbnail": {"mime": "image/gif"}}'
img_case img_both_file_base64 3 '{"thumbnail": {"file": "@IMG@/fish.png", "filename": "a.png", "base64": "AAAA"}}'
img_case img_unknown_member 3 '{"thumbnail": {"file": "@IMG@/fish.png", "size": 5}}'
img_case img_no_data_on_new 3 '{"thumbnail": {"filename": "a.png"}}'
img_case img_wrong_type 3 '{"thumbnail": 5}'
img_case img_fake_content 3 "{\"thumbnail\": \"@IMG@/fake.png\"}"
img_case img_gif 3 "{\"thumbnail\": \"@IMG@/fish.gif\"}"
img_case img_missing_file 3 '{"thumbnail": "nope.png"}'
img_case img_directory 3 "{\"thumbnail\": \"$IMG\"}"
img_case img_rename_kept 4 '{"thumbnail": {"filename": "../renamed.png"}, "primary_photo": {"mime": "image/png"}}'
img_case img_clear 4 '{"thumbnail": null, "primary_photo": null}'
img_case img_photos_reorder 4 '{"photos": [{"id": 2, "caption": "now first"}, {"id": 1}]}'
img_case img_photos_keep_add 4 '{"photos": [{"id": 1, "caption": "kept"}, "@IMG@/fish.jpg"]}'
img_case img_photos_caption_clear 4 '{"photos": [{"id": 1}, {"id": 2, "caption": null}]}'
img_case img_photos_empty 4 '{"photos": []}'
img_case img_photos_null 4 '{"photos": null}'
img_case img_photos_bad_id 4 '{"photos": [{"id": 99}]}'
img_case img_photos_dup_id 4 '{"photos": [{"id": 1}, {"id": 1}]}'
img_case img_photos_id_float 4 '{"photos": [{"id": 1.5}]}'
img_case img_photos_other_fish 3 '{"photos": [{"id": 1}]}'
img_case img_photos_eleven 4 "{\"photos\": [$(printf '\"@IMG@/fish.png\",%.0s' $(seq 1 10))\"@IMG@/fish.png\"]}"
img_case img_photos_not_list 4 '{"photos": "@IMG@/fish.png"}'
img_case img_photos_bad_entry 4 '{"photos": [5]}'
img_case img_photo_caption_type 4 '{"photos": [{"id": 1, "caption": 7}]}'
printf '{"common_name": "Pic", "scientific_name": "Picus fishus", "photos": [{"id": 2, "file": "%s/fish.png"}]}\n' "$IMG" >"$IN/img_import_new.json"
AFTER="--json fish view 5" run_case img_import_new fresh -- fish import "$IN/img_import_new.json"
STDIN_TEXT="{\"thumbnail\": \"$IMG/fish.webp\"}" AFTER="fish view 3" run_case img_from_stdin fresh -- fish modify 3 --from -
STDIN_TEXT='not json' run_case img_from_stdin_bad fresh -- fish modify 3 --from -
AFTER="fish view 4" run_case img_delete_cascade fresh -- --force fish delete 4

# ---- v1 overhaul: shared tables (rods, lures, baits, families, genera),
# the images table, owned geo areas, bundles and '--help-more'. The fixture
# has rod 1 '7 ft medium-heavy baitcasting' (linked to fish 3, with a
# thumbnail) and rod 2 'cane pole'; lure 1 'bighook', bait 1 'cornmeal',
# families 'Bass' and 'poopius', genus 'stinkus' ----
entity_case() { # NAME NOUN VERB [TARGET] JSON: '<noun> modify target --from file',
    # or for VERB add, '<noun> import file' (add itself only opens the editor)
    local name="$1" noun="$2" verb="$3"
    shift 3
    local target=()
    if [ $# -gt 1 ]; then
        target=("$1")
        shift
    fi
    printf '%s\n' "$1" >"$IN/$name.json"
    if [ "$verb" = add ]; then
        run_case "$name" fresh -- "$noun" import "$IN/$name.json"
    else
        run_case "$name" fresh -- "$noun" "$verb" "${target[@]}" --from "$IN/$name.json"
    fi
}
run_case rod_list shared -- rod list
run_case rod_list_plural shared -- rods list
run_case rod_list_json shared -- --json rod list
run_case rod_list_fields shared -- rod list --fields=id,name,line_type
run_case rod_list_bad_field shared -- rod list --fields=id,rod_power
run_case rod_view_id shared -- rod view 1
run_case rod_view_name shared -- rod view '7 ft medium-heavy baitcasting'
run_case rod_view_both shared -- -u both rod view 1
run_case rod_view_imperial shared -- -u imperial rod view 1
run_case rod_view_json shared -- --json rod view 1
run_case rod_view_null shared -- -N rod view 2
run_case rod_view_missing shared -- rod view 99
run_case rod_view_missing_name shared -- rod view 'no such rod'
run_case rod_view_extra shared -- rod view 1 2
run_case rod_view_none shared -- rod view
run_case rod_template shared -- rod template
run_case rod_export shared -- rod export 1 --no-images
run_case rod_no_verb shared -- rod
run_case rod_bad_verb shared -- rod frob
run_case lure_list shared -- lure list
run_case lure_view shared -- -u both lure view bighook
run_case bait_view shared -- bait view cornmeal
run_case family_list shared -- family list
run_case family_view shared -- families view Bass
run_case genus_view shared -- genus view stinkus
run_case genus_template shared -- genera template
AFTER="rod view 3" entity_case rod_add rod add '{"name": "5 ft 6 in ultralight spinning",
  "reel_type": "spinning", "rod_length_min": 168, "rod_length_max": 168, "lure_weight_min": 1,
  "lure_weight_max": 7, "line_type": "monofilament", "line_test_min": 0.9, "line_test_max": 2.7,
  "hook_type": "aberdeen", "hook_size_min": "10", "hook_size_max": "6"}'
AFTER="--json rod view 3" entity_case rod_add_fly rod add '{"name": "9 ft 5-weight fly rod",
  "reel_type": "fly", "line_type": "fly_line", "fly_line_weight_min": 5, "fly_line_weight_max": 5}'
AFTER="rod list" entity_case rod_add_bad_word rod add '{"name": "x rod", "reel_type": "spinny"}'
entity_case rod_add_hook_number rod add '{"name": "x rod", "hook_size_min": 6}'
entity_case rod_add_hook_bad rod add '{"name": "x rod", "hook_size_min": "0/7"}'
entity_case rod_add_min_max rod add '{"name": "x rod", "line_test_min": 9, "line_test_max": 2}'
entity_case rod_add_out_of_range rod add '{"name": "x rod", "rod_length_min": -5}'
entity_case rod_add_fly_weight rod add '{"name": "x rod", "fly_line_weight_min": 16}'
entity_case rod_add_fly_weight_real rod add '{"name": "x rod", "fly_line_weight_min": 5.5}'
entity_case rod_add_unknown rod add '{"name": "x rod", "rod_power": "heavy"}'
entity_case rod_add_digits rod add '{"name": "42"}'
entity_case rod_add_spaces rod add '{"name": " x rod"}'
entity_case rod_add_dup rod add '{"name": "cane pole"}'
entity_case rod_add_no_name rod add '{"reel_type": "fly"}'
entity_case rod_add_name_number rod add '{"name": 5}'
entity_case rod_add_text_number rod add '{"name": "x rod", "line_test_min": "9"}'
entity_case rod_add_technique_upper rod add '{"name": "x rod", "technique": "Trolling"}'
entity_case rod_add_not_object rod add '[1, 2]'
run_case rod_add_extra_arg shared -- rod add 1
AFTER="fish view 3" entity_case rod_rename rod modify 1 '{"name": "7 ft MH baitcaster"}'
AFTER="rod view 1" entity_case rod_clear_field rod modify 1 '{"description": null, "hook_type": null}'
AFTER="rod view 2" entity_case rod_image rod modify 2 "{\"thumbnail\": \"$IMG/fish.webp\",
  \"photos\": [\"$IMG/fish.png\", {\"file\": \"$IMG/fish.jpg\", \"caption\": \"on the bank\"}]}"
AFTER="rod view 1" entity_case rod_image_rename rod modify 1 '{"thumbnail": {"filename": "rod_side.png"}}'
entity_case rod_image_rename_missing rod modify 2 '{"thumbnail": {"filename": "x.png"}}'
AFTER="rod view 1" entity_case rod_image_clear rod modify 1 '{"thumbnail": null}'
entity_case rod_photo_bad_id rod modify 1 '{"photos": [{"id": 1}]}'
entity_case rod_modify_bad_word rod modify 1 '{"line_type": "rope"}'
entity_case rod_modify_dup_name rod modify 1 '{"name": "cane pole"}'
entity_case rod_modify_missing rod modify 99 '{"name": "x"}'
run_case rod_modify_unchanged fresh -- rod modify 1
run_case rod_modify_both_flags shared -- rod modify 1 --editor nano --from x.json
AFTER="fish view 3" run_case rod_delete fresh -- --force rod delete 1
STDIN_TEXT=y AFTER="rod list" run_case rod_delete_prompt fresh -- rod delete 2
run_case rod_delete_json_noforce fresh -- --json rod delete 1
AFTER="fish view 4" entity_case lure_modify lure modify bighook '{"lure_type": "spoon", "weight_min": 14,
  "running_depth_min": 1, "running_depth_max": 3, "description": "A big spoon."}'
entity_case lure_bad_type lure modify bighook '{"lure_type": "plug"}'
AFTER="bait view cornmeal" entity_case bait_modify bait modify cornmeal '{"bait_type": "prepared"}'
AFTER="fish view 3" entity_case family_modify family modify Bass '{"name": "Centrarchidae", "description": "Sunfishes and black basses."}'
entity_case family_no_images family modify Bass '{"thumbnail": "x.png"}'
AFTER="fish view 4" run_case family_delete fresh -- --force family delete poopius
# Fish link to rods by name: a new name creates a bare rod, a list replaces,
# null and [] remove every link
AFTER="rod list" from_case fish_rods_new 3 '{"rods": ["cane pole", "surf rod"]}'
AFTER="fish view 3" from_case fish_rods_string 3 '{"rods": "cane pole"}'
AFTER="fish view 3" from_case fish_rods_null 3 '{"rods": null}'
AFTER="fish view 3" from_case fish_rods_empty 3 '{"rods": []}'
from_case fish_rods_digits 3 '{"rods": ["12"]}'
from_case fish_rods_object 3 '{"rods": [{"name": "x"}]}'
AFTER="--json fish view 3" from_case fish_rods_twice 3 '{"rods": ["cane pole", "cane pole"]}'
# Geo areas belong to one fish: a list replaces, null clears, deleting the
# fish deletes them
AFTER="fish view 1" from_case geo_add 1 '{"geo": [{"latitude": 41.3, "longitude": -72.1,
  "radius_meters": 5000, "label": "Long Island Sound", "country": "US"}, {"latitude": 40, "longitude": -74, "radius_meters": 100}]}'
AFTER="--json fish view 1" from_case geo_null 1 '{"geo": null}'
from_case geo_bad 1 '{"geo": [{"latitude": 95, "longitude": 0, "radius_meters": 10}]}'
# The noun 'fish' runs the old commands
run_case fish_list shared -- fish list
run_case fish_view shared -- fish view 3
run_case fish_no_verb shared -- fish
run_case fish_bad_verb shared -- fish frob
# --help-more: tables, fields, or the words of one word-list field
run_case help_fields shared -- -H fields
run_case help_fields_diet shared -- -H diet
run_case help_fields_hook_size shared -- -H hook_size_min
run_case help_fields_json shared -- --json -H migration
run_case help_fields_unknown shared -- -H color
run_case help_no_topic shared -- -H
run_case help_bad_topic shared -- --help-more everything
run_case help_tables shared -- --help-more tables
run_case help_tables_json shared -- --json -H tables
run_case help_words_no_db shared LIBREFISH_DB_PATH="$WORK/no_such.db" -- -H diet
run_case help_tables_no_db shared LIBREFISH_DB_PATH="$WORK/no_such.db" -- -H tables
run_case help_command_removed shared -- help fields
# Bundles: export --all / --with-links, and import of a bundle
run_case export_all shared -- export --no-images
run_case export_with_links shared -- fish export 3 --with-links --no-images
run_case export_all_and_id shared -- export 3
run_case export_none shared -- fish export
AFTER="meta" run_case import_gear_bundle fresh -- import "$ROOT/examples/data/gear_bundle.json"
run_case import_bundle_twice fresh -- import "$ROOT/examples/data/gear_bundle.json" "$ROOT/examples/data/gear_bundle.json"
run_case import_bundle_twice_json fresh -- --json import "$ROOT/examples/data/gear_bundle.json" "$ROOT/examples/data/gear_bundle.json"
AFTER="rod view 1" run_case import_bundle_force fresh -- --force import "$ROOT/examples/data/gear_bundle.json"
STDIN_TEXT=n AFTER="rod view 1" run_case import_bundle_conflict_no fresh -- import "$ROOT/examples/data/gear_bundle.json"
STDIN_TEXT=y AFTER="rod view 1" run_case import_bundle_conflict_yes fresh -- import "$ROOT/examples/data/gear_bundle.json"
run_case import_bundle_conflict_json fresh -- --json import "$ROOT/examples/data/gear_bundle.json"
printf '%s\n' '{"lures": [], "bogus": []}' >"$IN/bundle_unknown.json"
run_case import_bundle_unknown_key fresh -- import "$IN/bundle_unknown.json"
printf '%s\n' '{"schema_version": 99, "fish": []}' >"$IN/bundle_newer.json"
run_case import_bundle_newer fresh -- import "$IN/bundle_newer.json"
printf '%s\n' '{"lures": [{"name": "ok lure"}], "fish": [{"common_name": "No Name"}]}' >"$IN/bundle_rollback.json"
AFTER="lure list" run_case import_bundle_rollback fresh -- import "$IN/bundle_rollback.json"
printf '%s\n' '{"rods": [{"reel_type": "fly"}]}' >"$IN/bundle_no_name.json"
run_case import_bundle_no_name fresh -- import "$IN/bundle_no_name.json"
printf '%s\n' '{"rods": {"name": "x"}}' >"$IN/bundle_not_list.json"
run_case import_bundle_not_list fresh -- import "$IN/bundle_not_list.json"
printf '%s\n' '{"fish": [{"common_name": "Plain Fish", "scientific_name": "Plainus minimus", "rarity": 9}]}' >"$IN/bundle_fish_exists.json"
AFTER="--json fish view 1" run_case import_bundle_fish_conflict fresh -- import "$IN/bundle_fish_exists.json"
AFTER="--json fish view 1" run_case import_bundle_fish_force fresh -- --force import "$IN/bundle_fish_exists.json"
# The name decides: the same data is skipped, other data is a conflict that
# is overwritten exactly (fields the file leaves out are cleared) only when
# confirmed; a file without images keeps the stored images. All or nothing.
AFTER="--json fish view 1" run_case import_same_unchanged fresh -- fish import "$T/plain_fish.json"
run_case import_same_unchanged_json fresh -- --json fish import "$T/plain_fish.json" "$T/plain_fish.json"
printf '%s\n' '{"common_name": "poopfish", "scientific_name": "poopius fishus", "rarity": 2}' >"$IN/fish4_no_images.json"
AFTER="fish view 4" run_case import_overwrite_keeps_images fresh -- --force fish import "$IN/fish4_no_images.json"
printf '%s\n' "{\"common_name\": \"poopfish\", \"scientific_name\": \"poopius fishus\", \"thumbnail\": \"$IMG/fish.webp\"}" >"$IN/fish4_new_thumb.json"
AFTER="fish view 4" run_case import_overwrite_replaces_images fresh -- --force fish import "$IN/fish4_new_thumb.json"
printf '%s\n' '{"common_name": "A", "scientific_name": "Aa aa"}' >"$IN/multi_ok.json"
printf '%s\n' '{"common_name": "B", "scientific_name": "Bb bb", "diet": "nope"}' >"$IN/multi_bad.json"
AFTER="fish list" run_case import_all_or_nothing fresh -- fish import "$IN/multi_ok.json" "$IN/multi_bad.json"
AFTER="fish list" run_case import_same_name_twice fresh -- --force fish import "$IN/multi_ok.json" "$IN/multi_ok.json"
printf '%s\n' '{"name": "bighook", "lure_type": "jig", "weight_min": 7, "weight_max": 14}' >"$IN/lure_same.json"
run_case lure_add_same fresh -- lure import "$IN/lure_same.json"
printf '%s\n' '{"name": "bighook", "lure_type": "spoon"}' >"$IN/lure_other.json"
run_case lure_add_conflict fresh -- lure import "$IN/lure_other.json"
AFTER="lure view bighook" run_case lure_add_force fresh -- --force lure import "$IN/lure_other.json"
run_case lure_add_conflict_json fresh -- --json lure import "$IN/lure_other.json"
run_case import_entry_file fresh -- import "$IN/lure_other.json"
# --check: what an import would do, written nowhere
AFTER="rod list" run_case import_check fresh -- import "$ROOT/examples/data/gear_bundle.json" --check
AFTER="fish list" run_case fish_import_check fresh -- fish import "$T/plain_fish.json" "$IN/fish4_no_images.json" --check
run_case import_check_json fresh -- --json import "$ROOT/examples/data/gear_bundle.json" --check
AFTER="fish list" run_case import_check_force fresh -- --force fish import "$IN/multi_ok.json" --check
run_case import_check_bad fresh -- fish import "$IN/multi_bad.json" --check
run_case import_check_many_fields fresh -- fish import "$ROOT/examples/data/fish/largemouth_bass_full.json" --check
# export --no-images leaves the image fields out (and warns); an output
# file that exists is replaced only when confirmed
run_case export_no_images_fields shared -- fish export 4 --no-images
run_case rod_export_no_images_fields shared -- rod export 1 --no-images
printf 'old\n' >"$IN/exists.json"
CAT_FILES="$IN/exists.json" run_case export_file_exists fresh -- fish export 3 -o "$IN/exists.json"
cp "$IN/exists.json" "$IN/exists2.json"
CAT_FILES="$IN/exists2.json" STDIN_TEXT=y run_case export_file_exists_yes fresh -- fish export 1 -o "$IN/exists2.json"
cp "$IN/exists.json" "$IN/exists3.json"
run_case export_file_exists_json fresh -- --json fish export 1 -o "$IN/exists3.json"
cp "$IN/exists.json" "$IN/exists4.json"
CAT_FILES="$IN/exists4.json" run_case export_file_exists_force fresh -- --force rod export 2 -o "$IN/exists4.json"

# ---- Table first: every table has its commands and a help page; the top
# level holds only what works on the whole database ----
run_case fish_help shared -- fish -h
run_case fish_help_long shared -- fish --help
run_case fish_help_word shared -- fish help
run_case rod_help shared -- rod -h
run_case lures_help shared -- lures --help
run_case family_no_command shared -- family
run_case json_rod_no_command shared -- --json rod
run_case json_rod_help shared -- --json rod help
run_case json_fish_help shared -- --json fish -h
run_case top_view_removed shared -- view 3
run_case top_add_removed shared -- add
run_case top_template_removed shared -- template
run_case fish_template shared -- fish template
run_case fish_bad_verb_hint shared -- fish frob
run_case list_all shared -- list
run_case list_all_json shared -- --json list
run_case list_all_extra shared -- list rods
AFTER="list" run_case list_all_empty fresh -- --force init
run_case search_all shared -- search "*b*"
run_case search_all_no_glob shared -- search -G BASS
run_case search_all_json shared -- --json search "*pole*"
run_case search_all_none shared -- search "zzz*"
run_case search_all_none_json shared -- --json search "zzz*"
run_case search_all_no_pattern shared -- search
run_case search_all_two shared -- search a b
LIBREFISH_DISABLE_GLOB=1 run_case search_all_env shared -- search hook
# Each table imports its own exports; 'librefish import' takes bundles
run_case export_whole shared -- export --no-images
run_case export_whole_extra shared -- export 3
run_case fish_export_all_removed shared -- fish export --all
printf '%s\n' '[{"name": "jig one", "lure_type": "jig"}, {"name": "spoon one", "lure_type": "spoon"}]' >"$IN/lures_list.json"
AFTER="lure list" run_case lure_import_list fresh -- lure import "$IN/lures_list.json"
run_case lure_import_list_json fresh -- --json lure import "$IN/lures_list.json"
run_case lure_import_check fresh -- lure import "$IN/lures_list.json" --check
printf '%s\n' '{"name": "bighook", "lure_type": "jig", "weight_min": 7, "weight_max": 14}' >"$IN/bighook.json"
run_case lure_import_same fresh -- lure import "$IN/bighook.json"
run_case lure_import_bundle fresh -- lure import "$ROOT/examples/data/gear_bundle.json"
run_case lure_import_none fresh -- lure import
printf '%s\n' '[]' >"$IN/empty_list.json"
run_case lure_import_empty_list fresh -- lure import "$IN/empty_list.json"
run_case import_plain_fish fresh -- import "$T/plain_fish.json"
run_case import_plain_rod fresh -- import "$IN/bighook.json"
run_case rod_add_from_removed shared -- rod add --from x.json

# ---- v1 close-out: the schema version check, read-only reads, check,
# fish list --where, similar species ----
# Special database files, made with python3's sqlite3: a newer and an older
# table layout, a SQLite file that is not LibreFish's, a broken link
SPECIAL="$WORK/special"
mkdir -p "$SPECIAL"
for v in 2 0; do cp "$FIXTURE" "$SPECIAL/v$v.db"; done
python3 - "$SPECIAL" <<'PY'
import sqlite3, sys
d = sys.argv[1]
for v in (2, 0):
    c = sqlite3.connect(f"{d}/v{v}.db"); c.execute("UPDATE db_info SET schema_version = ?", (v,)); c.commit()
c = sqlite3.connect(f"{d}/other.db"); c.execute("CREATE TABLE notes (a)"); c.commit()
PY
cp "$FIXTURE" "$SPECIAL/broken.db"
python3 -c "import sqlite3; c = sqlite3.connect('$SPECIAL/broken.db'); c.execute('PRAGMA foreign_keys = OFF'); c.execute('INSERT INTO fish_lures VALUES (3, 99)'); c.commit()"
printf 'not a database\n' >"$SPECIAL/text.db"
cp "$FIXTURE" "$SPECIAL/readonly.db"
chmod 444 "$SPECIAL/readonly.db"
run_case schema_newer shared LIBREFISH_DB_PATH="$SPECIAL/v2.db" -- list
run_case schema_zero shared LIBREFISH_DB_PATH="$SPECIAL/v0.db" -- fish view 3
run_case schema_newer_json shared LIBREFISH_DB_PATH="$SPECIAL/v2.db" -- --json rod list
run_case schema_other_sqlite shared LIBREFISH_DB_PATH="$SPECIAL/other.db" -- list
run_case schema_text_file shared LIBREFISH_DB_PATH="$SPECIAL/text.db" -- meta
run_case schema_newer_meta shared LIBREFISH_DB_PATH="$SPECIAL/v2.db" -- meta
run_case readonly_list shared LIBREFISH_DB_PATH="$SPECIAL/readonly.db" -- fish list
run_case readonly_view shared LIBREFISH_DB_PATH="$SPECIAL/readonly.db" -- rod view 1
run_case readonly_check shared LIBREFISH_DB_PATH="$SPECIAL/readonly.db" -- check
printf '%s\n' '{"rarity": 1}' >"$IN/readonly_modify.json"
run_case readonly_modify shared LIBREFISH_DB_PATH="$SPECIAL/readonly.db" -- fish modify 3 --from "$IN/readonly_modify.json"
run_case readonly_rod_delete shared LIBREFISH_DB_PATH="$SPECIAL/readonly.db" -- --force rod delete 2
run_case check shared -- check
run_case check_json shared -- --json check
run_case check_extra shared -- check now
run_case check_broken shared LIBREFISH_DB_PATH="$SPECIAL/broken.db" -- check
run_case check_broken_json shared LIBREFISH_DB_PATH="$SPECIAL/broken.db" -- --json check
AFTER="check" run_case check_after_fill fresh -- --force init
# fish list --where: every filter must match
run_case where_word shared -- fish list --where water_type=freshwater
run_case where_two shared -- fish list --where water_type=freshwater --where catchability=6
run_case where_number_op shared -- fish list --where "rarity>=5" --fields=id,common_name,rarity
run_case where_number_ne shared -- fish list --where "rarity!=3" --fields=id,rarity
run_case where_yes shared -- fish list --where caught_from_land=yes
run_case where_contains shared -- fish list --where structure=DOCK
run_case where_not_contains shared -- fish list --where structure!=docks --fields=id,structure
run_case where_month shared -- fish list --where active_months=7
run_case where_month_not shared -- fish list --where active_months!=7
run_case where_lure shared -- fish list --where lure=bighook
run_case where_rod shared -- fish list --where "rod=7 ft medium-heavy baitcasting"
run_case where_family shared -- fish list --where family=Bass
run_case where_family_not shared -- fish list --where family!=Bass
run_case where_none shared -- fish list --where water_type=marine
run_case where_json shared -- --json fish list --where family=poopius --fields=id,common_name
run_case where_bad_word shared -- fish list --where diet=carnivore
run_case where_bad_field shared -- fish list --where nope=1
run_case where_bad_op_word shared -- fish list --where "diet>piscivore"
run_case where_bad_op_text shared -- fish list --where "structure<docks"
run_case where_bad_op_link shared -- fish list --where "lure>x"
run_case where_not_number shared -- fish list --where rarity=many
run_case where_month_bad shared -- fish list --where active_months=13
run_case where_no_value shared -- fish list --where rarity=
run_case where_no_op shared -- fish list --where rarity
run_case where_empty_field shared -- fish list --where =3
run_case where_family_id shared -- fish list --where family_id=1
run_case where_too_many shared -- fish list -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1 -w rarity=1
run_case where_injection shared -- fish list --where "common_name' OR 1=1--=x"
run_case where_injection_value shared -- fish list --where "structure=x' OR '1'='1"
run_case list_extra_arg shared -- fish list extra
# Similar species: by scientific name, replaced by a list. One direction
# only (2026-12-29): a link shows on the fish that named the other, never
# on the named fish (export/modify would otherwise copy it back as its own).
AFTER="fish view 3" from_case similar_add 3 '{"similar_species": ["poopius fishus"]}'
AFTER="--json fish view 3" from_case similar_string 3 '{"similar_species": "poopius fishus"}'
AFTER="fish view 1" from_case similar_two 1 '{"similar_species": ["Micropterus salmoides", "Mysterius incompletus"]}'
AFTER="fish view 4" from_case similar_reverse_hidden 3 '{"similar_species": ["poopius fishus"]}'
AFTER="fish view 4" from_case similar_clear 3 '{"similar_species": null}'
from_case similar_missing 3 '{"similar_species": ["Nopeus nopeus"]}'
from_case similar_self 3 '{"similar_species": ["Micropterus salmoides"]}'
from_case similar_number 3 '{"similar_species": [5]}'
from_case similar_object 3 '{"similar_species": {"name": "x"}}'
from_case similar_digits 3 '{"similar_species": ["42"]}'
printf '%s\n' '{"common_name": "Smallmouth Bass", "scientific_name": "Micropterus dolomieu", "similar_species": ["Micropterus salmoides"]}' >"$IN/smallmouth.json"
AFTER="fish view 5" run_case similar_import fresh -- fish import "$IN/smallmouth.json"
printf '%s\n' '{"fish": [{"common_name": "Smallmouth Bass", "scientific_name": "Micropterus dolomieu", "similar_species": ["Micropterus punctulatus", "Micropterus salmoides"]}, {"common_name": "Spotted Bass", "scientific_name": "Micropterus punctulatus"}]}' >"$IN/similar_bundle.json"
AFTER="fish view 5" run_case similar_bundle_later fresh -- import "$IN/similar_bundle.json"
printf '%s\n' '{"fish": [{"common_name": "Smallmouth Bass", "scientific_name": "Micropterus dolomieu", "similar_species": ["Nopeus nopeus"]}]}' >"$IN/similar_bundle_missing.json"
AFTER="fish view 5" run_case similar_bundle_missing fresh -- import "$IN/similar_bundle_missing.json"
# Hotfix 2026-12-17: a fish's links stay when a later fish of the same
# import writes its own, different list (similar_clear used to delete both
# directions). A names B, B names only C: A must still show B, and B
# shows only C (one direction since 2026-12-29).
printf '%s\n' '{"fish": [{"common_name": "Keep A", "scientific_name": "Keepa alpha", "similar_species": ["Keepa beta"]}, {"common_name": "Keep B", "scientific_name": "Keepa beta", "similar_species": ["Keepa gamma"]}, {"common_name": "Keep C", "scientific_name": "Keepa gamma"}]}' >"$IN/similar_keep.json"
AFTER="fish view 5" run_case similar_keep_declared fresh -- import "$IN/similar_keep.json"
AFTER="fish view 6" run_case similar_keep_reverse fresh -- import "$IN/similar_keep.json"
run_case similar_fish_template shared -- fish template

echo "$COUNT cases, mode: $MODE"
if [ "$MODE" = check ]; then
    [ "$FAILED" = 0 ] && echo "ALL MATCH" || echo "$FAILED CASES DIFFER"
fi
exit "$FAILED"
