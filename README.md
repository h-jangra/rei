# rei

**A light, calm shell for MangoWC.** Small, fast, and out of your way: a bar, a launcher, a dock and a handful of tools, all native Wayland (layer-shell), in C++.

![Wayland](https://img.shields.io/badge/Wayland-layer--shell-4a9eff?style=flat-square)
![MangoWC](https://img.shields.io/badge/MangoWC-supported-7aa2f7?style=flat-square)
![C++](https://img.shields.io/badge/C%2B%2B-17-f34b7d?style=flat-square)
![License](https://img.shields.io/badge/license-GPL--3.0-blue?style=flat-square)

---

The name is a nod to [Rei Ayanami](https://en.wikipedia.org/wiki/Rei_Ayanami) (Neon Genesis Evangelion): quiet, minimal, present. It is also a small wordplay: **R** (as in Rust, read the other way) + **e** + **i** (from "vibe" -> Russian "вайб").

I wanted a shell that feels light and not cluttered. The project is still raw, but it is the one I use every day.

<p align="center">
  <img src="screenshots/1.png" alt="rei on MangoWC: bar, media player, weather, calendar and resources" width="100%">
</p>
<p align="center">
  <img src="screenshots/2.png" alt="the grid launcher" width="49%">
  <img src="screenshots/3.png" alt="tools and the screenshot tool" width="49%">
</p>
<p align="center">
  <img src="screenshots/4.png" alt="color picker and clipboard" width="49%">
  <img src="screenshots/5.png" alt="wallpapers and the control center" width="49%">
</p>
<p align="center">
  <img src="screenshots/6.png" alt="the game overlay, the magnifier and the notepad" width="100%">
</p>
<p align="center">
  <img src="screenshots/7.png" alt="control center" width="100%">
</p>

> **Pre-alpha.** The project changes quickly and things may break. Built for MangoWC (`mango`/`mmsg`); tested on Void Linux and developed on Arch/Void.

## What it is

- A bar that you can shape: place it on any side, split it, give it a notch or several islands, and put the modules in the order you like. [Details](docs/bar.md)
- A grid launcher with folders and search, a dock, notifications, and a control panel (volume, brightness, Wi-Fi, Bluetooth, power). [Launcher](docs/launcher.md) · [Control center](docs/control-center.md)
- A lock screen and a login screen. [Lock & login](docs/lock-screen.md)
- A desktop clock, live wallpapers (video and wallpaper engine), a game overlay, a clipboard, notes, a color picker and a screenshot tool. [More tools](docs/overview.md)
- Settings that apply right away. You rarely need to edit a config file by hand. [Settings](docs/configuration.md)
- Integration with MangoWC: tags/workspaces, window list, keyboard layout, rules and keybind editing through Mango config/`mmsg`. [MangoWC](mango/README.md)
- Color from your wallpaper (matugen). [Theming](docs/theming.md)

There is a lot more: workspaces with window icons, weather, a music player (MPRIS), a Pomodoro timer, OSD, a network speed widget, and some window animations. The full list is in the [overview](docs/overview.md).

## Install

On Arch Linux, Fedora and Void Linux the installer does everything (it asks before it changes anything, and moves your old configs to a backup, never deletes them). It sets up MangoWC with its config and dotfiles, and builds the shell:

```bash
git clone https://github.com/ayanami-rei/rei.git
cd rei
./install.sh
```

Log out and pick the **rei** session. To build by hand, see [docs/install.md](docs/install.md).

## Documentation

Start here: [docs/overview.md](docs/overview.md) (what the shell can do) and [docs/install.md](docs/install.md) (how to install it).

| | | |
|---|---|---|
| [Overview](docs/overview.md) | [Install](docs/install.md) | [Configuration](docs/configuration.md) |
| [The bar](docs/bar.md) | [The launcher](docs/launcher.md) | [The control center](docs/control-center.md) |
| [Theming](docs/theming.md) | [Keybinds](docs/keybinds.md) | [Commands (IPC)](docs/commands.md) |
| [Lock & login](docs/lock-screen.md) | [Troubleshooting](docs/troubleshooting.md) | [Tools](docs/tools.md) |

## Built with

- [Wayland](https://wayland.freedesktop.org/) and layer-shell — the display
- [Cairo](https://www.cairographics.org/) and [Pango](https://pango.gnome.org/) — drawing and text
- [PipeWire](https://pipewire.org/) — audio and screen capture
- [Material Symbols](https://fonts.google.com/icons) — icons

## Credits

- Inspired by [end-4's dots-hyprland](https://github.com/end-4/dots-hyprland) (illogical-impulse) and its Material look.
- AI note: parts of the code were written with help from Codex, Claude and Gemini. I read, learn and review along the way. It's not "vibe coded" - the goal is to understand the project.
- The login and lock screen use a photo of [Ternura](https://t.me/ternura199) as the default background — thank you for permission to use it.
- Dotfiles of the installer: based on end-4's dots-hyprland (GPL-3.0). More in [THIRD_PARTY.md](THIRD_PARTY.md).

## Screenshots

<details>
<summary>More screenshots</summary>
<br>
<p align="center"><img src="screenshots/1.png" width="100%"></p>
<p align="center"><img src="screenshots/2.png" width="100%"></p>
<p align="center"><img src="screenshots/3.png" width="100%"></p>
<p align="center"><img src="screenshots/4.png" width="100%"></p>
<p align="center"><img src="screenshots/5.png" width="100%"></p>
<p align="center"><img src="screenshots/6.png" width="100%"></p>
<p align="center"><img src="screenshots/7.png" width="100%"></p>
</details>

## License

[GPL-3.0](LICENSE)
