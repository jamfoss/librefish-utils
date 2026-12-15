#!/usr/bin/env bash
# demo_5_refused.sh - what librefish refuses, and the messages it gives.
# Every modify here fails (or only warns) and leaves the fish unchanged.
# Uses the demo database (made by demo_1 if missing); bad files are made
# in a temporary directory that is removed at the end.
set -euo pipefail
source "$(dirname "$0")/common.sh"
ensure_db

FISH='Lepomis macrochirus'
BAD="$(mktemp -d)"
trap 'rm -rf "$BAD"' EXIT

# Tries one JSON body with modify, showing the JSON first
try() {
    show_json "$1"
    printf '%s' "$1" | run_fails fish modify "$FISH" --from -
}

step "1. Files that are not what they claim"
echo "just some text" >"$BAD/notes.png"
note "a text file named .png: the bytes are checked, not just the name"
try "$(jq -n --arg f "$BAD/notes.png" '{thumbnail: $f}')"

cp "$IMAGES/largemouth_bass.jpg" "$BAD/really_a_jpeg.png"
note "a JPEG named .png: the extension and the bytes must agree"
try "$(jq -n --arg f "$BAD/really_a_jpeg.png" '{thumbnail: $f}')"

cp "$IMAGES/striped_bass.jpg" "$BAD/fish.gif"
note "an extension librefish does not store"
try "$(jq -n --arg f "$BAD/fish.gif" '{thumbnail: $f}')"

note "a file that does not exist, and a directory"
try "$(jq -n --arg f "$BAD/nope.png" '{thumbnail: $f}')"
try "$(jq -n --arg f "$IMAGES" '{thumbnail: $f}')"

step "2. Bad base64"
note "characters that are not base64"
try '{"thumbnail": {"filename": "a.png", "base64": "not base64!"}}'
note "valid base64, but the data is not an image"
try "$(jq -n --arg b "$(printf 'hello fish' | base64)" '{thumbnail: {filename: "a.png", base64: $b}}')"
note "a mime librefish does not store"
try "$(jq -n --rawfile b "$IMAGES/bluegill_thumb.webp.b64" '{thumbnail: {filename: "a.gif", mime: "image/gif", base64: $b}}')"

step "3. A wrong mime only warns"
note "the data is WebP but the mime says JPEG: stored as given, with a warning"
json=$(jq -n --rawfile b "$IMAGES/bluegill_thumb.webp.b64" \
    '{thumbnail: {filename: "bluegill_thumb.webp", mime: "image/jpeg", base64: $b}}')
show_json "$json"
printf '%s' "$json" | run fish modify "$FISH" --from -
note "put it back"
json=$(jq -n --rawfile b "$IMAGES/bluegill_thumb.webp.b64" \
    '{thumbnail: {filename: "bluegill_thumb.webp", base64: $b}}')
printf '%s' "$json" | lf fish modify "$FISH" --from - >/dev/null

step "4. Mistakes in the image object"
try "$(jq -n --arg f "$IMAGES/bluegill.png" '{thumbnail: {file: $f, base64: "AAAA"}}')"
try '{"thumbnail": {"filename": "a.png", "size": 5}}'
try '{"thumbnail": 5}'
try '{"photos": "not a list"}'
try '{"photos": [{"id": 1.5}]}'

step "5. Too many photos (the limit is 10)"
try "$(jq -n --arg f "$IMAGES/bluegill_thumb.webp" '{photos: [range(11) | $f]}')"

step "Nothing above changed the fish"
run fish view "$FISH"
