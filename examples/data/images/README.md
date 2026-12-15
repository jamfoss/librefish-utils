# Example images and image demos

Real fish pictures in every format `librefish` stores, plus five scripts
that walk through adding, changing, exporting and checking images. Each
script prints every `librefish` command before running it, so the output
reads like a terminal session you can copy from.

## Running the demos

Needs `jq` and `base64` (GNU coreutils). Run from anywhere:

```sh
examples/data/images/demo_1_file_paths.sh   # file paths; how images display
examples/data/images/demo_2_base64.sh       # base64 + jq, wrapped base64, import from stdin
examples/data/images/demo_3_photos.sh       # photo lists: captions, ids, reorder, rename, clear
examples/data/images/demo_4_export.sh       # export, turn base64 back into files, compare bytes
examples/data/images/demo_5_refused.sh      # what is refused, and the messages
examples/data/images/demo_6_tables.sh       # rods, lures and baits shared by fish; bundles; per-table import
```

- They use their own database, `examples/data/images/demo.db`; your real
  database is never touched. `demo_1`, `demo_4` and `demo_6` start it over
  with the gear and fish from `examples/data/`; the others make it if it is
  missing.
- `demo_4` and `demo_6` write their files to `examples/data/images/demo_out/`;
  delete it when done.
- The program is the `librefish` built in the project root, else the one on
  your `PATH`. Set `LIBREFISH=/path/to/librefish` to use another, and
  `DEMO_DB=/path/to/file.db` for another database (it must not exist yet
  for `demo_1`, `demo_4` and `demo_6`).

## The images

| File | Format | Size | Picture |
|---|---|---|---|
| `largemouth_bass.jpg` | JPEG (progressive) | 800 × 554 | adult largemouth bass |
| `striped_bass.jpg` | JPEG | 640 × 366 | striped bass |
| `bluegill.png` | PNG | 480 × 288 | bluegill |
| `bluegill_thumb.webp` | WebP (lossy) | 160 × 96 | bluegill, thumbnail size |
| `brook_trout.webp` | WebP (lossy) | 800 × 598 | brook trout in a net |
| `trout_drawing.png` | PNG with transparency | 900 × 280 | trout line drawing |
| `largemouth_bass.jpg.b64` | base64, wrapped at 76 columns (`base64 file`) | | `largemouth_bass.jpg` |
| `bluegill_thumb.webp.b64` | base64, one line (`base64 -w 0 file`) | | `bluegill_thumb.webp` |

Quick ways to use them by hand:

```sh
# a file path
librefish fish modify 'Micropterus salmoides' --from - <<< \
  '{"thumbnail": "examples/data/images/largemouth_bass.jpg"}'

# base64 with jq (--rawfile, since --arg fails on big images)
jq -n --rawfile b examples/data/images/largemouth_bass.jpg.b64 \
  '{thumbnail: {filename: "bass.jpg", mime: "image/jpeg", base64: $b}}' |
  librefish fish modify 'Micropterus salmoides' --from -

# an image back out of the database
librefish fish export 'Micropterus salmoides' | jq -r .thumbnail.base64 | base64 -d > bass.jpg
```

Paths in the JSON are relative to the directory you run `librefish` from.

## Credits

All pictures are in the public domain. They were resized and converted to
the formats above for these examples.

| File | Original | Author / source |
|---|---|---|
| `largemouth_bass.jpg` | [Largemouth bass adult 7 February 2022.png](https://commons.wikimedia.org/wiki/File:Largemouth_bass_adult_7_February_2022.png) | Sam Stukel, U.S. Fish and Wildlife Service |
| `striped_bass.jpg` | [Morone saxatilis SI2.jpg](https://commons.wikimedia.org/wiki/File:Morone_saxatilis_SI2.jpg) | D. Ross Robertson, Smithsonian Tropical Research Institute |
| `bluegill.png`, `bluegill_thumb.webp` | [Bluegill (Lepomis macrochirus).jpg](https://commons.wikimedia.org/wiki/File:Bluegill_(Lepomis_macrochirus).jpg) | Ltshears, released into the public domain |
| `brook_trout.webp` | [Brook trout in net 1 November 2024.png](https://commons.wikimedia.org/wiki/File:Brook_trout_in_net_1_November_2024.png) | U.S. Fish and Wildlife Service |
| `trout_drawing.png` | [Trout (PSF).png](https://commons.wikimedia.org/wiki/File:Trout_(PSF).png) | Pearson Scott Foresman, donated to the Wikimedia Foundation |
