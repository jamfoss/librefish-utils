# LibreFish demo tape: advanced examples from the README
#
# Run from this folder, with LIBREFISH_DB_PATH set to a built database:
#   LIBREFISH_DB_PATH="$HOME/fish.db" vhs demo_advanced.tape
#
# Works on a temporary copy, so the real database is never changed.

Output demo_advanced.gif

Require librefish
Require jq

# Window and font settings
Set Shell          "bash"
Set FontFamily     "DejaVu Sans Mono"
Set FontSize       18
Set Width          1200
Set Height         800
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
# Copy the database into a temporary folder and work there
Type `DEMO_DIR="$(mktemp -d)"`
Enter
Type `cp "$LIBREFISH_DB_PATH" "$DEMO_DIR/fish.db"`
Enter
Type `export LIBREFISH_DB_PATH="$DEMO_DIR/fish.db"`
Enter
Type `cd "$DEMO_DIR"`
Enter
Sleep 1s
Type "clear"
Enter
Show

# Demo start
# Filter by several conditions and choose the fields to show
Type `librefish fish list --where water_type=freshwater --where 'depth_max>5' --fields id,common_name,depth_max`
Sleep 500ms
Enter
Sleep 5s
Hide
Type "clear"
Enter
Show

# List the fish that are active this month
Type `librefish fish list --where active_months=$(date +%-m)`
Sleep 500ms
Enter
Sleep 4s
Hide
Type "clear"
Enter
Show

# Change one field without opening an editor
Type `echo '{"rarity": 4}' | librefish fish modify 3 --from -`
Sleep 500ms
Enter
Sleep 2s
Type `librefish fish list --where rarity=4 --fields id,common_name,rarity`
Sleep 500ms
Enter
Sleep 3s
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
