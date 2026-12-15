# bash completion for librefish                              -*- shell-script -*-
#
# Completes the global options, the commands and tables, each table's
# commands, each command's options, and the values that have a fixed list
# (--units, --help-more) or are files (--path, --output, --from, import).
#
# Install: 'make install' puts it in place; or copy it to
#   ~/.local/share/bash-completion/completions/librefish
# or load it in the current shell with:  source completions/librefish.bash
#
# Complete a file name ("files") or a program name ("commands"). The shell
# does this itself, which gets spaces, ~ and folders right.
_librefish_shell_names()
{
    _librefish_kind="$1"
    # zsh: _librefish reads the line above and does the rest
    [ -n "${_librefish_in_zsh:-}" ] && return

    COMPREPLY=()
    if [ "$1" = commands ]; then
        COMPREPLY=($(compgen -c -- "$cur"))
    elif ! compopt -o default 2>/dev/null; then
        # bash before 4.0 (macOS) has no compopt: plain names only
        local IFS=$'\n'
        COMPREPLY=($(compgen -f -- "$cur"))
    fi
}

_librefish_complete()
{
    local cur="${COMP_WORDS[COMP_CWORD]}"
    local prev="${COMP_WORDS[COMP_CWORD-1]}"
    _librefish_kind="words"
    COMPREPLY=()

    local global_opts="-h --help -p --path -c --color -n --no-color
        -N --include-null -D --debug -j --json -u --units -H --help-more
        -F --force -v --version"
    local commands="init list search import export meta check"
    local tables="fish rod lure bait family genus"
    local table_cmds="list search view add import modify delete export template"

    # 1. The value of the option just typed
    case "$prev" in
    -p | --path | -o | --output | -m | --from)
        _librefish_shell_names files
        return
        ;;
    -u | --units)
        COMPREPLY=($(compgen -W "metric imperial both" -- "$cur"))
        return
        ;;
    -H | --help-more)
        COMPREPLY=($(compgen -W "all tables fields" -- "$cur"))
        return
        ;;
    -e | --editor)
        _librefish_shell_names commands
        return
        ;;
    -f | --fields | -w | --where)
        # field names depend on the database: nothing to offer
        return
        ;;
    esac

    # 2. Find the command and the table command typed so far, skipping the
    #    options and the values of the options that take one
    local i=1 command="" table_cmd="" word
    while [ "$i" -lt "$COMP_CWORD" ]; do
        word="${COMP_WORDS[i]}"
        case "$word" in
        -p | --path | -u | --units | -H | --help-more | -o | --output | \
            -m | --from | -e | --editor | -f | --fields | -w | --where)
            i=$((i + 2))
            continue
            ;;
        -*)
            i=$((i + 1))
            continue
            ;;
        esac
        if [ -z "$command" ]; then
            command="$word"
        elif [ -z "$table_cmd" ]; then
            table_cmd="$word"
        fi
        i=$((i + 1))
    done

    # 3. Nothing typed yet: global options, commands and tables
    if [ -z "$command" ]; then
        if [[ "$cur" == -* ]]; then
            COMPREPLY=($(compgen -W "$global_opts" -- "$cur"))
        else
            COMPREPLY=($(compgen -W "$commands $tables" -- "$cur"))
        fi
        return
    fi

    # 4. A table: its commands first, then that command's options
    local opts=""
    case " $tables " in
    *" $command "*)
        if [ -z "$table_cmd" ]; then
            COMPREPLY=($(compgen -W "$table_cmds" -- "$cur"))
            return
        fi
        case "$table_cmd" in
        list) opts="-f --fields -w --where" ;;
        search) opts="-f --fields -G --disable-globbing" ;;
        view) opts="-I --include-images" ;;
        add) opts="-e --editor" ;;
        import) opts="--check" ;;
        modify) opts="-e --editor -m --from -I --include-images" ;;
        delete) opts="" ;;
        export) opts="-o --output --no-images -L --with-links" ;;
        template) opts="-o --output -E --edit -e --editor" ;;
        esac
        ;;
    *)
        # 5. A top-level command: its options
        case "$command" in
        search) opts="-G --disable-globbing" ;;
        import) opts="--check" ;;
        export) opts="-o --output --no-images" ;;
        esac
        ;;
    esac

    if [[ "$cur" == -* ]]; then
        COMPREPLY=($(compgen -W "-h --help $opts" -- "$cur"))
    elif [ "$table_cmd" = import ] || [ "$command" = import ]; then
        # import takes files (JSON); offer folders and every file
        _librefish_shell_names files
    fi
}

# (zsh's _librefish registers itself)
[ -n "${_librefish_in_zsh:-}" ] || complete -F _librefish_complete librefish
