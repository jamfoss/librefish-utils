#!/usr/bin/env bash
# run_completions.sh - checks completions/librefish.bash against the
# program's own help: every option of every command must complete, and
# nothing that the program does not have. Fails when the two drift apart
# (a new option or command added to the program but not to the script).
#
# Usage: tests/tools/run_completions.sh [librefish binary]  (default ./librefish)
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
BIN="${1:-$ROOT/librefish}"
BAD=0
[ -x "$BIN" ] || { echo "no librefish binary at $BIN"; exit 2; }

# shellcheck source=/dev/null
source "$ROOT/completions/librefish.bash"

# What completes after the words given (the last word is being typed)
complete_words() {
    COMP_WORDS=("$@")
    COMP_CWORD=$((${#COMP_WORDS[@]} - 1))
    COMPREPLY=()
    _librefish_complete
    printf '%s\n' "${COMPREPLY[@]}" | sort -u | tr '\n' ' '
}

# The long options a help page lists (the option list, not the examples)
help_options() {
    "$BIN" "$@" --help 2>&1 | grep -oE '^ +(-[A-Za-z], )?--[a-z-]+' |
        grep -oE -- '--[a-z-]+' | sort -u | tr '\n' ' '
}

# The commands a help page lists under "Commands:"
help_commands() {
    "$BIN" "$@" --help 2>&1 | sed -n '/^Commands:/,/^$/p' |
        awk 'NR > 1 && NF { print $1 }' | sort -u | tr '\n' ' '
}

compare() {
    local what="$1" want="$2" got="$3"
    if [ "$want" = "$got" ]; then
        printf 'PASS  %s\n' "$what"
    else
        printf 'FAIL  %s\n      help:       %s\n      completes:  %s\n' \
            "$what" "$want" "$got"
        BAD=$((BAD + 1))
    fi
}

longs() { tr ' ' '\n' | grep -- '^--' | sort -u | tr '\n' ' '; }

compare "global options" "$(help_options)" "$(complete_words librefish -- | longs)"
compare "commands and tables" "$(help_commands)" \
    "$(complete_words librefish '' | tr ' ' '\n' | grep . | sort -u | tr '\n' ' ')"

for command in init list search import export meta check; do
    compare "$command options" "$(help_options "$command")" \
        "$(complete_words librefish "$command" -- | longs)"
done

for table in fish rod lure bait family genus; do
    compare "$table commands" "$(help_commands "$table")" \
        "$(complete_words librefish "$table" '' | tr ' ' '\n' | grep . | sort -u | tr '\n' ' ')"
    for command in list search view add import modify delete export template; do
        want="$(help_options "$table" "$command")"
        compare "$table $command options" "$want" \
            "$(complete_words librefish "$table" "$command" -- | longs)"
    done
done

[ "$BAD" -eq 0 ] && echo "ALL PASSED" || echo "$BAD FAILED"
exit $((BAD > 0))
