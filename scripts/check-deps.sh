#!/bin/sh
# check-deps.sh - which tools librefish needs, and which are installed.
#
# Usage: scripts/check-deps.sh [build|helpers|test|docs|dev|all]   (default all)
#
#   build    what compiling the program needs (required)
#   helpers  what the optional helpers in tools/ use (librefish-img)
#   test     what 'make test' uses (missing ones make tests skip, not fail)
#   docs     what 'make docs' uses
#   dev      debuggers, sanitizers and analyzers for working on the code
#
# Only a missing BUILD tool is an error (exit 1); everything else is reported
# with what it is for, so you can decide. Plain POSIX sh, no bashisms.

group="${1:-all}"
missing_required=0

# have NAME: is the command installed?
have() { command -v "$1" >/dev/null 2>&1; }

# check NAME "what it is for" [required]
check() {
    if have "$1"; then
        printf '  ok       %-14s %s\n' "$1" "$2"
    elif [ "${3:-}" = required ]; then
        printf '  MISSING  %-14s %s (required)\n' "$1" "$2"
        missing_required=1
    else
        printf '  missing  %-14s %s\n' "$1" "$2"
    fi
}

# A C compiler: $CC when set, else cc, gcc or clang
check_compiler() {
    for cc in ${CC:-} cc gcc clang; do
        if have "$cc"; then
            printf '  ok       %-14s %s\n' "$cc" "C compiler"
            return
        fi
    done
    printf '  MISSING  %-14s %s (required)\n' "cc" "a C compiler (gcc or clang)"
    missing_required=1
}

# Sanitizers need runtime libraries (libasan, libubsan) besides the compiler
check_sanitizers() {
    cc="${CC:-cc}"
    have "$cc" || return
    tmp="${TMPDIR:-/tmp}/librefish-deps.$$"
    printf 'int main(void){return 0;}\n' > "$tmp.c"
    if "$cc" -fsanitize=address,undefined "$tmp.c" -o "$tmp" >/dev/null 2>&1; then
        printf '  ok       %-14s %s\n' "sanitizers" "ASan + UBSan builds (make asan, make test)"
    else
        printf '  missing  %-14s %s\n' "sanitizers" "libasan/libubsan for 'make asan' and 'make test'"
    fi
    rm -f "$tmp.c" "$tmp"
}

section() { printf '\n%s\n' "$1"; }

if [ "$group" = build ] || [ "$group" = all ]; then
    section "Build (required):"
    check_compiler
    check make "runs the Makefile (or build by hand: see docs/DEVDOCS.md)"
fi

if [ "$group" = helpers ] || [ "$group" = all ]; then
    section "Helpers (optional, tools/):"
    check python3 "runs librefish-img"
    check chafa "draws images in the terminal (librefish-img)"
    check less "pages long output (librefish-img)"
    check yq "YAML <-> JSON for data files (librefish-yaml; mikefarah's yq)"
fi

if [ "$group" = test ] || [ "$group" = all ]; then
    section "Tests (optional; missing ones are skipped):"
    check_sanitizers
    check python3 "JSON contract, word lists, image helper tests"
    check script "a pseudo-terminal for the image helper tests"
    check valgrind "memory checks in 'make stress'"
fi

if [ "$group" = docs ] || [ "$group" = all ]; then
    section "Docs (optional):"
    check pandoc "man and HTML pages from Markdown"
    check doxygen "developer documentation from the code comments"
    check groff "formats the PowerShell help (devdoc)"
fi

if [ "$group" = dev ] || [ "$group" = all ]; then
    section "Developer tools (optional; scripts/install-devtools.sh installs them):"
    check gcc "the main compiler for strict builds"
    check clang "second compiler, static analyzer"
    check gdb "debugger"
    check valgrind "memory checker"
    check cppcheck "static analysis"
    check clang-format "C code formatting (.clang-format)"
    check black "Python code formatting (pyproject.toml)"
    check flake8 "Python code checks (.flake8)"
    # (with 'all', the sanitizer line is already in the Tests section)
    [ "$group" = dev ] && check_sanitizers
fi

case "$group" in
    build|helpers|test|docs|dev|all) ;;
    *) echo "usage: $0 [build|helpers|test|docs|dev|all]" >&2; exit 2 ;;
esac

echo
if [ "$missing_required" -ne 0 ]; then
    echo "A required tool is missing: install it, then run make again."
    exit 1
fi
