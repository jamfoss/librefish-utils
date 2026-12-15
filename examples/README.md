# Example fish

The `./data/` directory includes realistic fish entries in the JSON format
that `librefish fish import` reads, and the rods, lures and baits they use.

Use them to fill a fresh database with something to look at or test with:

```sh
librefish init
librefish import examples/data/gear_bundle.json # rods, lures and baits first
librefish fish import examples/data/fish/*.json
librefish list                                  # every table
librefish rod list
librefish --units both fish view 'Micropterus salmoides'
```

A fish names its rods, lures and baits (`"rods": ["7 ft medium spinning"]`).
Each one is an entry of its own, shared by every fish that uses it, so the
gear bundle goes in first: then the fish link to complete entries. (In the
other order, each name is created bare, and the bundle keeps those bare
entries; importing it afterward then asks before overwriting them, or
overwrites them with `librefish --force import examples/data/gear_bundle.json`.)

| File | How much is filled in |
|---|---|
| `bluegill_minimal.json` | only the two required fields |
| `brook_trout_basic.json` | about a quarter: a typical quick contribution |
| `striped_bass_half.json` | about half |
| `largemouth_bass_full.json` | every field except images |
| `bluefish_full.json` | every field except images (saltwater) |
| `red_lionfish_full.json` | every field except images (venomous, invasive) |
| `gear_bundle.json` | 6 rod setups, 11 lures and 12 baits the fish above use |

Words such as `anadromous`, `benthopelagic` or `baitcasting` are explained by
`librefish -H fields` (or `librefish -H migration` for one field).

Measurements are stored in metric: weights in kg, lengths in cm, speeds
in km/h, water temperatures in °C. Use `--units imperial` or
`--units both` to see them converted.

Images are left out because they need real image files. To add one,
put `"thumbnail": "path/to/file.jpg"` in a copy of a file. The path is
relative to the directory you run `librefish` from, not to the JSON file.
`data/images/` has sample fish pictures in every stored format and demo
scripts for adding, changing and exporting images (see
`data/images/README.md`).

The values are carefully chosen but are examples, not reviewed reference
data. Records, speeds and lifespans in particular vary between sources;
check the sources listed in each file before reusing them.
