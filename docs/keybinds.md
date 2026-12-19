[← rei docs](README.md)

# Keybinds

| Keys | Action |
|---|---|
| `SUPER` (tap) | Launcher |
| `SUPER + W` | Wallpaper selector |
| `SUPER + P` | Power menu |
| `SUPER + L` | Lock screen |
| `SUPER + R` | Restart the shell |
| `SUPER + M` | Media player |
| `SUPER + Escape` | Settings |
| `SUPER + /` | Tools |
| `SUPER + SHIFT + S` | Screenshot (region, with annotations) |
| `SUPER + O` | Overview (MangoWC) |
| `ALT + Tab` / `ALT + SHIFT + Tab` | Window switcher (let go of Alt to pick) |
| Brightness keys | Brightness, with the on-screen bar |

That is only a taste: there are about a hundred binds (windows, workspaces, volume, media, apps...) and **all of them are yours to change**.

For example, to bind `SUPER + B` to the bar toggle, add a bind with the command `rei "bar toggle"` (quote it: only the first word reaches the shell without quotes).

Open **Tools > Keybinds** (`SUPER + /`): search them, turn any on or off, edit or delete them, add new ones. To add one you press the shortcut itself and pick what it does. Two binds on the same keys in the same mode are flagged. Every change is validated and saved to MangoWC's config, then MangoWC reloads; delete has an undo and restore brings the saved baseline back.

**Run a command** also offers **Choose an app**. Search your installed apps, select one, and save the keybind. The command field stays editable so you can still enter your own command.

The binds live in your MangoWC config (`~/.config/mango/config.toml`) as `[bind.*]` tables. Edit them in **Settings > Mango** (Keybinds editor) or by hand; REI validates with `mango -c -d -p` before saving and reloads with `mmsg dispatch reload_config`. The repo template is `installer/templates/mango/config.toml`.
