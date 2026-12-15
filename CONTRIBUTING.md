# Contributing to librefish-utils

This guide is for contributing to the **CLI tool itself** - C code, the build tooling, tests.

> [!IMPORTANT]
> If you're looking to contribute actual fish *data* instead of code (such as species facts, catching tips, corrections), see [librefish/CONTRIBUTING.md](https://github.com/jamfoss/librefish/blob/main/CONTRIBUTING.md). Unlike this repository, there is no actual coding required there at all, just filling out submission data through forms.

## Before you start

Please read the [developer guide](docs/DEVDOCS.md) first, it discusses the layout of the source, building, testing and debugging options. The main design decisions (SQLite database, no YAML parsing in the CLI, bound parameters everywhere) and requirements are listed and described below.

  - If you think one of them is wrong or have recommendations for core design changes, please open an [issue](https://github.com/jamfoss/librefish-utils/issues) explaining why rather than silently building around it first.

## Defining terms and definitions

There are terms and phrasing that are used throughout this document which are important for you to be aware of (for proper context), defined below. Please review these before proceeding to read the rest of the document, or some of the later references and terminology may be technically confusing.

| **Term:** | **Meaning:** |
|-----------|--------------|
| *Core program* | The "core" C code that is compiled to build the `librefish` executable program. This includes all files (specifically `.h` and `.c` files) in the `src/`, `lib/` or `vendor/` directories of this repository. These **do not** necessarily include the smoke and debugging test files in the `tests/` directory as part of the "core program", though. |
| *Helper programs*, *Helper tools*, *Helper scripts* | Any non-core-program (non-C code) that is used to support one of either: a feature, general usability, or a capability that is expected but is not implemented in the core program or required for basic use. These are found in either the `tools/`, `scripts/`, or `completions/` directories. Return to [README](README.md) for more information about these. |

## Non-negotiable rules for any code touching the database

- **C99 and extreme portability requirements:** All code contributions to the core program (as extreme or tedious as it may seem) should be as portable and compatible as possible across different architectures and operating systems. The purpose of this core program being written in C (C99-compatible) is for both speed and a high degree of compatibility. No code contributions should ever break this level of compatibility and portability for any single feature or fix, unless it is so critical it can't be overlooked or wouldn't allow the program to operate safely for users. **For the majority of contributions (specifically to the core codebase, *not* to the helper programs), you should strictly adhere to these standards.** The main takeaway here is that we always require the C executable to be capable of compiling on basically any system with a standard C compiler (any supported architectures) without needing to call external dependencies, tools or libraries - significantly reducing hassle and constraints for end users. **Note:** Although the current codebase (in its current state) statically includes and compiles the necessary libraries (generally extremely portable, *but* very sizeable and sometimes considered the less-secure way to compile programs), future releases are being worked on to include `make` options for building using dynamically linked libraries for the core dependencies, such as SQLite 3 and cJSON, so builds will be more customizable.
- **Every SQL query must use parameterized binding (`sqlite3_bind_`).** Never build a query via string concatenation even for values you're 100% sure can't contain anything dangerous. This is the single most important rule in this codebase regarding SQL and data passthrough, and also for maintaining standardization. Any PR that string-builds SQL will be asked to refactor to meet these standards before anything else is reviewed.
- **Keep the layers narrow and isolated.** Functions like `librefish_db_add_fish()`/`librefish_db_search()`/`librefish_db_list()` from `db.c` should be clearly-named and handle their respective individual tasks, completely separate from core error handling, argument parsing or output formatting. This boundary is deliberate and shouldn't be blurred for convenience sake in a single PR. Each layer of the codebase is specifically separated for clear structural organization and also for debugging purposes.
- **This CLI never parses YAML (yet).** Changes should not be made to require YAML parsing inside the C program, unless a PR performing a full overhaul to introduce a C YAML library is fully implemented and tested (_in totality_), basically no "single feature" should be required to handle YAML on its own, independent of the rest of the core program (YAML integrations would be an "all or nothing" feature addition or change). The core program currently uses and plans to continue using the cJSON library to handle JSON input/output and supplies a helper tool `tools/librefish-yaml` which converts YAML to JSON outside the base program. If you wish to start working on a PR for adding full YAML feature / integration, please reach out to work with the core development team first, as this is a large "to-do" list item but requires significant, serious planning and thought.
- **JSON via the vendored cJSON, SQLite via the vendored amalgamation** - don't add other database or JSON libraries without discussion first. The vendoring choices here are deliberate (public-domain SQLite, no license entanglement) and duplicating them adds maintenance burden for generally no clear benefit.
- **Adhering to the `curl` project ideology - compiler warnings and errors are all considered errors.** Any contributed code to the core program that compiles with warnings, errors or even uses known "bad" workarounds to dodge compiler errors will generally not be accepted. Please ensure that contributed code, at a minimum, does not build with compiler warnings or errors, and if it does but you have valid reason as to why something can't be fixed or the issue can't be resolved, please reach out to discuss it with the development team so we can work on a solution or find an alternative together.

## Building

`make` builds the `./librefish` executable, only a C99 compiler is needed. Using `make asan` builds the version with memory checking that the tests use. Details are located in [developer guide, section 3](docs/DEVDOCS.md#3-building). To see all the `make` build options, see the [README build options](README.md#build-options) section for more information.

## Testing

`make test` runs every test your machine can run, and must pass before a pull request is merged, along with the requirement for no compiler warnings or errors with strict compiler settings enabled. GitHub runs the same command on every pull request. If you changed output on purpose, see [developer guide, section 8](docs/DEVDOCS.md#8-changing-behavior-on-purpose).

## Code style

This repository and all its C code is passed through the `clang-format` utility which automatically structures the C code to ensure that it meets basic organizational standards.

  - The C code and syntax formatting standards used by `clang-format` are found here: [clang-format repo config file](.clang-format).

Python code is formatted with `black` and checked with `flake8`, at 80 columns: run `black scripts tests tools` and `flake8 scripts tests tools`.

  - Their settings are in [pyproject.toml](pyproject.toml) and [.flake8](.flake8).

> [!NOTE]
> Overall, this project is a C learning project more than anything, so intention and syntax clarity in all C code contributions is greatly valued over cleverness, such as fancy, complex or abstract shorthand syntax that is less-readable to beginners and intermediate C programmers.

## Pull request process

1. Open an issue first for anything beyond a trivial fix, so the approach can be discussed before you invest time in it.
2. Keep PRs focused, one logical change per PR is much easier to review than a bundle of unrelated fixes.
3. Any new database-touching code should include a brief note in the PR description confirming parameterized queries were used throughout and discussing the necessity of the change.

## Questions?

Open an issue or discussion. If you're not sure whether something belongs here or in the [librefish](https://github.com/jamfoss/librefish) data repo, you can also ask there, as questions can be redirected between the two repositories since the split isn't always obvious from the outside as to what each repository is which - basically, ask in any repo and someone will get you an answer and some help.
