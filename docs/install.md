# Install

## You need

- A Wayland session with **MangoWC** (`mangowm` on Arch, `mangowc` on Void/Fedora package names may vary; the session binary is `mango`).
- `mmsg` available in PATH (used for tags/windows/keyboard layout/config reload).
- On Arch Linux, Fedora or Void Linux the installer below can pull the rest.

## Automatic (Arch / Fedora / Void)

The installer picks `pacman`, `dnf` or `xbps-install` by what it finds. On Fedora, MangoWC (`mangowm`) comes from the `kaleedtc/mangowm` COPR (asked about first) and Nerd fonts are downloaded from their project.

```bash
git clone https://github.com/ayanami-rei/rei.git
cd rei
./install.sh
```

It installs the packages, sets up MangoWC with its config and dotfiles, and builds the shell. Existing files it replaces are kept next to themselves as `.bak-<date>` backups, never deleted. Details and options: [installer/README.md](../installer/README.md).

## Manual

The checkout can live anywhere: the shell's runtime files are copied out of it.

```bash
git clone https://github.com/ayanami-rei/rei.git
cd rei
```

<details>
<summary><b>1. Packages</b></summary>

**Arch Linux.** AUR helpers (paru, yay) work too.

```bash
sudo pacman -S --needed \
  base-devel meson ninja pkgconf git \
  wayland wayland-protocols wlroots0.19 xorg-xwayland libxkbcommon \
  cairo pango gdk-pixbuf2 librsvg libwebp libjxl libheif lcms2 \
  pipewire wireplumber playerctl polkit \
  grim slurp wf-recorder jq \
  libqalculate \
  noto-fonts ttf-jetbrains-mono ttf-jetbrains-mono-nerd ttf-nerd-fonts-symbols-mono \
  papirus-icon-theme
```

`grimblast` is in the AUR. MangoWC (`mangowm`) is in the AUR as well.

**Void Linux.**

```bash
sudo xbps-install -S \
  base-devel meson ninja pkg-config git \
  wayland-devel wayland-protocols wlroots0.19-devel xorg-server-xwayland libxkbcommon-devel \
  cairo-devel pango-devel gdk-pixbuf-devel librsvg-devel libwebp-devel libjxl-devel libheif-devel lcms2-devel \
  pipewire wireplumber playerctl polkit \
  grim slurp jq \
  noto-fonts-ttf papirus-icon-theme
```

On Void, replace the Arch font/icon package names with the Void equivalents you use; Papirus is the icon theme. MangoWC package name is `mangowc`.

**For the whole feature set** (each one is optional):

```bash
sudo pacman -S --needed \
  networkmanager bluez bluez-utils brightnessctl power-profiles-daemon upower ddcutil \
  imagemagick ffmpeg yt-dlp xdg-desktop-portal xdg-desktop-portal-wlr xdg-desktop-portal-gtk \
  cliphist wl-clip-persist \
  tesseract tesseract-data-eng tesseract-data-rus translate-shell \
  zsh starship fastfetch btop foot rofi mpv mpvpaper xdg-terminal-exec
```

`mpvpaper` is in the AUR. On Void the package names differ slightly (`bluez`, `NetworkManager`, `power-profiles-daemon`, `xdg-desktop-portal-wlr`, `xdg-desktop-portal-gtk`).

</details>

<details>
<summary><b>2. MangoWC config</b></summary>

Add REI's MangoWC config to your Mango config. Install the runtime files first, then copy the template (filling in where they landed):

```bash
scripts/install-runtime.sh
mkdir -p ~/.config/mango
sed "s|@RUNTIME@|${XDG_DATA_HOME:-$HOME/.local/share}/rei/runtime|" \
    installer/templates/mango/config.toml > ~/.config/mango/config.toml   # or merge with your config
```

If you keep your own config, make sure it includes the REI binds/rules you need and starts the shell:

```toml
exec_once = ["/home/you/.local/share/rei/runtime/scripts/watchdog.sh"]
```

The shell reads tags, windows and the keyboard layout with `mmsg`; keybind/rule editing in Settings writes Mango config blocks and reloads with `mmsg dispatch reload_config` after validation (`mango -c <file> -d -p`).

Machine-specific settings should live in your own Mango config files; keep backups before experimenting.

</details>

<details>
<summary><b>3. Optional helpers</b></summary>

```bash
sudo pacman -S --needed matugen          # color from the wallpaper
sudo pacman -S --needed gpu-screen-recorder  # game replay buffer (AUR)
```

`installer/greetd/` contains the optional greetd greeter (`rei-greet`). See [installer/greetd/README.md](../installer/greetd/README.md).

</details>

<details>
<summary><b>4. Build</b></summary>

```bash
meson setup build
ninja -C build
```

Rebuild after an update: `ninja -C build`. `build/` is local build output and is not part of the release source.

</details>

<details>
<summary><b>5. Run</b></summary>

Once MangoWC loads the config that starts REI, the shell starts with the session.

By hand, from the checkout:

```bash
./build/rei
```

Or, once installed, in the background:

```bash
rei run
```

Optional services (a notification if an update is available, and the game replay buffer) are user units in [`systemd/user/`](../systemd/user/).

</details>

## Notes

- Stop any other bar, notification daemon or wallpaper tool first (waybar, mako, swaync, swww, Quickshell...). REI owns the notification service, the tray and the wallpaper. Do not run another polkit agent at the same time.
- Multi-monitor works (a bar per screen). Per-monitor wallpaper/widget layout is configured in settings.
- Stuck after a bad config: the Mango config is a file you can edit from a TTY (`Ctrl+Alt+F2`) or by restoring a backup. REI keeps a settings backup at `~/.local/state/rei/mango-baseline` before it edits Mango key/rule sections.
