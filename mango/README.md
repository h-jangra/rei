# MangoWC files

- The config templates live in [`installer/templates/mango/`](../installer/templates/mango/): the full TOML template
  `config.toml` (installed as `~/.config/mango/config.toml`; it sources `rei.conf`, which the installer writes next to
  it with the one line that starts the shell) and the minimal `config.conf` fallback. `@HOME@` in them is replaced with
  your home folder by the installer. `tools/sync-installer-templates.sh` refreshes the TOML template from
  `~/.config/mango/config.toml` of the machine that makes the package.
- The tags are the workspaces, `SUPER` is the main key, the terminal is `foot`.
- `rei.conf` also starts the user audio session (`scripts/session-audio.sh`: PipeWire, then WirePlumber, then
  the PulseAudio compatibility socket) before the shell, so `wpctl` and `pactl` work at login.
- The shell talks to MangoWC through `mmsg` (tags, windows, focus, keyboard layout); Hyprland-only features
  (overview, cursor zoom, key-bind list) stay off. See [Connect MangoWC](../docs/install.md#install).
- **Settings → Mango** edits the running config directly (gaps, master, borders from the palette, shadows, blur,
  animations, key repeat, keyboard layout, cursor size) through `scripts/mangoconf.py`: every change is checked
  with `mango -d -p` before it is kept and applied with `mmsg dispatch reload_config`. The config as it was before
  the first change is kept in `~/.local/state/rei/mango-baseline`; the page's Reset puts it back. Window rules
  are not on the page (edit `[[rule.window_rule]]` in the config by hand).
- The bar's workspace count is the shell's own setting (Bar → Workspaces), capped at `tag_num`.
- Volume and brightness keys call `wpctl` and `brightnessctl`.
