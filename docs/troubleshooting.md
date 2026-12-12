[← rei docs](README.md)

# Troubleshooting

| Symptom | What to check |
|---|---|
| Nothing appears | Run `~/.config/rei/build/rei` in a terminal and read the output. Make sure no other bar or notification daemon is running |
| `git clone` says the folder exists | The shell is already there: use `rei update`, or `rm -rf ~/.config/rei` first (your settings are in `~/.local/share/rei`, not in that folder) |
| No blur behind the bar | Check that the layer rules from `hyprland/rei.lua` loaded: `hyprctl layers`, then `hyprctl reload` |
| A button does nothing | The tool it calls is probably not installed (see [Requirements](install.md#to-run)) |
| Binds do not work | Another bind may use the same keys; Hyprland runs every bind on a key. Check Tools > Keybinds |
| The commands print nothing | The shell is not running: `rei ping` should answer `pong` |
