# rei

A MangoWC-only Wayland desktop shell for Void Linux, written in C++20 using native Wayland (`wlr-layer-shell`), Cairo, and Pango.

Forked from [end4pC](https://github.com/pctrade/end4pC), rei has evolved into an independent project with its own design, features, and implementation.

## Features

- Configurable bar (any edge, split, notch, or island layouts; custom module order and styles)
- App launcher with search and grid view
- Control center (audio, brightness, Wi-Fi, Bluetooth, power)
- Notifications, OSD, and polkit authentication agent
- Lock screen (`rei-lock`) and greetd greeter (`rei-greet`)
- Wallpaper picker with transitions and generated pattern wallpapers
- Live theming from wallpapers via `matugen`
- MangoWC integration (tags/workspaces, window list, keyboard layouts, config/keybind management via `mmsg` and `config.toml`)
- Built-in desktop widgets and utilities (clipboard, screenshots, recording, color picker, QR share, OCR, drives)
- Optional companion apps (`player`, `files`, `text`, `images`, `calculator`, `viewer`, `videos`, `software`)
- Live configuration UI (`rei-settings`) and IPC commands

## Dependencies

Target platform: **Void Linux** running **MangoWC** (`mangowc`, `mmsg`).

### Build

- `meson`, `ninja`, `gcc`, `pkg-config`
- `wayland-devel`, `wayland-protocols`
- `cairo-devel`, `pango-devel`, `gdk-pixbuf-devel`, `librsvg-devel`, `fontconfig-devel`
- `libxkbcommon-devel`, `pam-devel`, `elogind-devel`, `libglib-devel`, `libglvnd-devel`, `eudev-libudev-devel`

### Runtime

- `mangowc`, `dbus`, `elogind`, `polkit`, `greetd`, `xdg-desktop-portal`, `mesa-dri`
- `pipewire`, `wireplumber`, `pulseaudio-utils`, `NetworkManager`, `bluez`, `upower`, `power-profiles-daemon`
- `matugen`, `python3`, `foot`, `tmux`, `ncurses-term`, `grim`, `slurp`, `wl-clipboard`, `cliphist`, `libnotify`, `brightnessctl`, `playerctl`, `jq`
- `wf-recorder`, `tesseract-ocr`, `tesseract-ocr-eng`, `udisks2`, `fd`, `ImageMagick`, `ffmpeg6`, `gnome-keyring`, `libsecret`, `curl`, `xtools`

The full package list is in [installer/packages/xbps.txt](installer/packages/xbps.txt).

## Install

### Automated (Void Linux)

```bash
git clone https://github.com/h-jangra/rei.git
cd rei
./install.sh
```

Log out and select the **rei** session.

### Manual build

```bash
make build           # builds shell and default companion apps
make build APPS=none # builds shell only
make test            # runs meson test suite
make install         # installs to /usr/local
```

See [docs/](docs/) for configuration, IPC, and troubleshooting details.

## License

Rei is licensed under the [GNU General Public License v3.0](LICENSE).

Originally forked from [end4pC](https://github.com/pctrade/end4pC).
See [THIRD_PARTY.md](THIRD_PARTY.md) for third-party attributions.
