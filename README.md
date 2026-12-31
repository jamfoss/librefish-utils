# librefish-utils

![Title Logo Full](examples/LibreFish_title_full.png)

A collection of utilities for building, managing and interacting with a LibreFish database.

![Demo](examples/demo.gif)

> [!NOTE]
> This repository is only used to house the core tools and utilities for managing and interacting with the database, it does not contain any fish data. A curated, public and searchable LibreFish database can be browsed on the [LibreFish website](https://librefish.org); these tools let you build and keep a fishing database of your own locally. As of this current release, there is not a publicly-available version of the LibreFish Fish Database.

> [!IMPORTANT]
> This project is in v0.1.0 **Beta** release, with a v1 stable release fast on the way.

---

## Table Of Contents (TOC)

- [Overview](#overview)
- [Quick Start](#quick-start)
- [Installation](#installation)
  - [Requirements](#requirements)
    - [Included Dependencies](#included-dependencies)
    - [Optional](#optional)
  - [Building](#building)
    - [Build Options](#build-options)
- [Building a Database From Data Files](#building-a-database-from-data-files)
- [Usage](#usage)
  - [Syntax](#syntax)
  - [Basic](#basic)
  - [Advanced](#advanced)
  - [One-liners](#one-liners)
  - [Helper Tools](#helper-tools)
- [Contributing](#contributing)
- [License](#license)
- [See Also](#see-also)

---

## Overview

This repository contains the source code for building the LibreFish CLI command, along with a collection of various helper utilities and scripts supporting the core program. These tools are collectively used for administering and managing a LibreFish database instance, and are the core component the LibreFish website's own database is built with.

### Common Confusion

The term *LibreFish* itself refers to the curated database and website (the full name being _"LibreFishDB"_), not just the CLI tool and utilities included in this repository. The core CLI utility used to administer the LibreFish database is also called `librefish`. There are several ways these tools in this repository can be used:

1. Building and populating your own **local fish database**, completely independent and offline (personal use);
2. Building a database from YAML or JSON data files, such as the examples in `examples/data/`;
3. Using the LibreFish API (planned) to query the LibreFish website's database over the network;

> [!NOTE]
> For more information about what the LibreFish (database) project is, see the [LibreFish website](https://librefish.org).
>
> If you are uninterested-in or unconcerned with the LibreFish website's database and just want to use these tools to build and complete your own personal fishing database, then disregard the various mentions and links to the LibreFish database / project throughout this document.

The tools included in this repository are intended to be cross platform and compile against the various major OSs that have the capability to compile C99 code. Any bugs or issues can be reported in the 'issues' tab.

The core CLI utility has several standard functions, including:
  - Creating a new local LibreFish database;
  - Adding and importing entries to the database;
  - Modifying existing entries;
  - Exporting the database or single entries;
  - Generating blank templates for adding or importing entries;
  - Searching the database;
  - Tracking database metadata and performing issue-checking;

## Quick Start

#### Install the program including all helper utilities and documentation
```sh
make install
```

#### Display the help menu
```sh
librefish --help
```

#### Create a new database if one does not already exist
```sh
librefish -p "$HOME/fish.db" init
```

> [!NOTE]
> If you already have a database file (for example one built from data files, see [Building a Database From Data Files](#building-a-database-from-data-files)), skip this step.

#### Set a path to a database via the environment variable
```sh
export LIBREFISH_DB_PATH="$HOME/fish.db";
```

#### Add a fish entry
```sh
librefish fish add
```

#### List all data entries
```sh
librefish list
```

#### List all fish entries
```sh
librefish fish list
```

#### List all bait entries
```sh
librefish bait list
```

#### Modify a fish entry
```sh
librefish fish modify 1
```

#### View a single fish entry
```sh
librefish fish view 1
```

#### View a single lure entry
```sh
librefish lure view 9
```

#### Import a new fish entry from a JSON file
```sh
librefish fish import ./bluegill.json
```

#### Import a data bundle from a JSON file
```sh
librefish import ./gear_bundle.json
```

#### Export a fish entry to a JSON file
```sh
librefish fish export 1 -o fish_1.json
```

#### Export an entire database to a portable JSON bundle
```sh
librefish export -o fishdb_full.json
```

#### Generate a blank rod template
```sh
librefish rod template
```

## Installation

The installation process for this suite of utilities is fairly straightforward as this codebase is intended to be highly portable and easy to use. At this phase in the project's development, all of the required code libraries are included in this repository and are statically included for the build, so typically nothing except a C compiler is necessary for building the core program, and nothing except a POSIX-compliant shell, [yq](https://github.com/mikefarah/yq) and Python is required for using the helper scripts.

> [!NOTE]
> In future releases, there will be the option to compile with dynamically linked libraries, but in the project's current state this requires manually installing dependencies from the package manager and running the compiler with the correct flags. See the [Requirements](#requirements) section below for full list of required libraries. Additionally, future releases will have additional helper tools and scripts to support use with Window's PowerShell and CMD.

### Requirements

The only (external) build requirement that is not included with this repository is a C99 compiler.

#### Included Dependencies

All of the required libraries and code is included as a static bundle within this repository, so it is not necessary to install any libraries from a package manager.

> [!NOTE]
> Again, as mentioned (above), future releases will provide updated build configurations to selectively compile using either the static copies of the libraries or dynamically linked libraries installed via a system package manager.

**The required vendor libraries are:**
- [SQLite (amalgamation)](https://sqlite.org/amalgamation.html): The SQLite amalgamation is a single large C source code file called sqlite3.c that combines many separate SQLite source files into one blob.
- [cJSON](https://github.com/DaveGamble/cJSON): Ultralightweight JSON parser in ANSI C.
- [argparse](https://github.com/cofyc/argparse): Command-line arguments parsing library. The library is inspired by parse-options.c (git) and python's argparse module, and is cross-platform.
- [SaniTTY, libsanitty](https://github.com/openjx/sanitty): Terminal capability detection and safe, colored printing.
- [b64lite](https://github.com/openjx/b64lite): Small base64 encoder and decoder.
- [metrimp](https://github.com/openjx/metrimp): Metric and imperial unit conversion.

> [!NOTE]
> All libraries are included in the `vendor/` directory within the repository.

#### Optional

- [Make](https://www.gnu.org/software/make/): Although `make` is not required _technically_ for the core CLI program to work, it is extremely helpful to have because it will reduce the amount of work for manually building the codebase.

- [Python](https://www.python.org/): Many of the helper tools and scripts that are used to support the core program are written in Python and various shell languages, so having a Python interpreter is essential for utilizing them.

### Building

> [!NOTE]
> The most common and recommended builds to use are:
> - `make` (builds program with no extras, reports optional helper tools);
> - `make install` (full build and installation, all helpers and docs);
> - `make cli`, `make nohelpers` (build program only, minimal and portable);

```sh
make            # builds ./librefish
make test       # unit tests, smoke test, JSON contract (needs python3)
make install    # to /usr/local; or: make install PREFIX=$HOME/.local
```

`make install` also installs the man pages (such as `man librefish`) and the shell
completions: bash picks them up by itself, and zsh does too once completion is
on (`autoload -Uz compinit && compinit` in `~/.zshrc`). With another `PREFIX`,
add its `share/zsh/site-functions` folder to `fpath` before that line.
`make debug`, `make asan` and `make stress` are for development; `make
docs` regenerates the man pages from their Markdown sources.

To build without `make`, see the [developer guide, section 3](docs/DEVDOCS.md#without-make).

#### Build Options

The following table shows a list of parameters that can be passed to `make` for building variants of the source code.

| **Target**                   | **Builds**                                    |
|------------------------------|-----------------------------------------------|
| `make`                       | builds program, no extras, report optional helper tools are installed |
| `make cli`, `make nohelpers` | program only, no checks, minimal and portable |
| `make debug`, `make asan`    | development debugging build using libasan     |
| `make test`                  | run every installation test, when possible    |
| `make stress`                | stress-test - sanitizers, valgrind, fuzzing   |
| `make deps`, `make dev`      | report which tools are installed: for every part, only developer tools |
| `make dev-install`           | install developer tools for building          |
| `make install`               | full build and installation                   |
| `make uninstall`, `make clean` | uninstall, remove build artifacts           |

## Building a Database From Data Files

A database can be built from a folder of YAML (or JSON) data files, one file per entry, in the LibreFish data format. The curated LibreFish database is not available for download at this time (it can be browsed on the [LibreFish website](https://librefish.org)), but the same tools build a database from your own files or from the examples in this repository:

This needs `librefish` and `librefish-yaml` (both installed by `make install`), and Mike Farah's [yq](https://github.com/mikefarah/yq).

```sh
# one YAML file per entry: mydata/fish/<family>/<genus_species>.yaml
mkdir -p mydata/fish/centrarchidae
librefish-yaml to-yaml examples/data/fish/bluegill_minimal.json > mydata/fish/centrarchidae/lepomis_macrochirus.yaml
# (or start from an empty entry: librefish-yaml template fish > ...)
librefish-yaml build mydata "$HOME/fish.db"
export LIBREFISH_DB_PATH="$HOME/fish.db"
```

The JSON examples in `examples/data/fish/` can also be added straight to an existing database:

```sh
librefish fish import examples/data/fish/largemouth_bass_full.json
```

> [!NOTE]
> The build makes a new database and never replaces an existing file. To update, build to a new file name, or delete the old database first.

#### Check the result
```sh
librefish meta
librefish check
```

## Usage

For a complete and up-to-date overview of command syntax, option flags and practical examples, see the [man page](docs/librefish.1.md).

![Help Demo](examples/demo_help.gif)

### Syntax

This program uses a combination of subcommands and standard option flags to interact with and operate the program. The general syntax for both global options and table-specific subcommand options is described below.

#### Global subcommand and option flag syntax
```sh
librefish [OPTIONS] COMMAND [COMMAND-OPTIONS]
```

#### Table-based subcommand option flag syntax
```sh
librefish [OPTIONS] TABLE TABLE-COMMAND [ARGUMENTS] [COMMAND-OPTIONS]
```

#### Advanced help menu syntax
```sh
librefish -H TOPIC
```

> [!NOTE]
> *TOPIC* is one of `all`, `fields`, `tables`, or the name of a field (such as `water_type`).
> *TABLE* is one of **fish**, **rod**, **lure**, **bait**, **family** or **genus**.

#### Significant global option flags

- `--path`, `-p`: Specify a path to a database (takes precedence over the environment variable `LIBREFISH_DB_PATH`).
- `--json`, `-j`: Display all output in JSON format, machine-readable.
- `--units`, `-u`: Change the type of units of measurement that are displayed in output (when combined with `--json`, always displays `metric`).
- `--color`, `-c`: Force color to be rendered in output.
- `--no-color`, `-n`: Forcefully disable color from showing in output.
- `--force`, `-F`: Force operations to continue, bypassing warnings and prompts (used for programmatic operations and scripting).

### Basic

#### Initialize a new database
```sh
librefish -p ./fish.db init
```

#### Add a new fish entry
```sh
librefish fish add
```

#### Add a new rod entry
```sh
librefish rod add
```

#### Find fish by keyword in either upper or lower case
```sh
librefish fish search -G bass
```

#### View a fish by its scientific name in imperial units
```sh
librefish -u imperial fish view 'Micropterus salmoides'
```

#### Modify an entry in a specific text editor
```sh
librefish rod modify 2 --editor nano
```

#### Delete an entry
```sh
librefish fish delete 1
```

#### Show the words a field accepts and what they mean
```sh
librefish -H water_type
```

### Advanced

![Advanced Demo](examples/demo_advanced.gif)

#### Filter by several conditions and choose the fields to show
```sh
librefish fish list --where water_type=freshwater --where 'depth_max>5' --fields id,common_name,depth_max
```

#### Add a fish from a template file and test the import first
```sh
librefish fish template -o striper.json
nano striper.json
librefish fish import striper.json --check
librefish fish import striper.json
```

#### Change one field without opening an editor
```sh
echo '{"rarity": 4}' | librefish fish modify 3 --from -
```

#### Add a picture to a fish
```sh
echo '{"thumbnail": "./brook_trout.webp"}' | librefish fish modify 'Salvelinus fontinalis' --from -
```

#### Share one fish with its family, genus, rods, lures and baits
```sh
librefish fish export 4 --with-links -o bass_bundle.json
librefish -p other.db init
librefish -p other.db import bass_bundle.json
```

#### Back up the database and restore it into a new one
```sh
librefish export -o backup.json
librefish -p restored.db init
librefish -p restored.db import backup.json
```

#### Check in a script whether a fish is in the database
```sh
librefish fish view 'Lepomis auritus' > /dev/null 2>&1 || echo 'not in the database yet'
```

### One-liners

Examples that read JSON use [jq](https://jqlang.org/). They expect `LIBREFISH_DB_PATH` to be set (see [Quick Start](#quick-start)).

#### Make a backup with current date in the name
```sh
librefish export -o "fishdb_$(date +%F).json"
```

#### List the fish that are active this month
```sh
librefish fish list --where active_months=$(date +%-m)
```

#### Show a random fish
```sh
librefish fish view "$(librefish -j fish list | jq '.[].id' | shuf -n 1)"
```

#### Rank the fish by record weight
```sh
librefish -j fish list | jq -r 'map(select(.record_weight)) | sort_by(-.record_weight)[] | "\(.record_weight) kg  \(.common_name)"'
```

#### Count the fish in each type of water
```sh
librefish -j fish list | jq -r '.[] | .water_type // "unknown"' | sort | uniq -c
```

#### Find the fish that still need a description
```sh
librefish -j fish list | jq -r '.[] | select(.description == null) | .common_name'
```

#### Find every fish that a rod is used for
```sh
librefish -j fish list | jq -r '.[] | select((.rods // []) | index("7 ft medium spinning")) | .common_name'
```

#### Save the fish list as a spreadsheet
```sh
librefish -j fish list -f id,common_name,water_type | jq -r '.[] | [.id, .common_name, .water_type] | @csv' > fish.csv
```

#### Save a picture from the database as a file
```sh
librefish fish export 3 | jq -r .thumbnail.base64 | base64 -d > trout.webp
```

#### Export every fish to a file of its own
```sh
for id in $(librefish -j fish list | jq '.[].id'); do librefish fish export "$id" -o "fish_$id.json"; done
```

### Helper Tools

`make install` also installs two optional helpers, each with its own man page:

| **Tool** | **What it does** | **Needs** |
|----------|------------------|-----------|
| [`librefish-img`](docs/librefish-img.1.md) | runs `librefish` and shows images as pictures in the terminal | Python, [chafa](https://hpjansson.org/chafa/) |
| [`librefish-yaml`](docs/librefish-yaml.1.md) | converts between YAML and JSON, checks data files, builds a database from a data folder | [yq](https://github.com/mikefarah/yq) (Mike Farah's) |

#### librefish-img
#### Show a fish with its pictures
```sh
librefish-img fish view 3 -I
```

#### Use it for every command
```sh
# Add this to ~/.bashrc or ~/.zshrc
alias librefish='librefish-img'
```

#### Draw larger pictures without the pager
```sh
LIBREFISH_IMAGE_SIZE=100x50 LIBREFISH_PAGER=0 librefish-img fish view 3 -I
```

#### Show a random fish with its pictures
```sh
librefish-img fish view "$(librefish -j fish list | jq '.[].id' | shuf -n 1)" -I
```

#### librefish-yaml

![YAML Demo](examples/demo_yaml.gif)

#### Start a new fish then fill in the file and check it
```sh
librefish-yaml template fish > data/fish/centrarchidae/lepomis_auritus.yaml
librefish-yaml check data/fish/centrarchidae/lepomis_auritus.yaml
```

#### Build a database from the data repository
```sh
cd librefish    # the data repository
librefish-yaml build data "$HOME/fish.db"
```

#### Import a YAML file directly
```sh
librefish-yaml to-json bluegill.yaml | librefish fish import -
```

#### Check every file in a data folder
```sh
find data -name '*.yaml' -exec librefish-yaml check {} +
```

#### Convert every JSON file in this folder to YAML
```sh
for f in *.json; do librefish-yaml to-yaml "$f" > "${f%.json}.yaml"; done
```

## Contributing

Want to help build or fix the CLI itself? See **[CONTRIBUTING.md](CONTRIBUTING.md)**.

To contribute fish data or fishing information that you'd like to see in the LibreFish database (instead of code), use the Contribute page on the [LibreFish website](https://librefish.org).

> [!TIP]
> Developers looking to contribute to this repository should also review the [Development Documentation](docs/DEVDOCS.md) after first reviewing the [contributing guidelines](CONTRIBUTING.md).

## License

Apache License 2.0 - [LICENSE](LICENSE). Copies and forks must keep the copyright notices and pass on the credits in [NOTICE](NOTICE).

The libraries in `vendor/` keep their own licenses. The curated LibreFish database is not part of this repository and is not covered by this license; databases you build yourself with these tools are your own.

## See Also

- [LibreFish](https://librefish.org): The LibreFish website, a free resource for browsing the curated LibreFish database of fishing and angling information.
- [librefish-webui](https://github.com/jamfoss/librefish-webui): A web interface for self-hosting a [LibreFish](https://librefish.org) database.

---

<p align="center">
    <img src="examples/LibreFish_title_small.png" alt="Title Logo Compact" width="150">
</p>
