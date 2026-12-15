---
title: LIBREFISH-IMG
section: 1
header: User Commands
footer: librefish-img 0.1.0 (beta)
date: December 2026
---

<!--
Man page source. 'make docs' builds docs/librefish-img.1 and its HTML from this file:
edit this one, never those two.
-->

# NAME

librefish-img - helper script for the 'librefish' command used to process and render images to the screen in a terminal

# SYNOPSIS

**librefish-img** [*LIBREFISH-ARGUMENTS*]...

# DESCRIPTION

**librefish-img** is used in place of **librefish**(1) and takes exactly the
same arguments. It shows the images of an entry as pictures in the terminal,
drawn by **chafa**(1).

Due to portability and dependency constraints in the core program,
**librefish** itself never draws images, only represents images as base64
text data. The **view** subcommand with **-I** prints each image as a block
of base64 text, between a **-----BEGIN TERMINAL IMAGE** and an
**-----END TERMINAL IMAGE-----** line. **librefish-img** runs **librefish**,
decodes every block into a picture, and leaves the rest of the text as it is.

Pictures are only drawn when all of these are true:

- the command is **view** (of any table) with the flag **-I** or **--include-images**
- the output goes to a terminal, not to a file or another program
- the **--json** flag is not also used

In every other case **librefish-img** simply becomes **librefish**: the
output, questions, text editor and exit status are the same. It is safe to
use as an alias (see **EXAMPLES**).

Long output is shown in **less**(1), which can only display text, so pictures
are then drawn with colored characters. Set **LIBREFISH_PAGER** to **0** to
let **chafa** use the sharper image formats that some terminals support.

- Many modern terminals are often able to render and display the exact images (with no data loss, rendering or ANSI-conversion) using **chafa**(1).

# OPTIONS

**librefish-img** has no options of its own. All of them, also **--help** and
**--version**, are passed to **librefish**: see **librefish**(1). It is set up
with the variables under **ENVIRONMENT**.

# EXAMPLES

Show a fish with its pictures:

```
$ librefish-img -p fish.db fish view 3 -I
```

Use it for every **librefish** command, for example in *~/.bashrc*:

```
alias librefish='librefish-img'
```

Draw larger pictures, without the pager:

```
$ LIBREFISH_IMAGE_SIZE=100x50 LIBREFISH_PAGER=0 librefish-img fish view 3 -I
```

Show a random fish with its pictures:

```
$ librefish-img fish view "$(librefish -j fish list | jq '.[].id' | shuf -n 1)" -I
```

# EXIT STATUS

The exit status of **librefish** (see **librefish**(1)), or:

**1**
: **librefish** could not be started.

A picture that cannot be drawn is not an error. One line takes its place, for
example when **chafa** is not installed:

```
[thumbnail: bass.png, install chafa to see it]
```

# ENVIRONMENT

**LIBREFISH_BIN**
: The **librefish** program to run. The default is the one in the same folder
  as **librefish-img**, then the one in the folder above it (a build in the
  source repository), then the one in **PATH**.

**LIBREFISH_IMAGE_SIZE**
: The largest size of a picture, as *COLUMNS*x*ROWS* of the terminal. The
  default is **60x30**.

**LIBREFISH_PAGER**
: **0** prints directly to the terminal instead of through **less**.

The variables of **librefish**, such as **LIBREFISH_DB_PATH**, work as usual.

# NOTES

Needs Python 3. **chafa** and **less** are optional: without
**less**, the output is printed directly.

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

**librefish**(1), **librefish-yaml**(1), **chafa**(1), **less**(1)
