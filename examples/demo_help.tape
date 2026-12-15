# LibreFish demo tape: the help menus
#
# Run from this folder: vhs demo_help.tape
# Makes its own empty temporary database (-H tables and -H fields read one).

Output demo_help.gif

Require librefish
Require less

# Window and font settings
Set Shell          "bash"
Set FontFamily     "DejaVu Sans Mono"
Set FontSize       16
Set Width          1200
Set Height         840
Set Padding        20
Set Theme { "name": "Confluence", "background": "#12232A", "foreground": "#F4F3EE", "selection": "#40494A", "cursor": "#E08E3C", "black": "#40494A", "red": "#E8604F", "green": "#6B8E3D", "yellow": "#F2B640", "blue": "#1D6E78", "magenta": "#D987A8", "cyan": "#2E9AA6", "white": "#D6C29A", "brightBlack": "#7F8C8D", "brightRed": "#E8604F", "brightGreen": "#3FC27A", "brightYellow": "#E08E3C", "brightBlue": "#2E9AA6", "brightMagenta": "#D987A8", "brightCyan": "#5FBAC4", "brightWhite": "#F4F3EE" }
Set WindowBar      Colorful
Set WindowBarSize  28
Set BorderRadius   8
Set Framerate      24
Set PlaybackSpeed  1
Set TypingSpeed    35ms
Set CursorBlink    true

Hide
Type "export TERM=xterm-256color"
Enter
# Prompt in the accent color (VHS's own prompt is purple)
Type `PS1='\[\e[38;5;173m\]> \[\e[0m\]'`
Enter
# An empty database in a temporary folder
Type `DEMO_DIR="$(mktemp -d)"`
Enter
Type `export LIBREFISH_DB_PATH="$DEMO_DIR/fish.db"`
Enter
Type `librefish init`
Enter
Sleep 1s
Type "clear"
Enter
Show

# Demo start
# Main help menu
Type `librefish --help`
Sleep 500ms
Enter
Sleep 6s
Hide
Type "clear"
Enter
Show

# Every table in the database
Type `librefish -H tables`
Sleep 500ms
Enter
Sleep 3s
Hide
Type "clear"
Enter
Show

# Every field, its type and the words it accepts (long, so scroll through it)
Type `librefish --color -H fields | less -R`
Sleep 500ms
Enter
Sleep 3s
PageDown
Sleep 2500ms
PageDown
Sleep 2500ms
PageDown
Sleep 2500ms
Type "q"
Sleep 500ms
Hide
Type "clear"
Enter
Show

# The words single fields accept and what they mean
Type `librefish -H water_type`
Sleep 500ms
Enter
Sleep 3s
Type `librefish -H diet`
Sleep 500ms
Enter
Sleep 3s
Type `librefish -H lure_type`
Sleep 500ms
Enter
Sleep 4s
Hide
Type "clear"
Enter
Show

# Pause before loop
Sleep 1s

# Remove the temporary folder
Hide
Type `cd / && rm -r "${DEMO_DIR:?}"`
Enter
Sleep 500ms
