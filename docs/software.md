[← rei docs](README.md)

# Software: the software store

A software store for Arch and Void Linux, a program of its own (`rei-software`, or `rei software`). It finds apps and packages in one place, installs, removes and updates them, and shows what has a new version. The sources are **Flatpak** (Flathub), **pacman** (the Arch repositories), **XBPS** (the Void Linux repositories) and, if you switch it on, the **AUR**. It looks like the rest of the shell and uses no toolkit.

## Launching it

- **Application menu / launcher:** look for **Software**; `rei update` and the installer add its entry. From a terminal or a key bind: `rei software`; in Tools > Keybinds it is a Shell action.
- It opens floating and centred when the MangoWC window rule for it is enabled (repo template).
- It needs `flatpak` and/or `pacman` and/or `xbps-query` + `xbps-install` (Void); for the AUR, `yay` or `paru`. A source that is not on your system is shown as off in its Settings. Software can use icons from `archlinux-appstream-data` for packages you have yet to install. Reading its JPEG XL icons requires an optional `libjxl` build dependency.

## The window

- **Header:** the mark and the name at the left, the **search** in the middle (type anywhere), help (`?`) and close at the right.
- **Discover:** a featured app every day (a big card at the top) and groups of curated apps from enabled sources (including Audio, Browsers, Development, Hardware Tools, Mail, Office, and Video). Typing in the search finds apps and packages in every source that is on, best matches first; the chips at the right filter by source.
- **Installed:** what you have, with its source. Pacman shows explicitly installed packages from the configured repositories; XBPS likewise shows the packages you installed yourself (`xbps-query -m`), not their dependencies. Foreign packages are listed separately under AUR.
- **Updates:** what has a new version, with the number on the tab. **Update system** upgrades Pacman or XBPS and Flatpak in Software, with progress, details, and confirmation prompts. **Update with AUR** shows the helper’s output and prompts in the same dialog. **Check again** refreshes the list. On XBPS, **Sync** fetches the repository lists first (`xbps-install -S`); the update itself never fetches them. XBPS updates are found with a dry-run update against a freshly fetched repository index (`xbps-install -Mun`). The bar’s updates button opens the System Update popup (`rei software --update`).
- **Settings:** the sources. Flatpak, Pacman, XBPS and AUR switches (the choice is remembered in `~/.local/share/rei/software.txt` as `flatpak=`, `pacman=`, `xbps=` and `aur=`; the AUR is off until you switch it on). Pick `yay`, `paru`, or **Automatic** under **AUR helper**. Automatic uses yay when both are installed.
- A card shows the package name, source, and a checked **Installed** badge when applicable. Click the card for package actions. Click an AUR card to open its package page and read the PKGBUILD. Installed AUR packages show **Update** or **Rebuild and reinstall**, plus **Remove**. Pacman, XBPS and AUR share a package page with versions, repository, license, dependencies, and sizes where available.

## How things are installed

- **Flatpak:** with `flatpak` itself, in the installation of its remote (system or user). The bar at the bottom shows what is running.
- **Pacman:** `pkexec pacman -S` (it asks for your password with the shell's own dialog); removing uses `pacman -Rs`. Software shows Pacman output and confirmation prompts in the transaction dialog. The session’s Polkit agent handles authentication.
- **XBPS:** `pkexec xbps-install <pkg>`; removing uses `xbps-remove -R` (also removing orphaned dependencies), and **Update system** runs `xbps-install -u` (after **Sync**, when wanted). Prompts and output appear in the transaction dialog, as with Pacman.
- **AUR:** anyone can publish a package there, so **you review the PKGBUILD first**. Confirm that you have read the script on the package page before handing an install, update, or rebuild to `yay` (or `paru`) in the progress dialog. The helper’s package confirmations appear there, and Polkit handles authentication. Orphaned or out-of-date packages are marked.
- Arch does not support partial upgrades: use **Update system** for a full repository upgrade.

## Keys

Type to search; Esc clears the search or closes a dialog; Up / Down / Page Up / Page Down scroll; Ctrl+R or F5 read the lists again (they also refresh after transactions and when you return to the window); Ctrl+Q or Super+Q closes (during an update it stops the package manager first).
