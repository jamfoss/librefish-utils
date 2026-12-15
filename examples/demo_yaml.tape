# LibreFish demo tape: librefish-yaml
#
# Run from this folder: vhs demo_yaml.tape
#
# Needs Mike Farah's yq. Works in a temporary folder with its own empty
# database, so no real files are changed.

Output demo_yaml.gif

Require librefish
Require librefish-yaml
Require yq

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
# Work in a temporary folder
Type `DEMO_DIR="$(mktemp -d)"`
Enter
Type `cd "$DEMO_DIR"`
Enter
Type `mkdir -p data/fish/centrarchidae`
Enter
# An empty database for the import step
Type `export LIBREFISH_DB_PATH="$DEMO_DIR/my_fish.db"`
Enter
Type `librefish init`
Enter
Sleep 1s
Type "clear"
Enter
Show

# Demo start
# Start a new fish: every field is there, with a comment on what goes in it
Type `librefish-yaml template fish > data/fish/centrarchidae/lepomis_auritus.yaml`
Sleep 500ms
Enter
Sleep 1s
Type `head -n 25 data/fish/centrarchidae/lepomis_auritus.yaml`
Sleep 500ms
Enter
Sleep 5s
Hide
Type "clear"
Enter
Show

# Fill in the two required fields, then check the file
Type `yq -i '.scientific_name = "Lepomis auritus" | .common_name = "Redbreast Sunfish"' data/fish/centrarchidae/lepomis_auritus.yaml`
Sleep 500ms
Enter
Sleep 1s
Type `librefish-yaml check data/fish/centrarchidae/lepomis_auritus.yaml`
Sleep 500ms
Enter
Sleep 3s
Hide
Type "clear"
Enter
Show

# Import a YAML file directly
Type `librefish-yaml to-json data/fish/centrarchidae/lepomis_auritus.yaml | librefish fish import -`
Sleep 500ms
Enter
Sleep 2s
Type `librefish fish list`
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
