# end4pC-greet (greetd login screen)

A greetd greeter styled after the `material-you-dark` SDDM theme: blurred, dimmed wallpaper, a
stacked HH/MM clock with a date pill on the left, and on the right a QUICK SETTINGS tile
grid (Power / Session / Reboot / Sleep — the Session tile opens a dropdown) above the
login card (SYSTEM UI header, centred password pill with ACCESS DENIED on failure, user
chip that cycles users, UNLOCK button). Colours come from the synced Material palette, so
it follows the desktop theme; last user/session are remembered and login dissolves to
black. The password goes to greetd only ([protocol](../../src/greetproto.h)); the greeter
runs inside a private host compositor (mango, niri, Hyprland or sway) spawned per boot by `greet-session`.

## Try it without logging out

```sh
meson setup build   # once
ninja -C build end4pC-greet
./build/end4pC-greet --demo        # over your session; password "end4pC", Esc leaves
./build/end4pC-greet --shot /tmp/shots   # the states as PNGs, no Wayland
./build/end4pC-greet --sync        # publish colours/wallpaper to /var/lib/end4pC-greet/look (after install)
```

`matugen/apply.sh` calls `--sync` after every wallpaper/theme change, so the login screen
follows the desktop. The greeter itself only reads `/var/lib/end4pC-greet/look/`
(`look.json` + the copied wallpaper; `END4PC_GREET_LOOK` overrides the directory).

## Install

```sh
installer/greetd/install-system.sh --dry-run     # see what would happen
installer/greetd/install-system.sh               # sudo once; takes over at the next boot
installer/greetd/install-system.sh --no-enable   # install only, keep the current login manager
```

It installs `/usr/local/bin/end4pC-greet` and `/usr/local/lib/end4pC/greet-session`,
creates `/var/lib/end4pC-greet/{look,state,log}`, backs up `/etc/greetd/config.toml`
to `config.toml.end4pC-orig`, and makes greetd the login manager from the next boot
(systemd/OpenRC/runit; on runit the switch is deferred to a stage-1 hook so the running
session is never disturbed). Swift undo:

```sh
sudo installer/greetd/install-system.sh --uninit   # old greetd config + login manager back
```

## If it ever locks you out

A start that never shows a frame is retried, and after two in a row `greet-session` falls
back to the text greeter (agreety) for that boot by itself. Manual recovery:
Ctrl+Alt+F3, log in on the text console, then
`sudo installer/greetd/install-system.sh --uninit` and reboot. Log:
`/var/lib/end4pC-greet/log/greet.log`.

## Notes / v1 limits

- Host compositor: the first found of mango, niri, Hyprland, sway; set
  `END4PC_GREET_HOST_COMPOSITOR=niri` (etc.) to pick one when several are installed.
  Mango and sway are the proven paths; niri and Hyprland are new and not yet
  smoke-tested on a real login boot (their configs validate offline, and a host
  that will not come up falls back to the text login).
  The keyboard layout/switch and
  numlock come from the published look (`kbLayout`, `kbSwitch`), extracted at sync time
  from `~/.config/mango/config.toml`, else niri's, else sway's.
- No weather, player, video wallpaper, fingerprint or per-monitor wallpapers (the lock
  screen keeps those; greetd's PAM stack handles the session side). English strings.
- Rollback from yami-greet: `--uninit` restores the exact greetd config that was there
  (`config.toml.end4pC-orig`) and re-enables the login manager it replaced.
