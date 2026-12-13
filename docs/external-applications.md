# External applications Rei starts

Rei is one shell made of several programs, and it starts other programs for the jobs a
desktop cannot do alone: playing sound, taking a screenshot, opening a file in its app.
This page lists them, where they are started, and whether Rei needs them.

**How this list was made.** The source was searched for every launch site (`execvp`,
`execl`, `posix_spawn`, `system`, `popen`, and the project's own helpers `runDetached`,
`spawn`, `spawnDetached`, `trRunSync`, `Proc::start`) and for programs named inside shell
command strings. Words that only appear as text (package names in the Software store,
syntax highlighting tables, comments) were left out. Every entry below was found in a
command that is actually run.

Most programs are started through `bash -c` or `sh -c`, so the program name lives inside
a string. The table gives the file where it is started.

## The programs Rei itself ships

These are not external dependencies: they are built from this repository and installed
together.

`rei`, `rei-settings`, `rei-tools`, `rei-files`, `rei-text`, `rei-images`, `rei-calculator`,
`rei-disks`, `rei-disks-write`, `rei-viewer`, `rei-videos`, `rei-player`, `rei-software`,
`rei-lock`, `rei-greet`, `rei-portal-filechooser`

They start each other: the bar starts the Tools window, Files is the file dialog of the
other programs (`rei-files --pick`), the disk manager starts its writer as root, and the
portal service starts Files for other applications.

## Core: almost every desktop has these

| Application | Executable | Used for | Started in | Needed? |
|---|---|---|---|---|
| Bash | `bash` | Runs the shell command strings | `src/parts/02_layout_data.inc` (`runDetachedArgs`) and many pages | Yes for those features |
| POSIX shell | `sh` | Small scripts and pipelines | `src/tools/*.inc`, `src/settings.cpp` | Yes for those features |
| Python | `python3` | The helper scripts (`scripts/system_session.py`, `scripts/mangoconf.py`, wallpaper scripts) | `src/parts/*.inc`, `src/settings.cpp` | Yes for those features |
| Polkit exec | `pkexec` | Runs a command as root after the polkit prompt | `src/disks/bootrun.h`, phone share firewall, Software store | Yes for privileged actions |
| Notifications | `notify-send` | Desktop notifications (screenshots, power, updates) | `src/parts/03_resources.inc`, `05_icons_tray_quick.inc`, `08b_capture.inc` | Needed for those notifications |
| Open with the default app | `xdg-open` | Opens a folder, file or link in its application | `src/parts/08_shapes_selector.inc`, `09_launcher.inc`, `14x_drives.inc`, Files preview | Recommended |
| Clipboard copy | `wl-copy` | Puts text or an image on the clipboard | `src/clipboard.h`, `src/tools/notes_store.inc`, `src/tools/page_phone.inc` | Needed to copy |
| Clipboard paste | `wl-paste` | Reads the clipboard | `src/clipboard.h`, `src/tools/notes_store.inc`, `src/tools/page_autostart.inc` | Needed to paste |

## Audio and media

| Application | Executable | Used for | Started in | Needed? |
|---|---|---|---|---|
| PulseAudio control | `pactl` | Volume, audio devices, microphone | `src/parts/05_icons_tray_quick.inc`, `14p_audio_menu.inc`, `02_layout_data.inc` | Needed with PipeWire/PulseAudio |
| WirePlumber control | `wpctl` | Volume and mute | `src/parts/05_icons_tray_quick.inc`, `10_power_control.inc`, `14y_game_overlay.inc` | Same |
| Media control | `playerctl` | Play/pause/next of the media player | `src/parts/13_media_panel.inc`, `02_layout_data.inc`, `src/lock.cpp` | Optional |
| Audio visualizer | `cava` | The visualizer widget | `src/parts/13_media_panel.inc` | Optional |
| Sound playback | `pw-play` | The timer sound | `src/parts/14u_timers.inc` | Optional |
| Video and audio | `ffmpeg`, `ffprobe` | Previews, thumbnails and exports (Video Editor, Files, wallpaper, capture) | `src/tools/page_video.inc`, `src/files/*`, `src/parts/05_icons_tray_quick.inc` | Optional per feature |
| Video player | `mpv` | Video previews in the Video Editor | `src/tools/page_video.inc` | Optional |
| Downloader | `yt-dlp` | Downloads in Player | `src/player/download.h`, `player.cpp` | Optional |

## Screenshots, recording and images

| Application | Executable | Used for | Started in | Needed? |
|---|---|---|---|---|
| Screenshot | `grim` | Screenshots when the compositor has no capture protocol | `src/parts/08b_capture.inc` | Optional |
| Screen recorder | `wf-recorder` | Recording | `src/parts/05_icons_tray_quick.inc` | Optional |
| Color picker | `hyprpicker` | Picking a color from the screen | `src/parts/05_icons_tray_quick.inc` | Optional |
| Typing | `wtype` | The on-screen keyboard types into the focused window | `src/parts/14v_osk.inc` | Optional |
| ImageMagick | `magick` | Image conversion and thumbnails | `src/tools/converter_job.inc`, `src/files/convert.h`, `09_launcher.inc` | Optional |
| PDF pages | `pdftocairo` | PDF thumbnails | `src/files/*` | Optional |

## Files, archives and disks

| Application | Executable | Used for | Started in | Needed? |
|---|---|---|---|---|
| Archives | `tar`, `7z`, `zip`, `xz` | Making and opening archives in Files | `src/files/convert.h`, `src/files/model.h` | Optional |
| Git | `git` | The git panel of Files, the Software store | `src/files/git.h`, `src/software/ui.h` | Optional |
| File search | `fd` | Finding files in the launcher | `src/parts/09_launcher.inc` | Optional |
| JSON | `jq` | Small scripts of capture and compositor code | `src/parts/08b_capture.inc`, `13c_compositor.inc` | Optional |
| Block devices | `lsblk`, `udisksctl` | Disk Manager and the drives popup | `src/disks/bootwrite.cpp`, `src/parts/14x_drives.inc` | Optional |
| GIO | `gio`, `gsettings` | Icon themes, autostart entries | `src/icontheme.h`, `src/tools/icon_theme.inc` | Optional |

## Network, power and system

| Application | Executable | Used for | Started in | Needed? |
|---|---|---|---|---|
| HTTP | `curl` | Weather, lyrics, currency rates, updates | `src/lock.cpp`, `src/parts/02_layout_data.inc`, `src/tools/page_units.inc` | Optional |
| PCI info | `lspci` | The GPU row of the Task Manager | `src/tools/page_tasks_perf.inc` | Optional |
| NVIDIA | `nvidia-smi` | The GPU row | `src/tools/page_tasks_perf.inc` | Optional |
| Power | `upower`, `powerprofilesctl` | Battery and power profiles | `src/tools/page_power.inc` | Optional |
| Night light | `wlsunset` | The warm screen at night | `src/parts/10_power_control.inc` | Optional |
| Session | `loginctl`, `busctl` | Login screen, resource queries | `src/greet.cpp`, `src/parts/03_resources.inc` | Optional |
| Network settings | `nm-connection-editor` | The network settings button | `src/parts/10d_cc_radios.inc` | Optional |

## The compositor's own tools

Only the tools of the compositor that is running are used.

| Compositor | Executable | Used for | Started in |
|---|---|---|---|
| Hyprland | `hyprctl` | Settings, capture, media, workspaces | `src/parts/13c_compositor.inc`, `src/settings.cpp` |
| sway | `swaymsg` | Same | `src/parts/13c_compositor.inc`, `src/greet.cpp` |
| niri | `niri` | Same | `src/parts/13c_compositor.inc`, `src/settings.cpp` |
| mango | `mmsg` | Same | `src/parts/13c_compositor.inc`, `src/parts/16_registry_ipc.inc` |
| Wallpaper | `swww`/`awww`, `hyprpaper`, `mpvpaper`, `swaybg` | Setting the wallpaper on each compositor | `src/parts/07_wallpaper_bars.inc`, `13c_compositor.inc` |

## Chosen by configuration

| What | Where it is set | Default |
|---|---|---|
| Terminal ("Open in terminal" and the like) | `terminal` in `config.json` | `kitty` |
| Browser and other default apps | The desktop's `xdg-open` / mime settings | The system default |
| Preferred music player | `preferredPlayer` in `config.json` | Detected |

No program is hardcoded to Kitty: the terminal is a configuration value, and any terminal
can be set.

## File dialogs

The shell has its own file dialog: the Files app in `--pick` mode
(`rei-files --pick [--dir] [--save NAME] [--multiple] [--title T] [--filter "*.md;*.txt"] [folder]`).
Every window uses it (Tools pages, Phone Share, Video, Images, Viewer, Disks, Player,
Settings widgets) and so do the portal service and Files itself. The only remaining
`zenity` use is the text editor's fallback, for when the Files picker cannot start.

## Summary

- **Required to build:** the libraries in `meson.build` (see `docs/ponytail-audit.md`).
- **Needed at run time for the core desktop:** a compositor, `bash`/`sh`, `python3`
  (for the helper scripts), `wl-copy`/`wl-paste`, `notify-send`, `xdg-open`, and
  PipeWire tools (`pactl`/`wpctl`) if sound is used.
- **Everything else is optional:** each feature says what it needs, and the rest of the
  shell keeps working without it.
