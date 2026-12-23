[← rei docs](README.md)

# Software: the software store

A software store for Void Linux, a program of its own (`rei-software`, or `rei software`). It finds apps and packages in one place, installs, removes and updates them, and shows what has a new version. The sources are **Flatpak** (Flathub) and **XBPS** (the Void Linux repositories). It looks like the rest of the shell and uses no toolkit.

## Launching it

- **Application menu / launcher:** look for **Software**; `rei update` and the installer add its entry. From a terminal or a key bind: `rei software`; in Tools > Keybinds it is a Shell action.
- It opens floating and centred when the MangoWC window rule for it is enabled (repo template).
- It needs `flatpak` and/or `xbps-query` + `xbps-install` (Void). With `xtools` (`xhog`) the installed packages are read in one fast pass. A source that is not on your system is shown as off in its Settings. Reading its JPEG XL icons requires an optional `libjxl` build dependency.

## The window

- **Header:** the mark and the name at the left, the **search** in the middle (type anywhere), the settings gear and close at the right.
- **Discover:** a featured app every day (a big card at the top) and groups of curated apps from enabled sources (including Audio, Browsers, Development, Hardware Tools, Mail, Office, and Video). Typing in the search finds apps and packages in every source that is on, best matches first; the chips at the right filter by source.
- **Installed:** what you have, with its source. XBPS shows the packages you installed yourself (`xbps-query -m`), not their dependencies; Flatpak lists its apps.
- **Updates:** what has a new version, with the number on the tab. **Update system** upgrades XBPS and Flatpak in Software, with progress, details, and confirmation prompts. **Check again** refreshes the list. On XBPS, **Sync** fetches the repository lists first (`xbps-install -S`); the update itself never fetches them. XBPS updates are found with a dry-run update against a freshly fetched repository index (`xbps-install -Mun`). The bar’s updates button opens the System Update popup (`rei software --update`).
- **Settings:** the sources. Flatpak (off until it is turned on) and XBPS switches, and Featured today (the choice is remembered in `~/.local/share/rei/software.txt` as `flatpak=`, `xbps=` and `showFeatured=`).
- A card shows the package name, source, and a checked **Installed** badge when applicable. Click the card for package actions. Flatpak and XBPS share a package page with versions, repository, license, dependencies, and sizes where available.

## How things are installed

- **Flatpak:** with `flatpak` itself, in the installation of its remote (system or user). The bar at the bottom shows what is running.
- **XBPS:** `pkexec xbps-install <pkg>`; removing uses `xbps-remove -R` (also removing orphaned dependencies), and **Update system** runs `xbps-install -u` (after **Sync**, when wanted). Prompts and output appear in the transaction dialog. The session’s Polkit agent handles authentication.

## Keys

Type to search; Esc clears the search or closes a dialog; Up / Down / Page Up / Page Down scroll; Ctrl+R or F5 read the lists again (they also refresh after transactions and when you return to the window); Ctrl+Q or Super+Q closes (during an update it stops the package manager first).
