#!/usr/bin/env bash
# demo_4_export.sh - getting images back out: export a fish, turn its
# base64 back into image files with jq and base64 -d, and check they are
# byte for byte the files that went in. Then move the fish to a second
# database. Starts a new demo database.
set -euo pipefail
source "$(dirname "$0")/common.sh"

OUT="$HERE/demo_out"
FISH='Oncorhynchus mykiss'

step "1. A fish with a thumbnail, a primary photo and two photos"
fresh_db
json=$(jq -n \
    --arg t "$IMAGES/trout_drawing.png" \
    --arg p "$IMAGES/brook_trout.webp" \
    --arg a "$IMAGES/largemouth_bass.jpg" \
    --arg b "$IMAGES/striped_bass.jpg" \
    '{common_name: "Rainbow Trout", scientific_name: "Oncorhynchus mykiss",
      thumbnail: $t, primary_photo: $p,
      photos: [{file: $a, caption: "a bass"}, $b]}')
show_json "$json"
printf '%s' "$json" | run fish import -

step "2. Export it"
mkdir -p "$OUT"
run fish export "$FISH" -o "$OUT/rainbow_trout.json"
note "with images: $(wc -c <"$OUT/rainbow_trout.json") bytes"
run fish export "$FISH" -o "$OUT/rainbow_trout_no_images.json" --no-images
note "--no-images: $(wc -c <"$OUT/rainbow_trout_no_images.json") bytes (names and types only)"

step "3. Turn the base64 back into files"
note "jq -r prints a string without quotes; base64 -d decodes it"
printf '%s$ jq -r .thumbnail.base64 rainbow_trout.json | base64 -d > thumbnail.png%s\n' "$BOLD" "$RESET"
jq -r '.thumbnail.base64' "$OUT/rainbow_trout.json" | base64 -d >"$OUT/thumbnail.png"
jq -r '.primary_photo.base64' "$OUT/rainbow_trout.json" | base64 -d >"$OUT/primary_photo.webp"
count=$(jq '.photos | length' "$OUT/rainbow_trout.json")
for ((i = 0; i < count; i++)); do
    name=$(jq -r ".photos[$i].filename" "$OUT/rainbow_trout.json")
    jq -r ".photos[$i].base64" "$OUT/rainbow_trout.json" | base64 -d >"$OUT/photo_$((i + 1))_$name"
done
ls -l "$OUT"

step "4. Byte for byte the same as the originals?"
check() {
    if cmp -s "$1" "$2"; then
        printf '  same       %s\n' "$(basename "$2")"
    else
        printf '  DIFFERENT  %s\n' "$(basename "$2")"
    fi
}
check "$IMAGES/trout_drawing.png" "$OUT/thumbnail.png"
check "$IMAGES/brook_trout.webp" "$OUT/primary_photo.webp"
check "$IMAGES/largemouth_bass.jpg" "$OUT/photo_1_largemouth_bass.jpg"
check "$IMAGES/striped_bass.jpg" "$OUT/photo_2_striped_bass.jpg"

step "5. Move the fish to another database with its images"
SECOND="$OUT/second.db"
rm -f "$SECOND"
"$LIBREFISH" -p "$SECOND" init >/dev/null
printf '\n%s$ librefish -p second.db fish import rainbow_trout.json%s\n' "$BOLD" "$RESET"
"$LIBREFISH" -p "$SECOND" fish import "$OUT/rainbow_trout.json"
"$LIBREFISH" -p "$SECOND" --json fish view "$FISH" | jq -c '{thumbnail, primary_photo, photos} | map_values(if type == "array" then map({filename, caption}) else {filename, mime} end)'

note "the --no-images export leaves the images out: it imports as a fish without images"
"$LIBREFISH" -p "$SECOND" --force fish delete "$FISH" >/dev/null
printf '\n%s$ librefish -p second.db fish import rainbow_trout_no_images.json%s\n' "$BOLD" "$RESET"
"$LIBREFISH" -p "$SECOND" fish import "$OUT/rainbow_trout_no_images.json"
"$LIBREFISH" -p "$SECOND" --json fish view "$FISH" | jq -c '{common_name, thumbnail, photos}'
note "over the fish with its images, the same file changes nothing: it says nothing about images"
"$LIBREFISH" -p "$SECOND" --force fish delete "$FISH" >/dev/null
"$LIBREFISH" -p "$SECOND" fish import "$OUT/rainbow_trout.json" >/dev/null
printf '\n%s$ librefish -p second.db fish import rainbow_trout_no_images.json%s\n' "$BOLD" "$RESET"
"$LIBREFISH" -p "$SECOND" fish import "$OUT/rainbow_trout_no_images.json"
"$LIBREFISH" -p "$SECOND" --json fish view "$FISH" | jq -c '{common_name, thumbnail: .thumbnail.filename, photos: (.photos | length)}'

printf '\nThe files are in %s; delete it when done.\n' "$OUT"
printf 'Next: ./demo_5_refused.sh\n'
