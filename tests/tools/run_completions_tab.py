#!/usr/bin/env python3
"""run_completions_tab.py - presses Tab in a real bash and a real zsh.

run_completions.sh checks what the completion script offers; this checks
that the shells turn it into the right command line: a space after a whole
word, file names with spaces, ~, folders. A shell that is not installed is
skipped. Usage: tests/tools/run_completions_tab.py   (needs no librefish)
"""

import os
import pty
import select
import shutil
import sys
import tempfile
import time

ROOT = os.path.dirname(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
)
COMP = os.path.join(ROOT, "completions")

# typed, then Tab -> the command line it must become
CASES = [
    ("librefish fi", "librefish fish "),
    ("librefish fish exp", "librefish fish export "),
    ("librefish fish export --wi", "librefish fish export --with-links "),
    ("librefish --un", "librefish --units "),
    ("librefish -u im", "librefish -u imperial "),
    ("librefish -p my.db ro", "librefish -p my.db rod "),
    ("librefish import ba", "librefish import bass.json "),
    ("librefish import two", "librefish import two\\ words.json "),
    ("librefish import two\\ w", "librefish import two\\ words.json "),
    ("librefish fish import sub", "librefish fish import sub\\ dir/"),
    (
        "librefish fish import sub\\ dir/in",
        "librefish fish import sub\\ dir/inner.json ",
    ),
    ("librefish -p my", "librefish -p my.db "),
    ("librefish -p ~/ho", "librefish -p ~/home.db "),
    (
        "librefish fish modify --from ba",
        "librefish fish modify --from bass.json ",
    ),
    ("librefish fish add -e zz_edi", "librefish fish add -e zz_editor "),
    ("librefish fish view zz", "librefish fish view zz"),
]


def session(shell, home, setup, cases):
    """One interactive shell: returns the command line after each Tab."""
    work, buf = os.path.join(home, "work"), os.path.join(home, "buf")
    pid, fd = pty.fork()
    if pid == 0:
        os.chdir(work)
        argv = {
            "bash": ["bash", "--norc", "--noprofile", "-i"],
            "zsh": ["zsh", "-f", "-i"],
        }[shell]
        os.execvpe(
            shell,
            argv,
            {
                "HOME": home,
                "ZDOTDIR": home,
                "TERM": "xterm",
                "BUF": buf,
                "PATH": os.path.join(home, "bin") + ":" + os.environ["PATH"],
            },
        )

    def settle(quiet=0.2, limit=5.0):
        """Read until the shell has been silent for `quiet` seconds."""
        end = time.time() + limit
        while time.time() < end and select.select([fd], [], [], quiet)[0]:
            try:
                os.read(fd, 65536)
            except OSError:
                return

    def wait_for_buf():
        end = time.time() + 10
        while time.time() < end:
            settle(0.05, 0.2)
            if os.path.exists(buf) and open(buf).read().endswith("$"):
                text = open(buf).read()[:-1]
                os.unlink(buf)
                return text
        return "(no answer from the shell)"

    settle(0.5)
    os.write(fd, (setup + "\n").encode())
    settle(0.8)
    got = []
    for typed in cases:
        os.write(fd, typed.encode() + b"\t")
        settle(0.4)
        os.write(fd, b"\x14")  # Ctrl-T: save the line
        got.append(wait_for_buf())
        os.write(fd, b"\x05\x15")  # end of line, clear it
        settle()
    os.close(fd)
    os.waitpid(pid, 0)
    return got


def main():
    failed = 0
    with tempfile.TemporaryDirectory() as home:
        for name in (
            "work/bass.json",
            "work/two words.json",
            "work/my.db",
            "work/sub dir/inner.json",
            "work/fish/x",
            "work/rod/x",
            "home.db",
            "bin/zz_editor",
            "fpath/x",
        ):
            path = os.path.join(home, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, "w").close()
        os.chmod(os.path.join(home, "bin/zz_editor"), 0o755)
        for name in ("_librefish", "librefish.bash"):
            shutil.copy(os.path.join(COMP, name), os.path.join(home, "fpath"))
        setups = {
            "bash": f"source {home}/fpath/librefish.bash; "
            '_save() { printf \'%s$\' "$READLINE_LINE" > "$BUF"; }; '
            "bind -x '\"\\C-t\": _save'",
            "zsh": f"fpath=({home}/fpath $fpath); "
            "autoload -Uz compinit; compinit -u; unsetopt beep; "
            "_save() { print -rn -- \"$BUFFER\"'$' > $BUF }; "
            "zle -N _save; bindkey '^T' _save; "
            "bindkey '^E' end-of-line; bindkey '^U' kill-whole-line",
        }
        for shell, setup in setups.items():
            if not shutil.which(shell):
                print(f"SKIP  {shell} is not installed")
                continue
            for (typed, want), got in zip(
                CASES, session(shell, home, setup, [c[0] for c in CASES])
            ):
                good = got == want
                failed += not good
                print(
                    f"{'PASS' if good else 'FAIL'}  {shell}: {typed}"
                    + (
                        ""
                        if good
                        else f"\n      want {want!r}\n      got  {got!r}"
                    )
                )
    print("ALL PASSED" if not failed else f"{failed} FAILED")
    return failed > 0


if __name__ == "__main__":
    sys.exit(main())
