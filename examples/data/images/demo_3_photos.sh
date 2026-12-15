#!/usr/bin/env bash
# demo_3_photos.sh - the photos list: add photos with captions, then
# reorder, recaption, drop and add, keeping stored photos by their id.
# Also renames and clears an image. Uses the demo database (made by
# demo_1 if missing).
set -euo pipefail
source "$(dirname "$0")/common.sh"
ensure_db

FISH='Micropterus salmoides'

step "1. Three photos: two files and one base64, with captions"
note "the list is the fish's whole photo set, in order (max 10)"
json=$(jq -n \
    --arg a "$IMAGES/largemouth_bass.jpg" \
    --arg b "$IMAGES/trout_drawing.png" \
    --rawfile c <(base64 "$IMAGES/bluegill.png") \
    '{photos: [
        {file: $a, caption: "side view"},
        $b,
        {filename: "prey.png", mime: "image/png", base64: $c, caption: "a favorite meal"}
     ]}')
show_json "$json"
printf '%s' "$json" | run fish modify "$FISH" --from -
run fish view "$FISH"

step "2. The photo ids"
note "each stored photo has an id; a list entry with an id keeps that photo"
note "(its bytes are not sent again)"
lf --json fish view "$FISH" | jq -c '.photos[] | {id, filename, caption}'
ids=($(lf --json fish view "$FISH" | jq '.photos[].id'))

step "3. Reorder, recaption, drop one, add one"
note "photo ${ids[2]} moves to the front with a new caption, photo ${ids[0]}"
note "keeps its caption, photo ${ids[1]} is left out (deleted), and a new"
note "photo is added at the end"
json=$(jq -n --argjson first "${ids[2]}" --argjson second "${ids[0]}" \
    --arg new "$IMAGES/brook_trout.webp" \
    '{photos: [
        {id: $first, caption: "what largemouth eat"},
        {id: $second},
        {file: $new, caption: null}
     ]}')
show_json "$json"
printf '%s' "$json" | run fish modify "$FISH" --from -
lf --json fish view "$FISH" | jq -c '.photos[] | {id, filename, caption}'
note "kept photos get new ids as they are copied into their new places"

step "4. Rename a stored image, without sending it again"
note "an image object without data keeps the stored bytes"
json='{"thumbnail": {"filename": "bucketmouth.jpg"}}'
show_json "$json"
printf '%s' "$json" | run fish modify "$FISH" --from -
run fish list --fields=common_name,thumbnail

step "5. Clear an image, and what cannot be kept"
note "null clears; the fish then has no primary photo"
show_json '{"primary_photo": null}'
printf '%s' '{"primary_photo": null}' | run fish modify "$FISH" --from -
note "so there is no primary photo left to rename"
show_json '{"primary_photo": {"filename": "x.jpg"}}'
printf '%s' '{"primary_photo": {"filename": "x.jpg"}}' | run_fails fish modify "$FISH" --from -
note "and a photo id has to be one of this fish's photos"
show_json '{"photos": [{"id": 99999}]}'
printf '%s' '{"photos": [{"id": 99999}]}' | run_fails fish modify "$FISH" --from -

step "6. Remove every photo"
show_json '{"photos": []}'
printf '%s' '{"photos": []}' | run fish modify "$FISH" --from -
lf --json fish view "$FISH" | jq '{photos: (.photos // "none")}'

printf '\nNext: ./demo_4_export.sh\n'
