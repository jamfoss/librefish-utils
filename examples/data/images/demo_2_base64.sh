#!/usr/bin/env bash
# demo_2_base64.sh - images as base64 data inside the JSON, built with
# base64 and jq. This is the form scripts and programs use, and the form
# export writes. Uses the demo database (made by demo_1 if missing).
set -euo pipefail
source "$(dirname "$0")/common.sh"
ensure_db

step "1. One line of base64, built with jq"
note "jq --rawfile reads a whole file into a string; <(...) hands it the"
note "output of base64 as a file. (jq --arg b \"\$(base64 f)\" breaks on"
note "big images: one command-line argument is limited to about 128 KB)"
json=$(jq -n --rawfile b <(base64 -w 0 "$IMAGES/striped_bass.jpg") \
    '{thumbnail: {filename: "striped_bass.jpg", mime: "image/jpeg", base64: $b}}')
show_json "$json"
printf '%s' "$json" | run fish modify 'Morone saxatilis' --from -

step "2. base64 split across lines"
note "plain 'base64 file' wraps every 76 characters; line breaks, tabs and"
note "spaces are dropped before decoding, so this works too"
head -n 3 "$IMAGES/largemouth_bass.jpg.b64"
echo "..."
json=$(jq -n --rawfile b "$IMAGES/largemouth_bass.jpg.b64" \
    '{primary_photo: {filename: "largemouth_bass.jpg", mime: "image/jpeg", base64: $b}}')
show_json "$json"
printf '%s' "$json" | run fish modify 'Micropterus salmoides' --from -

step "3. Without a mime: librefish detects the type from the bytes"
json=$(jq -n --rawfile b "$IMAGES/bluegill_thumb.webp.b64" \
    '{thumbnail: {filename: "bluegill_thumb.webp", base64: $b}}')
show_json "$json"
printf '%s' "$json" | run fish modify 'Lepomis macrochirus' --from -

step "4. A whole new fish with its images, from standard input"
json=$(jq -n \
    --rawfile t <(base64 "$IMAGES/trout_drawing.png") \
    --arg p "$IMAGES/brook_trout.webp" \
    '{common_name: "Rainbow Trout", scientific_name: "Oncorhynchus mykiss",
      water_type: "freshwater",
      thumbnail: {filename: "trout_drawing.png", mime: "image/png", base64: $t},
      primary_photo: $p}')
show_json "$json"
printf '%s' "$json" | run fish import -

step "5. What got stored"
run fish list --fields=common_name,thumbnail,primary_photo

note "the data comes back with view -I (--include-images) in --json mode;"
note "here only its length is shown"
lf --json fish view 'Oncorhynchus mykiss' -I |
    jq '{thumbnail: (.thumbnail | {filename, mime, base64_characters: (.base64 | length)})}'

printf '\nNext: ./demo_3_photos.sh\n'
