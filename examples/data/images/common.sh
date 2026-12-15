# common.sh - settings and helpers shared by the demo_*.sh image scripts.
# Sourced, not run. Each demo prints every librefish command before running
# it, so the output reads like a terminal session you can copy from.
#
# Settings (environment variables):
#   LIBREFISH  the librefish program (default: the one built in the project
#              root, else the one on your PATH)
#   DEMO_DB    the database the demos use (default: demo.db next to these
#              scripts; *.db is in .gitignore)

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
DATA="$ROOT/examples/data"
IMAGES="$HERE"
DEFAULT_DB="$HERE/demo.db"
DB="${DEMO_DB:-$DEFAULT_DB}"

if [ -z "${LIBREFISH:-}" ]; then
    if [ -x "$ROOT/librefish" ]; then
        LIBREFISH="$ROOT/librefish"
    else
        LIBREFISH="librefish"
    fi
fi

for tool in jq base64 "$LIBREFISH"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: '$tool' was not found" >&2
        exit 1
    fi
done

# Bold for the commands, dim for notes; plain when not a terminal
if [ -t 1 ]; then
    BOLD=$'\033[1m' DIM=$'\033[2m' RESET=$'\033[0m'
else
    BOLD="" DIM="" RESET=""
fi

# librefish on the demo database
lf() {
    "$LIBREFISH" -p "$DB" "$@"
}

# The arguments as you would type them: quoted when they hold a space
typed() {
    local out="" arg
    for arg in "$@"; do
        case "$arg" in
        *[[:space:]\'\"\$\*\?\;\&\|\<\>]*) out+=" '$arg'" ;;
        *) out+=" $arg" ;;
        esac
    done
    printf '%s' "${out# }"
}

# Prints a command the way you would type it, then runs it
run() {
    printf '\n%s$ librefish %s%s\n' "$BOLD" "$(typed "$@")" "$RESET"
    lf "$@"
}

# Same, for a command that is expected to fail: shows the error and goes on
run_fails() {
    printf '\n%s$ librefish %s%s   %s(expected to fail)%s\n' "$BOLD" "$(typed "$@")" "$RESET" "$DIM" "$RESET"
    if lf "$@"; then
        echo "!! that should have failed" >&2
    fi
}

# A heading for each step of a demo
step() {
    printf '\n%s==== %s ====%s\n' "$BOLD" "$*" "$RESET"
}

# A note under a step
note() {
    printf '%s# %s%s\n' "$DIM" "$*" "$RESET"
}

# Prints the JSON that is about to be sent, with long base64 shortened
show_json() {
    printf '%s' "$1" | jq '(.. | objects | select(has("base64")) | .base64) |= (.[0:40] + "... (" + (length | tostring) + " characters)")'
}

# Starts over with a new demo database holding the example fish
fresh_db() {
    if [ "$DB" = "$DEFAULT_DB" ]; then
        rm -f "$DEFAULT_DB"
    elif [ -e "$DB" ]; then
        echo "error: $DB exists; the demos only replace their own demo.db" >&2
        exit 1
    fi

    lf init >/dev/null
    # The gear bundle first: the fish name its rods, lures and baits
    lf import "$DATA/gear_bundle.json" >/dev/null
    for f in "$DATA"/fish/*.json; do
        lf fish import "$f" >/dev/null
    done

    note "new database $DB with the example fish from examples/data/fish/"
}

# Makes the demo database only when there is none yet
ensure_db() {
    if [ ! -e "$DB" ]; then
        fresh_db
    fi
}
