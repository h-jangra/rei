[← rei docs](README.md)

# Troubleshooting

| Symptom | What to check |
|---|---|
| Nothing appears | Run `rei` in a terminal and read the output. Make sure no other bar or notification daemon is running |
| `git clone` says the folder exists | Clone into another folder: the checkout can live anywhere (the installer copies the runtime files to `~/.local/share/rei/runtime`). Your settings are in `~/.local/share/rei`, not in the checkout |
| No blur behind the bar | Check MangoWC layer rules and that the shell is running under MangoWC |
| A button does nothing | The tool it calls is probably not installed (see [Requirements](install.md#to-run)) |
| Binds do not work | Check for a duplicate key+mode in Tools > Keybinds or in `~/.config/mango/config.toml` |
| The commands print nothing | The shell is not running: `rei ping` should answer `pong` |
