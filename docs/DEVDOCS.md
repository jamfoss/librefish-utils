# librefish-utils developer guide

How the program is built, tested, debugged and fuzzed, and where each
piece lives. For the rules on contributing (database rules, code style,
pull requests), see [CONTRIBUTING.md](../CONTRIBUTING.md).

## Contents

0. [Overview and Notices](#0-overview-and-notices)
1. [Repository layout](#1-repository-layout)
2. [Setting up](#2-setting-up)
3. [Building](#3-building)
4. [Testing](#4-testing)
5. [The test database](#5-the-test-database)
6. [Stress testing and fuzzing](#6-stress-testing-and-fuzzing)
7. [Debugging](#7-debugging)
8. [Changing behavior on purpose](#8-changing-behavior-on-purpose)

## 0. Overview and Notices

The debugging and fuzz-testing tools, scripts and utilities for this codebase were originally developed by the author, and were recently overhauled prior to the v0.1.0 beta release due to the incredible capabilities of modern AI coding agents and their thorough debugging and fuzzing power. This document outlines the current procedures used by both human and AI intelligence in the development process to debug and pressure-test the overall safety and stability of this codebase.

The majority of the checks currently include verifying basic stability and security - ensuring:
  - code does not generate compiler warnings or errors;
  - code follows portable C (C99) syntax and standards;
  - that there is no memory leakage or overflows;
  - testing holds up against rigorous (AI-level) input sanitization fuzzing checks;

## 1. Repository layout

| Folder | What it holds |
|---|---|
| `src/` | the program; `src/commands/` has one file per command |
| `lib/` | libraries that belong to librefish only (previously had several libraries which have moved to `vendor/`, so none at the moment; see `lib/README.md`) |
| `vendor/` | libraries from other projects, copied in unchanged: SQLite, cJSON and argparse, and my own published libraries b64lite (base64), sanitty (terminal output) and metrimp (units of measurement) |
| `tools/` | optional helpers that `make install` installs: `librefish-img.py` (images in the terminal) and `librefish-yaml` (YAML <-> JSON for the LibreFish data files, conversions, checking syntax, building a staging database) |
| `scripts/` | developer scripts that are never installed: dependency check, dev-tools installer, and `librefish-clean.py` (removes hidden metadata from photos) |
| `tests/` | every test, and `tests/data/`, the frozen data the tests are built from |
| `examples/` | example JSON files and images, for people and for the fuzzer |
| `docs/`, `completions/` | the man pages for `librefish`, `librefish-img` and `librefish-yaml` (`NAME.1.md` is the source; `make docs` rebuilds `NAME.1` and its HTML with devdoc) and the shell completions (`librefish.bash`, used by zsh too through `_librefish`) |

## 2. Setting up

```sh
make deps          # what is installed, for every part, and what each tool is for
make dev           # only the developer tools (debugger, sanitizers, analyzers)
make dev-install   # installs them with dnf or apt (asks for sudo)
```

Only a C compiler and make are required. Everything else is optional:
a test that needs a missing tool is skipped, with the reason, never failed.

| Tool                | Used for                                              |
|---------------------|-------------------------------------------------------|
| gcc or clang, make  | building (required)                                   |
| libasan, libubsan   | sanitizer builds: `make asan`, `make test`            |
| python3             | smoke test, JSON contract, word lists, image helper, photo cleaner, completions (Tab test) |
| script (util-linux) | a pseudo-terminal for the image helper test           |
| valgrind, gdb       | memory checking and debugging                         |
| clang, cppcheck     | static analysis in `make stress`                      |
| clang-format        | code formatting (`.clang-format`)                     |
| black, flake8       | Python formatting and checks (`pyproject.toml`, `.flake8`) |
| chafa, less         | the image helper (`tools/librefish-img.py`)           |
| yq (mikefarah's)    | `tools/librefish-yaml` and its test                   |
| doxygen, pandoc, groff | the documentation                                  |

## 3. Building

```sh
make        # ./librefish, then a short report of the optional tools
make cli    # ./librefish only, no checks (also: make nohelpers)
make debug  # ./librefish-debug: -g -O0, for gdb and valgrind
make asan   # ./librefish-asan: AddressSanitizer + UndefinedBehaviorSanitizer
make clean  # removes build/ and the three programs
make help   # every target
```

Each kind of build gets its own file name on purpose. `make` decides what to
rebuild by comparing file **timestamps**, not compiler flags, so if a debug
build overwrote `./librefish`, a later `make` would see an up-to-date file
and never rebuild it with the normal flags.

SQLite (`vendor/sqlite3.c`, about 9 MB of C) is compiled once into
`build/sqlite3.o` with its warnings turned off, and reused by every build.

### Without make

```sh
cc -c -O2 -w vendor/sqlite3.c -o sqlite3.o
cc -std=c99 -O2 src/*.c src/commands/*.c vendor/argparse.c vendor/cJSON.c \
   vendor/b64lite.c vendor/sanitty.c vendor/metrimp.c sqlite3.o -ldl -lpthread -lm -o librefish
```

The Makefile also adds the warning flags
`-Wall -Wextra -Wpedantic -Wshadow -Wformat=2 -Wmissing-prototypes`;
new code should build without warnings under them. In the philosophy of the `curl` project - any compiler warnings are considered errors.

## 4. Testing

```sh
make test
```

This builds `./librefish-asan` and runs `tests/run_all.sh` on it, which runs
every test group below that this machine can run. Running the tests on the
sanitizer build means a memory error or undefined behavior fails the test
even when the output looks right.

| Group | Script | What it proves |
|-------|--------|----------------|
| Unit tests | `tests/unit/run_unit.sh` | the vendored libraries b64lite and metrimp, and error printing, function by function, built with gcc and clang |
| Shell completions | `tests/tools/run_completions.sh` | `completions/librefish.bash` offers exactly the commands and options each help page lists (so a new option needs a completion too) |
| Shell completions (Tab) | `tests/tools/run_completions_tab.py` | pressing Tab in a real bash and zsh gives the right command line (spaces, `~`, folders) |
| Smoke test | `tests/smoke/run_smoke.sh` | every command (497 cases): exit code, stdout and stderr match the recorded outputs in `tests/smoke/golden/` |
| JSON contract | `tests/smoke/json_contract.py` | `--json` on every command prints exactly one valid JSON document, also on errors |
| Word lists | `tests/smoke/check_words.py` | the allowed words in `src/words.c` match the database schema |
| Image helper | `tests/tools/run_img.sh` | `tools/librefish-img.py` behaves exactly like librefish, except that it draws images |
| YAML tool | `tests/tools/run_yaml.sh` | `tools/librefish-yaml`: the template, YAML <-> JSON round trips (values like `NO` and `1:30` stay text), `check` refusing bad files, `build` making a staging database |
| Photo cleaner | `tests/tools/run_clean.sh` | `scripts/librefish-clean.py` removes the metadata and leaves the picture unchanged |

Every script makes its own temporary folder and deletes it on exit. No test ever reads or writes over a live `fish.db`.

Each script also runs on its own, for example while working on one command:

```sh
make asan
LF_BIN=./librefish-asan tests/smoke/run_smoke.sh check
```

## 5. The test database

No database file is kept in the repository. At the start of each run,
`tests/make_fixture.sh` builds one with the librefish being tested:

1. `librefish init` makes an empty database, with the **current** schema;
2. `librefish import tests/data/fixture.json` adds the families, genera,
   gear and fish 1-4;
3. three `modify --from` steps add the images (fish 4's photos, thumbnail
   and primary photo, then rod 1's thumbnail) from `tests/data/images/`.

The database is built by the program itself, as text files go in, so it
always matches the current schema and its contents can be read and
reviewed in a diff.

**`tests/data/` is frozen.** The recorded outputs name rows by id ("fish 3",
"image 5"), and the ids come from the order of the steps above. Change
`tests/data/` only together with re-recording the outputs (section 8).

**`examples/data/` is free to change.** It is for people (and for the
README), and the fuzzer also loads it (`make_fixture.sh ... --examples`)
for more varied data. No recorded output depends on it.

```sh
tests/make_fixture.sh ./librefish my-test.db              # the test database
tests/make_fixture.sh ./librefish my-test.db --examples   # plus the examples
```

## 6. Stress testing and fuzzing

```sh
make stress                         # 3000 fuzz runs, 60 s parser fuzzing
tests/stress/run_stress.sh 500 10   # a shorter run
```

This takes several minutes. It is the check to run before a release, or
after a large change. It builds its own binaries, so it needs no earlier
`make`, and runs:

1. **Builds:** gcc and clang with strict warnings (no warnings allowed).
2. **Smoke test** three ways: normal, under the sanitizers, and under
   valgrind (catches memory errors in code the sanitizers can't see, such
   as SQLite).
3. **Hostile data:** escape codes, control characters, SQL text, very long
   and malformed input. These must give a clean error, never a crash or
   foreign bytes on the screen.
4. **Edge cases** for every option and identifier, images and special files.
5. **A large database** (thousands of rows) and **a busy (locked)** one.
6. **Random command lines** (`tests/stress/fuzz_cli.py`): random commands,
   flags, values and environment variables, run on the sanitizer build
   against the test database plus `examples/data/`. Any crash, hang, leak or
   sanitizer report is a failure, and the command line is printed so it can
   be repeated.
7. **Parser fuzzing** (`tests/stress/fuzz_parsers.c`, with clang's
   libFuzzer): millions of random byte strings fed straight to the parsers.
8. **Static analysis:** `gcc -fanalyzer`, `clang --analyze`, cppcheck.

The summary at the end lists every PASS, FAIL and NOTE.

## 7. Debugging

A crash or a sanitizer report, step by step:

1. **Repeat it** with the smallest command line that still fails.
2. **Run the sanitizer build:** `make asan`, then the same command with
   `./librefish-asan`. The report names the bad memory access; the first
   stack frame in `src/` is usually the place to look.
3. **Check memory with valgrind** (`make debug` first):
   ```sh
   valgrind --leak-check=full --track-origins=yes ./librefish-debug -p test.db fish list
   ```
4. **Step through with gdb:**
   ```sh
   gdb -q --args ./librefish-debug -p test.db fish view 3
   (gdb) break view.c:40      # stop at a line
   (gdb) run
   (gdb) bt                   # the call stack
   (gdb) print some_variable
   (gdb) next / step / finish
   ```
5. **Use a throwaway database:** `tests/make_fixture.sh ./librefish-debug test.db`.

## 8. Changing behavior on purpose

When a change is meant to change what librefish prints:

1. `LF_BIN=./librefish-asan tests/smoke/run_smoke.sh check` shows every
   difference;
2. read each one and make sure it is intended, not a regression;
3. `LF_BIN=./librefish-asan tests/smoke/run_smoke.sh record` saves the new
   outputs; commit them with the change, so the diff shows what changed.

New commands, options and fields need new smoke cases (success, each
error, empty input), and their flags added to the fuzzer's word lists in
`tests/stress/fuzz_cli.py`.
