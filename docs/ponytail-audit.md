# Audit and cleanup

What was read: the whole repository, with a deep pass on `src/`, `meson.build`, the
installer and the scripts. The assumed load is one person on a desktop: a shell process
drawing a bar and a few windows, plus the separate apps started now and then.

Companion page: [External applications](external-applications.md), every program Rei
starts, where and why.

## What was removed

### Localization (i18n)

The shell no longer has a translation layer. The English text is the text.

- Deleted `src/i18n.h` (the catalog loader and the `pango_layout_set_text` interception).
- Deleted `assets/i18n/en.json` (the catalog of 2911 texts) and `tools/i18n-extract.py`.
- Deleted `docs/languages.md` and its links in `README.md`, `docs/README.md` and
  `docs/configuration.md`.
- Replaced 640 calls `i18n::tr("...")` with the text itself, in every program.
- Replaced 6 date formats `i18n::strftime` with `std::strftime` (the C library, same
  signature, following the process locale).
- Removed 14 catalog loads (`i18n::load`) and the `language` value read for them, from the
  shell, Settings, the lock screen and 9 apps.
- Removed the language from the configuration: the `language` field, its parser and
  validator (`validLanguage`), its writer, the Settings row, the translation editor
  (`openTranslation`) and the `i18n` folder in the legacy config migration.
- Removed `"language": "en"` from `assets/default-config.json`.
- The OCR language of screenshots now comes from `$LANG`, the only language left.
- A user's `language` key in their config file is simply ignored; no data is deleted.

## Dependencies

Libraries linked into Rei's programs, from `meson.build`.

| Dependency | Where | Class | Notes |
|---|---|---|---|
| `wayland-client` | every window | Required | The compositor talks through it |
| `pangocairo`, `pangoft2`, `fontconfig` | every window | Required | Text |
| `gdk-pixbuf-2.0`, `librsvg-2.0` | every window | Required | Icons (SVG) and images |
| `xkbcommon` | shell, tools, greet | Required | Keys |
| `threads` | shell, tools, player | Required | Background work |
| `libsystemd` (sd-bus) | shell, player | Required | D-Bus: notifications, tray, polkit, MPRIS |
| `pam` | lock screen | Required for lock | Login |
| `libudev` | shell | Optional | Device info; the build works without it |
| `egl`, `glesv2`, `wayland-egl` | shell | Optional | GPU wallpaper transitions; software without them |
| `gio-2.0` | Files, Tools | Required for those | Desktop integration, D-Bus portal calls |
| `libpipewire-0.3`, `libavformat`, `libavcodec`, `libavutil`, `libswresample`, `taglib` | Player | Optional | Player is not built without them |
| `poppler-glib` | Viewer | Optional | Viewer is not built without it |
| `mpv` | Videos | Optional | Videos is not built without it |
| `libjxl` | Software | Optional | JPEG XL covers |

`meson_options.txt` decides which of the separate programs are built (`apps`). The
installer asks which ones to install.

Not dependencies, but shipped with the build: the Wayland protocol XML files (the
vendored `protocols/wlr-layer-shell-unstable-v1.xml` is used only when the system has no
`wlr-protocols`), the fonts and icon assets, and `assets/shapes.txt`.

## Programs started at run time

The full list is in [external-applications.md](external-applications.md). The short
version:

- Always expected: `bash`/`sh`, `python3` (helper scripts), `wl-copy`/`wl-paste`,
  `notify-send`, `xdg-open`, `pactl`/`wpctl` for sound, `pkexec` for privileged actions.
- Set by configuration: the terminal (`kitty` by default, any terminal works), the
  default applications behind `xdg-open`, the preferred music player.
- Optional, one feature each: `grim`, `wf-recorder`, `hyprpicker`, `wtype`, `magick`,
  `pdftocairo`, `tar`/`7z`/`zip`/`xz`, `git`, `fd`, `jq`, `lsblk`, `udisksctl`, `curl`,
  `lspci`, `nvidia-smi`, `upower`, `powerprofilesctl`, `wlsunset`, `cava`, `ffmpeg`,
  `mpv`, `yt-dlp`, and the compositor's own tools (`hyprctl`, `swaymsg`, `niri`, `mmsg`).

### File dialogs

`kdialog` and `zenity` were the file dialogs of the Video Editor and Image Converter
pages. Both now start the project's own Files app as a dialog
(`rei-files --pick`), like the Notes page and the desktop portal already did. That
deleted the two-step fallback state machines in those pages and a whole class of
external dependency. The Notes page keeps them only as a last resort when the portal
cannot start.

## Remaining opportunities

- **Icon assets:** `assets/icons/` has many Solar icon SVGs. Which one is used is
  decided at run time from a name string, so an icon cannot be proven unused by
  searching the code. They were left alone: the cost of keeping one is a few KB, the
  cost of deleting one that is used is a missing icon in the interface.
- **`qrencode`:** the QR code (the QR card, and the Phone Share address) is made by this
  external program. A small QR encoder in C++ would remove it, at the cost of a few
  hundred lines of tricky code. Left as is.
- **Compositor matrix:** the shell carries code for Hyprland, sway, niri, mango and a
  fallback. That is a deliberate feature (one shell for several compositors), not
  duplication to remove.
- **`zenity` in the text editor:** the one remaining use, kept as the fallback for when
  the Files picker cannot start.

## Validation

- `meson compile -C build`: every target builds, no new warnings.
- `meson test -C build`: 26 of 26 tests pass (including the Phone Share server test,
  which runs a real HTTP server on loopback).
- The whole tree was searched afterwards for `i18n`, `language` and the deleted
  programs: no live reference remains.

## Not checked

- The graphical windows were not opened during this audit; the checks are the build,
  the tests and the searches. A visual pass of each app after removing i18n is
  recommended (the text is unchanged in English, so the risk is low).
- The installer was not run; it was read.
