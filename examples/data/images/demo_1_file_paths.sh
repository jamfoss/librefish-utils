#!/usr/bin/env bash
# demo_1_file_paths.sh - the easy way: give images as file paths.
# Starts a new demo database with the example fish, then adds a thumbnail
# and a primary photo to two of them, and shows how they display.
set -euo pipefail
source "$(dirname "$0")/common.sh"

step "1. A new demo database"
fresh_db
run fish list --fields=id,common_name,scientific_name

step "2. A thumbnail and a primary photo from files"
note "a string is a file path; librefish reads the file, takes the type"
note "from the extension (.png .jpg .jpeg .webp) and checks the bytes match"
json=$(jq -n --arg t "$IMAGES/largemouth_bass.jpg" --arg p "$IMAGES/trout_drawing.png" \
    '{thumbnail: $t, primary_photo: $p}')
show_json "$json"
printf '%s' "$json" | run fish modify 'Micropterus salmoides' --from -

note "the object form names the file and can rename it as it is stored"
json=$(jq -n --arg t "$IMAGES/brook_trout.webp" \
    '{thumbnail: {file: $t, filename: "brook_trout_in_net.webp"}}')
show_json "$json"
printf '%s' "$json" | run fish modify 'Salvelinus fontinalis' --from -

step "3. How images display"
note "text mode shows the file name and type; never the image data"
run fish view 'Micropterus salmoides'

note "in a table, an image column shows its file name"
run fish list --fields=common_name,thumbnail,primary_photo

note "--json too: a list never carries image data"
run --json fish list --fields=common_name,thumbnail

printf '\nNext: ./demo_2_base64.sh\n'
