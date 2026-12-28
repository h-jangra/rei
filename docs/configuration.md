[← rei docs](README.md)

# Configuration

Your settings live in `~/.local/share/rei/` (or `$XDG_DATA_HOME/rei/`), **not** in the project folder:

| Path | Holds |
|---|---|
| `config.json` | Every setting. Without it the shell uses its defaults |
| `themes/` | Your own themes |
| `actions/` | Your own launcher actions |

The folder is created the first time the shell runs. The shell's own installed files (assets, scripts) live in `runtime/` inside it and are replaced on update; everything outside `runtime/` is yours and is never touched.

You normally change it from Settings, but `set` does the same from a terminal:

```bash
rei "set barPosition top"
rei "set barStyle split"
rei "set fakeRounding 1"
rei config
```

Wallpapers are read from `~/Pictures/Wallpapers` by default (the wallpaper selector's Settings tab). The Mango page of Settings writes its own settings to `~/.config/mango/rei.toml`, which `config.toml` sources (validated with `mango -c -d -p`, then reloaded).

### Pattern wallpaper

**Pattern wallpaper** in the wallpaper selector's Settings generates the wallpaper instead of showing a picture: a solid background color with one of three styles, **Solid Color** (the background alone), **Sunflower spiral** (a golden-angle phyllotaxis spiral of dots) or **Penrose tiling** (an aperiodic P3 rhombus tiling). Opacity, spacing and mark size are adjustable, and the preview in the page follows the controls live. The same pattern is painted on the desktop, on the lock screen, and during wallpaper transitions.

### Score (Tools)

A page of football matches (21 leagues from ESPN's public scoreboard) with the chances of a statistical model of my own, a detail view for each match, the algorithm's picks with a track record of how they did, and a slip with a suggested parlay. The numbers are estimates, **not advice, and the page is for entertainment only**. It is off until you turn it on in the gear of the Tools window.

To price the picks with the real odds of a betting site and to reserve a booking code (nothing is bet), set **Settings > Services > Score > Odds provider** to the Altenar integration name of that site (many betting sites run on the Altenar engine). Without it the picks use the model's own prices, marked with `*`. The slip lives only while the Tools window is open.
