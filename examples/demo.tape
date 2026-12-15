# LibreFish demo tape

Output demo.gif

# Window and font settings
Set Shell          "bash"
Set FontFamily    "DejaVu Sans Mono"
#Set FontFamily     "DejaVuSansM Nerd Font"
Set FontSize       20
Set Width          900
Set Height         560
Set Padding        20
Set Theme { "name": "Confluence", "background": "#12232A", "foreground": "#F4F3EE", "selection": "#40494A", "cursor": "#E08E3C", "black": "#40494A", "red": "#E8604F", "green": "#6B8E3D", "yellow": "#F2B640", "blue": "#1D6E78", "magenta": "#D987A8", "cyan": "#2E9AA6", "white": "#D6C29A", "brightBlack": "#7F8C8D", "brightRed": "#E8604F", "brightGreen": "#3FC27A", "brightYellow": "#E08E3C", "brightBlue": "#2E9AA6", "brightMagenta": "#D987A8", "brightCyan": "#5FBAC4", "brightWhite": "#F4F3EE" }
Set WindowBar      Colorful
Set WindowBarSize  28
Set BorderRadius   8
Set Framerate      24
Set PlaybackSpeed  1
Set WindowBar Colorful
Set CursorBlink true

Hide
Type "export TERM=xterm-256color"
Enter
# Prompt in the accent color (VHS's own prompt is purple)
Type `PS1='\[\e[38;5;173m\]> \[\e[0m\]'`
Enter
Type clear
Enter
Show

# Demo start
# Display default output
Type "librefish fish list"
Sleep 500ms
Enter
Sleep 5s
Hide
Type "clear"
Enter
Show

# Search using a keyword
Type "librefish search '*Ba*'"
Sleep 500ms
Enter
Sleep 4s
Hide
Type "clear"
Enter
Show

# View an entry
Type "librefish --color fish view 4 2> /dev/null | head -n 15"
Sleep 400ms
Enter
Sleep 5s
Hide
Type "clear"
Enter
Show

# List all entries of an entity
Type "librefish bait list"
Sleep 500ms
Enter
Sleep 4s
Hide
Type "clear"
Enter
Show

# Export data to JSON format
Type "librefish lure export 11 | jq ."
Sleep 500ms
Enter
Sleep 3s
Hide
Type "clear"
Enter
Show

# Pause before loop
Sleep 1s
