---
title: LIBREFISH
section: 1
header: User Commands
footer: librefish 0.1.0 (beta)
date: December 2026
---

# NAME

librefish - administer and interact with a LibreFish database

# SYNOPSIS

**librefish** [*OPTIONS*] *COMMAND* [*COMMAND-OPTIONS*]

**librefish** [*OPTIONS*] *TABLE* *TABLE-COMMAND* [*ARGUMENTS*] [*COMMAND-OPTIONS*]

**librefish** **-H** *TOPIC*

*TABLE* is one of **fish**, **rod**, **lure**, **bait**, **family** or **genus**.

# DESCRIPTION

**librefish** is a command line program used for managing and interacting with a local LibreFish database. The LibreFish database is an open-source project built on SQLite that is used to store fishing knowledge and data.

This tool can be used either to generate an empty database for data input, or interface with an existing database (such as the publicly-available open source one, check the SEE ALSO section below for more information).

The core CLI utility has several standard operations, including:

- Creating a new local LibreFish database
- Adding and importing entries to the database
- Modifying existing entries
- Exporting the database or single entries
- Generating blank templates for adding or importing entries
- Searching the database
- Tracking database metadata and performing issue-checking

# OPTIONS

The program accepts a combination of standard UNIX-style option flags, subcommands and potential positional arguments depending on the context and requirements of each specific subcommand.

## Global Option Flags

These options come before the command, and apply to every command.

**-p** *FILE*, **--path**=*FILE*
: The database file to use. Required by every command except the help
  options, unless **LIBREFISH_DB_PATH** is set. **init** creates the file;
  every other command needs it to exist.

**-j**, **--json**
: Print the results as JSON instead of text, for scripts and other
  programs. Errors are printed as a JSON object too (see **EXIT STATUS**).
  A command that would ask a question fails instead, unless **--force** is
  also given.

**-N**, **--include-null**
: Also show the fields that have no value (shown as null in JSON). The
  default is to leave them out. Same as setting **LIBREFISH_INCLUDE_NULL**.

**-u** *UNITS*, **--units**=*UNITS*
: How measurements are shown: **metric** (the default), **imperial**, or
  **both**. Values are always stored in metric units. Same as setting
  **LIBREFISH_UNITS**.

**-c**, **--color**
: Always use colors, even when the output is not a terminal.

**-n**, **--no-color**
: Never use colors. Without **-c** or **-n**, colors are used only on a
  terminal that supports them (see **ENVIRONMENT**).

**-F**, **--force**
: Never ask: answer yes to every question (replacing a database or a
  file, deleting an entry, overwriting entries on import) and ignore
  warnings.

**-D**, **--debug**
: Print what the program is doing, on standard error, each line starting
  with **[debug]:**. Useful together with an error message that suggests it.

**-H** *TOPIC*, **--help-more**=*TOPIC*
: Show more help about the data: **all** (the tables and every field with
  its type), **tables** (the tables), **fields** (the fields with their
  types and the words each one accepts), or the name of one field (for
  example **water_type**) to see the words it accepts and what they mean.
  Needs a database (**-p**), because the fields are read from it.

**-h**, **--help**
: Show a brief usage summary and exit. Every command and table command
  also accepts **-h** for its own options and examples.

**-v**, **--version**
: Show the version number and exit.

## Subcommands

Each subcommand provides their own option flags based on context. Subcommands for database-wide operations (that target all tables) are referenced as **top-level subcommands**, while subcommands for table-specific data are referenced as **entity-level subcommands** ("entities" referring to tables in the database representing different types of data - e.g. 'fish', 'rod', 'bait', etc).

_Top-level Subcommands:_

**init**
: Create a new database or replace an existing one. Combine this with the **-p**, **--path** flag to specify a filename and path for the database to be written to.

**list**
: List all entries.

**search**
: Find all entries matching a keyword or pattern.

**import**
: Import database entries as JSON bundles or a full database export.

**export**
: Export all database entries as a single JSON bundle.

**meta**
: Show facts about the database and the program.

**check**
: Check the database for issues and list improvement notes.

_Entity-level Subcommands:_

**fish**
: Interact with Fish species data.

**rod**
: Interact with Rod setups data.

**lure**
: Interact with Lures data.

**bait**
: Interact with Baits data.

**family**
: Interact with Families data.

**genus**
: Interact with Genera data.

## Table Commands

Every table accepts the same commands, written after the table name (for
example **librefish rod list**). An *ENTRY* is either the entry's id number
or its unique name: the scientific name for **fish** (for example
**'Micropterus salmoides'**), just the name for every other table.

**list** [**-f** *FIELDS*] [**-w** *CONDITION*]...
: List the entries of the table.

**search** *PATTERN* [**-f** *FIELDS*] [**-G**]
: Find the entries that match *PATTERN* (see **-G** below).

**view** *ENTRY* [**-I**]
: Show every field of one entry, with the entries it links to.

**add** [**-e** *EDITOR*]
: Add an entry. An empty template opens in the text editor, and the entry
  is saved when the editor closes (see **NOTES**).

**import** *FILE*... [**--check**]
: Add entries from JSON files. A file holds one entry, or a list of entries.

**modify** *ENTRY* [**-e** *EDITOR*] [**-m** *FILE*] [**-I**]
: Change an entry: in the text editor, or from a JSON file with **-m**.

**delete** *ENTRY*
: Delete an entry, after asking (unless **--force**).

**export** *ENTRY* [**-o** *FILE*] [**--no-images**] [**-L**]
: Print one entry as JSON, in the same form **import** reads.

**template** [**-o** *FILE*] [**-E**] [**-e** *EDITOR*]
: Print an empty entry with every field, to fill in and import.

## Command Options

**-f** *FIELDS*, **--fields**=*FIELDS*
: (**list**, **search**) Show only these fields, a comma-separated list of
  field names. For example: **id,common_name,water_type**.

**-w** *CONDITION*, **--where**=*CONDITION*
: (**list**) Show only the entries where *CONDITION* is true. A condition is
  *FIELD*, an operator, and a value, without spaces: **=**, **!=**, **<**,
  **>**, **<=** or **>=**, for example **water_type=freshwater** or
  **depth_max>5**. Repeat **-w** to combine conditions, every one must be
  true.

**-G**, **--disable-globbing**
: (**search**) Find *PATTERN* as plain text, anywhere in a field and in any
  case. Without it, *PATTERN* is a case-sensitive pattern for a whole field:
  **\*** matches any text and **?** one character, so **'\*Bass\*'** finds
  "Largemouth Bass" but **'\*bass\*'** does not, while **-G bass** finds
  both. Same as setting environment variable **LIBREFISH_DISABLE_GLOB**,
  see ENVIRONMENT VARIABLES below.

**-I**, **--include-images**
: (**view**, **modify**) Include the images. In text output as blocks of
  base64 text, in JSON as base64 data, and in **modify** as data that can be
  edited. **librefish-img**(1) shows them as pictures in the terminal.

**-e** *EDITOR*, **--editor**=*EDITOR*
: (**add**, **modify**, **template**) The text editor to use, instead of
  **EDITOR**. One program name or path, without options (see **NOTES**).

**-m** *FILE*, **--from**=*FILE*
: (**modify**) Read the changes from a JSON file instead of opening the
  editor; **-** reads them from standard input. Only the fields in the file
  are changed.

**-E**, **--edit**
: (**template**) Open the template in the text editor.

**-o** *FILE*, **--output**=*FILE*
: (**export**, **template**) Write to *FILE* instead of standard output,
  asking before replacing an existing file (unless **--force**).

**--no-images**
: (**export**) Leave the images out.

**-L**, **--with-links**
: (**export**) Also export the entries this one links to (for a fish: its
  family, genus, rods, lures and baits), as one bundle that **librefish
  import** reads.

**--check**
: (**import**) Only show what the import would do; change nothing.

## Top-level Command Options

**search** *PATTERN* [**-G**]
: Search every table. *PATTERN* works as in the table command **search**.

**import** *FILE*... [**--check**]
: Import bundles: files made by **export** or **export -L**, holding entries
  of any table. Entries that already exist are reported; the import asks
  before overwriting them (unless **--force**).

**export** [**-o** *FILE*] [**--no-images**]
: Print the whole database as one JSON bundle, for backups or for moving
  data to another database with **import**.

**init**
: Create the database file given with **-p**. If it already exists, asks
  before replacing it (unless **--force**).

**meta**
: Show facts about the database (its file, size, schema version, and how
  many fish, families, lures, baits and rods it holds) and about the
  program.

**check**
: Check the database for problems: SQLite's own check of the file, and
  links between entries that point at entries that do not exist. Then list
  notes, which are not errors but things to fill in or tidy: entries no
  fish uses, entries that are only a name, fish without a family or genus.

# EXAMPLES

## Basic

Create a database, and use it for the rest of the session:

```
$ librefish -p ~/fish.db init
$ export LIBREFISH_DB_PATH=~/fish.db
```

Get contextual help and see the words a field accepts:

```
$ librefish -H all
$ librefish -H water_type
```

Add a fish using the specified text editor, or from a file:

```
$ librefish fish add --editor nano
$ librefish fish template -o striper.json
$ librefish fish import striper.json
```

Find fish entries using listing and searching:

```
$ librefish fish list --where water_type=freshwater --where diet=piscivore
```

Find entries by keyword searching, ignoring case, then matching case:

```
$ librefish search -G spinning
$ librefish fish search '*Bass*' --fields id,common_name
```

View full entry information for the specified entity with alternate measurement unit formats:

```
$ librefish fish view 1
$ librefish -u imperial fish view 'Micropterus salmoides'
$ librefish -u both rod view 3
```

Modify an entry in a specific text editor:

```
$ librefish rod modify 2 --editor nano
```

Delete an entry (asks first):

```
$ librefish fish delete 1
```

## Advanced

Change an entry from a file holding only the changed fields:

```
$ echo '{"rarity": 4}' | librefish fish modify 3 --from -
```

Back up the database, and restore it into a new one:

```
$ librefish export -o backup.json
$ librefish -p restored.db init
$ librefish -p restored.db import backup.json
```

Use in a script or pass to another program as JSON:

```
$ librefish --json fish view 3 | jq -r .common_name
```

Filter by several conditions, and choose the fields to show (quote conditions with **<** or **>**):

```
$ librefish fish list --where water_type=freshwater --where 'depth_max>5' --fields id,common_name,depth_max
```

Add a fish from a template file, testing the import first:

```
$ librefish fish template -o striper.json
$ nano striper.json
$ librefish fish import striper.json --check
$ librefish fish import striper.json
```

Add a picture to a fish:

```
$ echo '{"thumbnail": "./brook_trout.webp"}' | librefish fish modify 'Salvelinus fontinalis' --from -
```

Share one fish with its family, genus, rods, lures and baits:

```
$ librefish fish export 4 --with-links -o bass_bundle.json
$ librefish -p other.db init
$ librefish -p other.db import bass_bundle.json
```

Check in a script whether a fish is in the database:

```
$ librefish fish view 'Lepomis auritus' > /dev/null 2>&1 || echo 'not in the database yet'
```

## One-liners

- These use **jq**(1) to read the JSON output.

Make a backup with today's date in the name:

```
$ librefish export -o "fishdb_$(date +%F).json"
```

List the fish that are active this month:

```
$ librefish fish list --where active_months=$(date +%-m)
```

Show a random fish:

```
$ librefish fish view "$(librefish -j fish list | jq '.[].id' | shuf -n 1)"
```

Rank the fish by record weight:

```
$ librefish -j fish list | jq -r 'map(select(.record_weight)) | sort_by(-.record_weight)[] | "\(.record_weight) kg  \(.common_name)"'
```

Count the fish in each type of water:

```
$ librefish -j fish list | jq -r '.[] | .water_type // "unknown"' | sort | uniq -c
```

Find the fish that still need a description:

```
$ librefish -j fish list | jq -r '.[] | select(.description == null) | .common_name'
```

Find every fish that a rod is used for:

```
$ librefish -j fish list | jq -r '.[] | select((.rods // []) | index("7 ft medium spinning")) | .common_name'
```

Save the fish list as a spreadsheet (CSV):

```
$ librefish -j fish list -f id,common_name,water_type | jq -r '.[] | [.id, .common_name, .water_type] | @csv' > fish.csv
```

Save a picture from the database as a file:

```
$ librefish fish export 3 | jq -r .thumbnail.base64 | base64 -d > trout.webp
```

Export every fish to a file of its own:

```
$ for id in $(librefish -j fish list | jq '.[].id'); do librefish fish export "$id" -o "fish_$id.json"; done
```

# EXIT STATUS

**0**
: Success.

**1**
: An error with the database, a file, the text editor or memory: for
  example a file that does not exist, no permission, or a database that is
  locked by another program. Also returned when a question is answered no.

**2**
: Invalid usage: an unknown command or option, a missing argument, or a
  bad value for a global option (for example **--units**).

**3**
: Not found: no entry matches the id or name given.

**4**
: Invalid data: a value breaks a rule of its field (a word that is not
  allowed, a number out of range, broken JSON), or is too large.

**5**
: Duplicate: an entry with that name already exists.

With **--json**, every error is also printed as a JSON object on standard
output, whose **error** member holds **code** (a stable name such as
**not_found**), **exit_code** and **message**.

# FILES

*fish.db*
: The database: one SQLite file, at the path given with **-p** or
  **LIBREFISH_DB_PATH**. There is no default location and no configuration
  file, the path flag must be provided and specified.

*$TMPDIR/librefish_edit_PID.tmp.json*
: The temporary file the text editor opens, for **add**, **modify** and
  **template --edit** (*PID* is the program's process id). On Windows it is
  made in **%TEMP%** or **%TMP%**. When that folder cannot be written, the
  file is made in the current folder instead. See **NOTES** for when it is
  kept.

# ENVIRONMENT

**LIBREFISH_DB_PATH**
: The database file, when **-p** is not given.

**LIBREFISH_UNITS**
: **metric**, **imperial** or **both**, when **-u** is not given.

**LIBREFISH_INCLUDE_NULL**
: **1** or **true**: the same as **-N**.

**LIBREFISH_DISABLE_GLOB**
: **1** or **true**: the same as **-G** for every search.

**EDITOR**
: The text editor for **add**, **modify** and **template --edit**, when
  **--editor** is not given. One program name or path, without options
  (see **NOTES**). **VISUAL** is not read.

**TMPDIR**
: The folder for the temporary edit file (default */tmp*). On Windows,
  **TEMP**, then **TMP**.

**NO_COLOR**
: Set to anything: never use colors (as **-n**). Checked before every
  other color setting except **-c** and **-n**.

**FORCE_COLOR**
: **1**, **true** or any other value: basic colors; **2** or **3**: full
  colors, even when the output is not a terminal. **0** or **false** is
  ignored (use **NO_COLOR** to turn colors off).

**TERM**, **COLORTERM**
: Without the variables above, colors are used on a terminal whose
  **TERM** is set and not **dumb**; full colors when **TERM** contains
  **256color** or **COLORTERM** is set.

**LC_ALL**, **LC_CTYPE**, **LANG**
: The first one that is set decides whether the output uses UTF-8
  characters (when it names UTF-8) or plain ASCII.

# NOTES

## The text editor

**add**, **modify** and **template --edit** write data to a temporary JSON
file (see **FILES**), open it in the text editor, and read it back when
the editor closes. The editor is run directly, not through a shell, so
**EDITOR** and **--editor** must be one program name or path: a value with
options, such as **"code --wait"** or **"nano -w"**, is not yet supported and
fails with "editor ... was not found". An editor that returns before the
file is closed (as some graphical editors do without a wait option) is read
too early.

When nothing was changed, the file is removed and nothing is saved. When
the entry is saved, the file is removed. When the edited text cannot be
saved (broken JSON, a value that breaks a rule, an editor that failed), the
file is kept and its path is shown, with the command that applies it, so
no typing is lost (shortened here):

```
hint: edits remain accessible at path /tmp/librefish_edit_4242.tmp.json
      and can be applied using 'librefish fish modify 3 --from ...'
```

## Images

Images are stored in the database itself. They are added in JSON with the
fields **thumbnail**, **primary_photo** and **photos**, as a file path or as
raw base64 data. **view -I** prints each image as a block of base64 text
between **-----BEGIN TERMINAL IMAGE** and **-----END TERMINAL IMAGE** lines;
**librefish-img**(1) can turn those blocks into pictures in the terminal
using **chafa**(1).

# AUTHOR

Jacob A. Marino (JX) - dev@jamfoss.com, <https://github.com/openjx>

# BUGS

This is a beta release. So far it has only been built and tested on Linux.

Please report all bugs, issues and other findings in the 'issues' tab of the project repository, hosted on GitHub: <https://github.com/jamfoss/librefish-utils>.

# COPYRIGHT

Copyright 2026 Jacob A. Marino (JX), jamfoss.com. For all license information, see file 'LICENSE' included in the source code repository for more information, located here: <https://github.com/jamfoss/librefish-utils>.

# SEE ALSO

**librefish-img**(1), **librefish-yaml**(1), **chafa**(1), **yq**(1), **jq**(1)

Download the pre-built public LibreFish database for local use with this program: <https://librefish.org/downloads/fish.db> or build the public LibreFish database from source: <https://github.com/jamfoss/librefish>

Full documentation <https://librefish.org/docs/tools/> or available in the source code repository <https://github.com/jamfoss/librefish-utils/tree/main/docs>
