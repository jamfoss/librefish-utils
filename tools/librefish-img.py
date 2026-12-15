#!/usr/bin/env python3
"""librefish-img - show the images that 'librefish view -I' prints.

Use it in place of librefish (every argument is passed on unchanged):

    alias librefish='librefish-img'
    librefish -p fish.db fish view 3 -I

librefish itself never starts other programs (except your text editor).
With --include-images, 'view' prints each image as a marked block of
base64 text:

    -----BEGIN TERMINAL IMAGE thumbnail image/png bass.png-----
    iVBORw0KGgo...            (76 characters per line)
    -----END TERMINAL IMAGE-----

This helper copies librefish's output through unchanged and turns every
block into a picture with chafa. Every other command runs as plain
librefish: the helper replaces itself with it and is gone.

Environment:
    LIBREFISH_BIN         the real librefish (default: next to this script,
                          then the repository root, then PATH)
    LIBREFISH_IMAGE_SIZE  the picture size in character cells (default 60x30)
    LIBREFISH_PAGER       0 to print directly instead of through 'less -RFX'
"""

import base64
import os
import re
import shutil
import subprocess
import sys


def find_librefish():
    """The real librefish: $LIBREFISH_BIN, else the one next to this script
    (installed side by side), else the one in the repository root (this
    script in tools/, the build in ..), else "librefish" from PATH."""
    if os.environ.get("LIBREFISH_BIN"):
        return os.environ["LIBREFISH_BIN"]

    here = os.path.dirname(os.path.realpath(__file__))
    for folder in (here, os.path.join(here, "..")):
        candidate = os.path.normpath(os.path.join(folder, "librefish"))
        if os.path.isfile(candidate) and os.access(candidate, os.X_OK):
            return candidate

    return "librefish"


REAL = find_librefish()
SIZE = os.environ.get("LIBREFISH_IMAGE_SIZE", "60x30")
BEGIN = "-----BEGIN TERMINAL IMAGE "
END = "-----END TERMINAL IMAGE-----"
# librefish may print the block in a style (color codes around each line);
# lines are compared and decoded with those codes removed
COLOR = re.compile(r"\x1b\[[0-9;]*m")


def shows_images(args):
    """True when this run of librefish will print image blocks: 'view'
    (or its alias 'info') with -I, not in JSON mode. 'modify -I' opens an
    editor, so it must never be captured."""
    return (
        ("-I" in args or "--include-images" in args)
        and ("view" in args or "info" in args)
        and "-j" not in args
        and "--json" not in args
    )


def picture(header, lines, chafa, paging):
    """Turns one block into what is shown: chafa's picture, or one line
    naming the image when chafa is missing or cannot draw it."""
    # header: "thumbnail image/png bass.png-----" (the name may hold spaces)
    role, mime, name = header[: -len("-----")].split(" ", 2)
    note = "[%s: %s]\n" % (role, name)
    if chafa is None:
        return note.replace("]", ", install chafa to see it]")

    try:
        data = base64.b64decode("".join(lines), validate=True)
    except ValueError:
        return note.replace("]", ", not valid base64]")

    # --probe=off: chafa must not ask the terminal questions (its answers
    # would arrive later as junk typed into the user's prompt)
    command = [chafa, "--size=" + SIZE, "--probe=off"]
    if paging:
        # 'less' shows text only: no sixel or kitty graphics
        command.append("--format=symbols")

    done = subprocess.run(command + ["-"], input=data, capture_output=True)
    if done.returncode != 0:
        return note.replace("]", ", chafa could not draw it]")
    return done.stdout.decode("utf-8", "replace")


def main():
    args = sys.argv[1:]

    # Most runs: become plain librefish, same terminal, editor and colors.
    # os.execvp() does not return: this Python process turns into librefish.
    if not shows_images(args) or not sys.stdout.isatty():
        try:
            os.execvp(REAL, [REAL] + args)
        except OSError as error:
            sys.exit(
                "librefish-img: cannot run %s: %s (set LIBREFISH_BIN, "
                "or put librefish in PATH)" % (REAL, error.strerror)
            )

    # 'view -I' on a terminal: capture librefish's output. --color keeps the
    # colors it would turn off when writing into a pipe. Errors and prompts
    # still go straight to the terminal (stderr is not captured).
    try:
        run = subprocess.run([REAL, "--color"] + args, stdout=subprocess.PIPE)
    except OSError as error:
        sys.exit(
            "librefish-img: cannot run %s: %s (set LIBREFISH_BIN, or "
            "put librefish in PATH)" % (REAL, error.strerror)
        )
    chafa = shutil.which("chafa")
    paging = (
        os.environ.get("LIBREFISH_PAGER", "1") != "0"
        and shutil.which("less") is not None
    )

    shown = []
    block = None  # the base64 lines of the block being read, or None
    header = ""
    for line in run.stdout.decode("utf-8", "replace").splitlines(keepends=True):
        text = COLOR.sub("", line).rstrip("\n")
        if block is None and text.startswith(BEGIN):
            header, block = text[len(BEGIN) :], []
        elif block is not None and text == END:
            shown.append(picture(header, block, chafa, paging))
            block = None
        elif block is not None:
            block.append(text)
        else:
            shown.append(line)

    output = "".join(shown)
    if paging:
        # -R: keep colors, -F: quit at once when it fits on one screen,
        # -X: leave the text on the screen afterwards
        subprocess.run(["less", "-RFX"], input=output.encode("utf-8"))
    else:
        sys.stdout.write(output)

    sys.exit(run.returncode)


if __name__ == "__main__":
    main()
