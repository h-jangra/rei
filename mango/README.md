# MangoWC files

- The config templates live in [`installer/templates/mango/`](../installer/templates/mango/): the full TOML template
  `config.toml` (installed as `~/.config/mango/config.toml`; `@RUNTIME@` in it is replaced with the installed runtime
  folder, `~/.local/share/rei/runtime`, by the installer).
- The tags are the workspaces, `SUPER` is the main key, the terminal is `foot`.
- Its `exec_once` starts the user audio session (PipeWire, which starts WirePlumber and pipewire-pulse
  through the `pipewire.conf.d` examples the installer links) and the shell watchdog, so `wpctl` and `pactl`
  work at login.
- The shell talks to MangoWC through `mmsg` (tags, windows, focus, keyboard layout); Hyprland-only features
  (overview, cursor zoom, key-bind list) stay off. See [Connect MangoWC](../docs/install.md#install).
- **Settings → Mango** writes its own settings to `rei.toml` (gaps, master, borders from the palette, shadows,
  blur, animations, key repeat, keyboard layout, cursor size) through `scripts/mangoconf.py`. `config.toml` gets
  one `source` line for it, at the end of `[global]`, so the rei values win. Every change is checked with
  `mango -d -p` before it is kept and applied with `mmsg dispatch reload_config`. The Config section imports a
  Mango TOML file and exports a standalone `config.toml` with `rei.toml` applied. Window rules are edited from the
  Mango page's Rules section.
- The bar's workspace count is the shell's own setting (Bar → Workspaces), capped at `tag_num`.
- Volume and brightness keys call `wpctl` and `brightnessctl`.
