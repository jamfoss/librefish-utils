---
title: LIBREFISH-YAML
section: 1
header: User Commands
footer: librefish-yaml 0.1.0 (beta)
date: December 2026
---

<!--
Man page source. 'make docs' builds docs/librefish-yaml.1 and its HTML from this file:
edit this one, never those two.
-->

# NAME

librefish-yaml - helper utility for the 'librefish' command used to convert between YAML and JSON on the command line

# SYNOPSIS

**librefish-yaml** **template** *TABLE*

**librefish-yaml** **to-json** *FILE.yaml*

**librefish-yaml** **to-yaml** *FILE.json*

**librefish-yaml** **check** *FILE.yaml*...

**librefish-yaml** **build** *DATA_DIR* *DATABASE*

**librefish-yaml** **--help**

# DESCRIPTION

The LibreFish data repository keeps every entry in a YAML file of its own,
which is easy to read and review. **librefish**(1) reads and writes JSON only.
**librefish-yaml** converts between the two, checks data files with the same
rules as a real import, and builds a database from a folder of them.

Values stay as they are written: **NO**, **yes** and **1:30** are text, not a
boolean or a time (per rules of YAML 1.2). Text that looks like a number
needs quotes, such as **"6"**.

# COMMANDS

**template** *TABLE*
: Print an empty entry as YAML, with a comment on the fields that need one:
  the unit, the words it accepts, or what to write. *TABLE* is **fish**,
  **rod**, **lure**, **bait**, **family** or **genus**.

**to-json** *FILE.yaml*
: Print a YAML file as JSON. This only converts: use **check** to find
  mistakes in the data.

**to-yaml** *FILE.json*
: Print a JSON file as YAML.

**check** *FILE.yaml*...
: Check data files, and print **ok** or **FAILED** with the reason for each
  one. A file is tried with **librefish import --check** on an empty
  temporary database, so no database is needed and none is changed. The table
  comes from the folder the file is in (see **FILES**).

**build** *DATA_DIR* *DATABASE*
: Make a new database from every **.yaml** and **.yml** file in a data folder.
  *DATABASE* must not exist yet. The build stops at the first file that
  fails, and leaves the unfinished database in place: delete it before
  trying again.

**check** and **build** also refuse anchors, aliases (`&` and `*`) and
explicit tags (`!!str`). Data files never need them, and they can make a
small file expand into a huge one or change how a value is read.

# OPTIONS

**-h**, **--help**
: Show a brief usage summary and exit.

# EXAMPLES

Start a new fish, fill in the file, then check it:

```
$ librefish-yaml template fish > data/fish/centrarchidae/lepomis_auritus.yaml
$ librefish-yaml check data/fish/centrarchidae/lepomis_auritus.yaml
ok      data/fish/centrarchidae/lepomis_auritus.yaml
```

Add one YAML file to a database:

```
$ librefish-yaml to-json bluegill.yaml > bluegill.json
$ librefish -p fish.db fish import bluegill.json
```

Save an entry from a database as YAML:

```
$ librefish -p fish.db fish export 3 --no-images > bass.json
$ librefish-yaml to-yaml bass.json > bass.yaml
```

Build a database from the data repository (run it inside that repository, so
that the paths of the images are found):

```
$ librefish-yaml build data ~/fish.db
```

## One-liners

Import a YAML file directly:

```
$ librefish-yaml to-json bluegill.yaml | librefish fish import -
```

Check every file in a data folder:

```
$ find data -name '*.yaml' -exec librefish-yaml check {} +
```

Convert every JSON file in this folder to YAML:

```
$ for f in *.json; do librefish-yaml to-yaml "$f" > "${f%.json}.yaml"; done
```

# EXIT STATUS

**0**
: Success. For **check**: every file is good.

**1**
: A file failed the check, a conversion or build failed, or a needed program
  is missing.

**2**
: Invalid usage: a missing or unknown command, or the wrong number of
  arguments.

# FILES

*data/fish/*, *data/rods/*, *data/lures/*, *data/baits/*, *data/families/*, *data/genera/*
: The folders of a data folder, one for each table. Files can be in folders
  inside these, such as *data/fish/centrarchidae/*. **check** needs a path
  that includes the table's folder; **build** skips folders that are missing.

# ENVIRONMENT

**LIBREFISH_BIN**
: The **librefish** program to use. The default is the one in the same folder
  as **librefish-yaml**, then the one in the folder above it (a build in the
  source repository), then the one in **PATH**.

**TMPDIR**
: The folder for temporary files (default */tmp*). They are removed at the
  end.

# NOTES

Needs the **yq** program, written by Mike Farah, <https://github.com/mikefarah/yq>.
Some systems have a different program with the same name, which does not work
here; **librefish-yaml** says so when it finds that one.

# AUTHOR

Jacob A. Marino (JX) - dev@jamfoss.com, <https://github.com/openjx>

# BUGS

Please report all bugs, issues and other findings in the 'issues' tab of the
project repository, hosted on GitHub:
<https://github.com/jamfoss/librefish-utils>.

# COPYRIGHT

Copyright 2026 Jacob A. Marino (JX), jamfoss.com. Licensed under the Apache
License 2.0: see the file 'LICENSE' in the source code repository,
<https://github.com/jamfoss/librefish-utils>.

# SEE ALSO

**librefish**(1), **librefish-img**(1), **yq**(1)

The data files and their guides: <https://github.com/jamfoss/librefish>
