[← rei docs](README.md)

# Files: the file manager

The file manager, a program of its own (`rei-files`, or `rei files [folder]`), light on purpose: folders are read in a thread and thumbnails are decoded by workers, so a folder with thousands of files opens at once. Material 3 look, grid and list views, breadcrumbs, places you edit yourself (*Add to Places* in the menu of a folder to add, *Remove from Places* in the menu of a row, and a long press on a row to pick it up and move it), drives, instant search (just type), a Trash that follows the freedesktop spec, copy / cut / paste / rename, lasso, Shift and Ctrl selection, and the keys of any file manager. The right-click menu converts images (PNG, JPG, WebP, AVIF, GIF, BMP, TIFF, ICO, PDF), video (MP4, WebM, MKV, GIF, or just the audio) and audio (MP3, FLAC, Opus, OGG, M4A, WAV) with one click, and makes ZIP, 7z, TAR.GZ / XZ / ZST / BZ2 and RAR archives or extracts them; a bar shows the progress and the new file appears and is selected when it is done.

## Launching it

- **Application menu / launcher:** look for **Files**; `rei update` and the installer add its entry (`scripts/install-desktop-entries.sh` does the same by hand, for Player too). It needs no new libraries: it is built with the ones the rest of the shell already uses.
- **Terminal or key bind:** `rei files` reopens the last folder you closed, or your home folder if that folder is unavailable. `rei files ~/Pictures` opens Pictures. To make Super+E resume in Files, change the File manager shortcut in Tools > Keybinds to the **Files** shell action. A shortcut that runs `xdg-open "$HOME"` explicitly opens Home each time.
- **Make it your default file manager (optional, nothing changes unless you run it):** `xdg-mime default rei-files.desktop inode/directory`.
- **Right-click conversions and archives** use programs you may already have: `magick` (ImageMagick) for images, `ffmpeg` and `ffprobe` for video and audio, `zip`, `7z` (7zip), `tar` with `xz` / `zstd` / `bzip2`, `bsdtar` (libarchive) to extract; RAR can only be *made* with the non-free `rar` program (its entry shows when it is installed) but is extracted with `bsdtar` or `unrar`. An entry whose program is missing is not shown, or says which program is missing.
- Safety: nothing runs through a shell with a file name in it; names that start with `-` are never options; ImageMagick gets the format fixed from the extension (SVG is not accepted) and limits; ffmpeg is limited to local files; moving never overwrites; a folder is only extracted into a new folder of its own or without replacing files; thumbnails are made only for plain files of the common formats with a bounded size. Opening a file uses the default application of its type (the one Open With sets); a terminal application (neovim, btop) runs in the terminal of the config, and `xdg-open` is only the fallback when nothing is registered.
- **Preview:** the space bar on a picture, a video (a frame of it and its length), a text or code file, or a PDF (its first page) opens a preview card over the window, with the size, the dimensions or the number of lines. The arrows (left / right, or up / down for pictures and videos) go to the next and the previous file that can be previewed, Page Up / Page Down and the wheel scroll a text, Enter (or the *Open* button) opens the file in its program, Esc or the space bar close it. Files that cannot be shown without trouble (archives, programs, binary files, huge files) get no preview: the space bar does nothing for them. Everything is read with time and size limits, by programs that never run what they show.
- **Settings gear** holds the view layout, icon style, and hidden-files controls. Under **View**, use **Save View for This Folder** to give a folder its own layout and sort order.
- **Icon styles** include *Classic tiles*, *Manila folders*, *Flat and tonal*, *Paper stack*, *Squircle sheets*, and *Expressive* (the default). They use the shell’s colours. Pictures keep their thumbnails. Files stores the choice, view layout, and disk meter preference in `~/.local/share/rei/files.txt`.
- **Location bar** suggests folders as you enter a path. Add a trailing slash to show a folder’s contents. Click a suggestion to open it, or use Up and Down to choose one. Tab completes the path and Enter opens the highlighted folder.
- **Sort order** is remembered across restarts. Use **gear → Default Sort** to set the sort field and direction for folders that use the default; right below it, **Folders First**, **Favorites First** and **Hidden Files Last** switch those three on or off. Files stores the default in `~/.local/share/rei/files-sort.txt`.
- **Drag and drop:** drag the selected items (a click on one of a selection of several keeps it) out of the window and drop them on a folder, on a place of the sidebar, on the folder a pane shows, in the other pane, in another Files, or in any program that takes files; files dragged from other programs can be dropped in too. A drop moves the files (or copies them when the destination is another drive; hold Ctrl for a copy if your compositor supports it); a little pill follows the pointer and says what it carries and what the drop does, and the destination is outlined. A folder cannot be dropped into itself.
- **Favorites:** right-click a folder > *Add to favorites* (or *Remove from favorites*). A favorite shows a soft Material shape behind its folder and is listed first (the *Favorites First* switch under the settings gear turns that off). They are kept in `~/.local/share/rei/files-favorites.txt`.
- **Git repositories:** a folder that is the root of a repository (it has a `.git`) opens a dashboard instead of the files: the name, branch, remote and whether you are ahead of it or behind, buttons for *Pull* (fast-forward only), *Push*, *Fetch*, *New branch*, *Open terminal* and *Open on the web*, four numbers (commits, branches, contributors, stashes and tags), the last commits (a click copies the hash), the contributors, a calendar of the last 20 weeks, the state of the working tree and the branches. The branch button of the header (it only appears in a repository) goes between the dashboard and the files; a search always shows the files. It needs `git` and reads the repository in the background without touching it (`GIT_OPTIONAL_LOCKS=0`); nothing runs through a shell.
- **Empty folders** show a Material shape with two buttons, *New file* and *New folder*.
- **Places:** they are yours: right-click a folder > *Add to Places* (or right-click an empty part of the folder you are in), right-click a place > *Remove from Places*, hold the left button on a place for half a second to pick it up and drag it to another position. The list is saved in `~/.local/share/rei/files-places.txt` (one folder per line); *Reset Places* in the menu of the blank part of the sidebar brings the usual ones back.
- Keys: type to search, arrows move, Shift extends, Ctrl toggles (Ctrl+Space, Ctrl+arrows), Ctrl+A all, Enter opens, Backspace or Alt+Up goes up, Alt+Left / Right back and forward, F2 renames, Delete trashes (Shift+Delete deletes for good), Ctrl+C / X / V, Ctrl+H hidden files, Ctrl+1 / 2 grid and list, Ctrl+N new file, Ctrl+Shift+N new folder, F5 refresh, Ctrl+Q closes.

## Files as the Open and Save dialog of other programs

When you press Ctrl+O in Geany, save a download in Firefox or attach a file in a chat, the program does not draw that dialog itself: it asks `xdg-desktop-portal`, which opens whatever file chooser is set up. rei ships one that opens Files, so every program that uses the portal (GTK, Qt and Electron programs, Firefox, Flatpak apps) gets your file manager instead of the system's dialog.

**It is on when Files is your default file manager.** Choose it in *Settings > System > Default Apps > File manager* (or run `xdg-mime default rei-files.desktop inode/directory`, then open that page once). Choosing another file manager there turns it off again.

**Defaults set from Files** (Open With → Set as default) are listed in *Settings > System > File Defaults*, where they can be changed or reset. That reset only touches those new associations, never the browser, mail, file manager and other defaults above.

**By hand:** `python3 scripts/system_session.py --chooser on`, `off` or `status` (from the installed runtime or repo). It needs the shell built (`ninja -C build`), no root, and touches only your home folder:

| What | Where |
|---|---|
| The chooser service | `rei-portal-filechooser` (installed in `/usr/local/bin`; it quits by itself after a minute without requests, the bus starts it again when needed) |
| Its D-Bus service file | `~/.local/share/dbus-1/services/org.freedesktop.impl.portal.desktop.rei.service` |
| Its portal definition | `~/.local/share/xdg-desktop-portal/portals/rei.portal` |
| The portal preference | the `org.freedesktop.impl.portal.FileChooser` line of `~/.config/xdg-desktop-portal/<desktop>-portals.conf` (or `portals.conf`): `rei` goes first and what was there stays after it, so `off` puts the file back as it was |

**Firefox** draws its own dialog unless told otherwise, so turning this on also adds `user_pref("widget.use-xdg-desktop-portal.file-picker", 1);` to the `user.js` of each Firefox profile (turning it off removes the line); restart Firefox once for it to take effect.

**"Show in folder"** (the button of a Firefox download, and the same in other programs) asks the session bus for `org.freedesktop.FileManager1`; the same service answers it by opening Files on that folder with the file selected. Without this, the bus starts Nautilus or Dolphin, whichever is installed, whatever your default is. `off` gives that name back to the file manager you chose.

While the script runs it restarts `xdg-desktop-portal` once; programs that are already open pick the new dialog the next time they ask. Programs that bypass the portal (some Wine and old GTK 2 programs) keep their own dialog.

**What the dialog does** depends on what the program asks for. It can filter by file type, accept multiple files, select a folder, or ask for a filename when saving. Use *New folder* to create and enter a folder. If the filename already exists, press *Save* again to replace the file. Esc or closing the window cancels. The repo Mango template includes a `rei-files-picker` window rule to center the floating picker.

Use the sidebar icon at the left of the toolbar or press **Ctrl+B** to toggle Places in the main window or file picker. When it’s collapsed, the file list spans the window directly below the toolbar.

**Using it yourself:** `rei-files --pick [--dir] [--save NAME] [--multiple] [--title TEXT] [--filter "*.png;*.jpg"] [folder]` prints the chosen paths, one per line, and exits with 1 when nothing was chosen, so a script can use it like `zenity --file-selection`:

```sh
file=$(rei-files --pick --filter "*.md" ~/Documents) && echo "chose $file"
```
