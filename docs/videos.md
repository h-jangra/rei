[← rei docs](README.md)

# Videos: the video player

A light video player, a program of its own (`rei-videos`, or `rei videos [video]`), with a small non-destructive editor. [libmpv](https://mpv.io) decodes and draws the video, so it plays what mpv plays (MP4, MKV, WebM, AVI, MOV, subtitles, several audio tracks...); the controls are drawn by the shell in its own look and **go away by themselves while the video plays** (and the pointer with them): move the mouse, or pause, and they come back.

## Launching it

- **Application menu / launcher:** look for **Videos**; `rei update` and the installer add its entry (it needs `libmpv`, which the `mpv` package brings). From a terminal or a key bind: `rei videos`, `rei videos ~/Videos/film.mkv`; in Tools > Keybinds it is a Shell action. It is offered in Settings > System > Default Apps as the **Video player**, and in Tools > Autostart.
- It opens floating and centred when the MangoWC window rule for it is enabled (repo template).
- It plays files that are on disk (not web addresses), without mpv's scripts, config file or youtube-dl.

## Keys and mouse

- **Play / pause:** Space or K, or a click on the video. **Full screen:** F / F11 or a double click; Esc leaves it.
- **Seek:** Left / Right 5 s (Shift: 30 s), J / L 10 s, Home to the start, or click or drag the bar of time.
- **Volume:** Up / Down or the wheel, M mutes (the volume is remembered). **Speed:** the chip at the right opens a list from 0.5× to 2×, or use `[` / `]`.
- **Subtitles / audio track:** S and A (or the buttons) go to the next track and say which one it is; the headphones are crossed out when the audio is off. Subtitles in the same folder with the same name are loaded.
- **Folder:** N / P (Page Down / Page Up, or the buttons) go to the next and previous video of the folder. **Continuous playback:** when a video ends the next one of the folder starts by itself; the playlist button (or C) at the right of the controls turns that on or off (it is on by default, lit while on, and remembered). Ctrl+O opens a file, Q or Ctrl+W closes.

## Editing

Press **E** (or the scissors button) to open the editor. The timeline holds the clips: drag a clip's ends to trim it, drag it to reorder, **S** splits at the playhead, Delete removes the selected clip. Below it, pick what to export (trim, convert, extract the audio, GIF, compress, mute) and press Enter. It writes a new file beside the original: the video is never changed.

- **Crop:** **C** (or the Crop button) turns crop mode on: the preview shows a box with eight handles, drag its edges or corners, and pick an aspect ratio (Free, 16:9, 9:16, 1:1, 4:3) or **R** / Reset to remove it. It applies to the preview, the filmstrip and the export, and can be changed or removed until you export.
