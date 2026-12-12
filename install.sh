#!/usr/bin/env bash
# end4PC one-command Void Linux installer (standalone). Run from repo root or anywhere.
#   ./install.sh            install minimal usable desktop (default)
#   ./install.sh --full     also install optional convenience apps
#   ./install.sh --minimal  core shell + essential desktop only (default)
#   ./install.sh --no-services  do not enable runit services
#   ./install.sh --no-config    do not create/copy desktop config
#   ./install.sh --dry-run  show actions, change nothing
#   ./install.sh --help
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CONFIG="${XDG_CONFIG_HOME:-$HOME/.config}"
STATE="${XDG_DATA_HOME:-$HOME/.local/share}/rei-installer"
BACKUP="$STATE/backup-$(date +%Y%m%d-%H%M%S)"
PROJECT="$CONFIG/rei"
MODE="minimal"    # minimal|full
DO_SERVICES=1
DO_CONFIG=1
DRY=0
ASSUME_YES=0

usage() { sed -n '2,9p' "$0" | sed 's/^# \{0,1\}//'; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
info() { printf '==> %s\n' "$*"; }
warn() { printf 'warn: %s\n' "$*" >&2; }
run() { if [ "$DRY" = 1 ]; then printf '[dry-run] %s\n' "$*"; else "$@"; fi; }
have() { command -v "$1" >/dev/null 2>&1; }
ask() { [ "$ASSUME_YES" = 1 ] && return 0; local r; read -r -p "$1 [y/N] " r || r=""; [[ "$r" =~ ^[yY]$ ]]; }

while [ $# -gt 0 ]; do
  case "$1" in
    --minimal) MODE="minimal" ;;
    --full) MODE="full" ;;
    --no-services) DO_SERVICES=0 ;;
    --no-config) DO_CONFIG=0 ;;
    --dry-run) DRY=1 ;;
    -y|--yes) ASSUME_YES=1 ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown option: $1 (try --help)" ;;
  esac
  shift
done

SUDO=""
[ "$(id -u)" -eq 0 ] || SUDO="sudo"

# --- detect Void Linux ---
[ -r /etc/os-release ] || die "/etc/os-release not found (Void Linux required)"
. /etc/os-release
[ "${ID:-}" = "void" ] || die "this installer targets Void Linux only (detected: ${ID:-unknown})"
ARCH="$(uname -m)"
LIBC="glibc"
if ldd --version 2>&1 | grep -qi musl; then LIBC="musl"; fi
if [ ! -e /usr/lib/ld-musl-*.so.* ] 2>/dev/null && ls /usr/lib/ld-musl-* >/dev/null 2>&1; then LIBC="musl"; fi
# better musl detection
[ -f /lib/ld-musl-x86_64.so.1 ] || [ -f /lib/ld-musl-aarch64.so.1 ] && LIBC="musl" || true

info "Void Linux ($LIBC, $ARCH), user=$(id -un), mode=$MODE"

have xbps-install || die "xbps-install not found (XBPS required)"
if [ "$DRY" = 0 ]; then
  if ! ping -c1 -W2 repo-default.voidlinux.org >/dev/null 2>&1 && ! ping -c1 -W2 voidlinux.org >/dev/null 2>&1; then
    warn "no internet connectivity detected; package install may fail"
  fi
fi

read_list() { grep -vE '^\s*(#|$)' "$1" 2>/dev/null | sed 's/[[:space:]]*#.*$//' | sed 's/[[:space:]]*$//'; }

install_pkgs() {
  local list=("$@") missing=() avail=() p
  for p in "${list[@]}"; do
    [ -n "$p" ] || continue
    if xbps-query "$p" >/dev/null 2>&1; then :; 
    elif xbps-query -R "$p" >/dev/null 2>&1; then avail+=("$p")
    else missing+=("$p"); fi
  done
  [ "${#missing[@]}" -eq 0 ] || warn "not in repos (skipped): ${missing[*]}"
  [ "${#avail[@]}" -eq 0 ] && { info "packages already installed"; return 0; }
  info "installing ${#avail[@]} packages: ${avail[*]}"
  if [ "$DRY" = 1 ]; then printf '[dry-run] %s xbps-install -Sy %s\n' "$SUDO" "${avail[*]}"; return 0; fi
  if [ -n "$SUDO" ]; then run $SUDO xbps-install -Sy "${avail[@]}"; else run xbps-install -Sy "${avail[@]}"; fi
}

# --- packages ---
info "Installing packages (XBPS)"
mapfile -t base_pkgs < <(read_list "$ROOT/installer/packages/xbps.txt")
# minimal desktop extras needed for a usable MangoWC session
desktop_pkgs=(make mangowc foot xdg-desktop-portal-wlr xdg-desktop-portal-gtk polkit wl-clipboard grim slurp
  pipewire wireplumber alsa-pipewire libspa-bluetooth NetworkManager dbus elogind greetd seatd
  font-hack-ttf noto-fonts-ttf noto-fonts-emoji dejavu-fonts-ttf)
# remove duplicates/missing handled by install_pkgs
all_pkgs=("${base_pkgs[@]}" "${desktop_pkgs[@]}")
# optional app build deps (needed to build player/videos/viewer etc.)
if [ -f "$ROOT/installer/packages/apps-build.xbps.txt" ]; then
  mapfile -t build_pkgs < <(read_list "$ROOT/installer/packages/apps-build.xbps.txt" | awk -F'|' '{print $2}' | sed 's/[[:space:]]*$//')
  all_pkgs+=("${build_pkgs[@]}")
fi
if [ "$MODE" = "full" ]; then
  mapfile -t full_pkgs < <(read_list "$ROOT/installer/packages/apps.xbps.txt" | awk -F'|' '{print $1}' | sed 's/[[:space:]]*$//')
  all_pkgs+=("${full_pkgs[@]}")
fi
install_pkgs "${all_pkgs[@]}"

# --- runit services ---
enable_service() {
  local svc="$1"
  [ -d "/etc/sv/$svc" ] || { warn "service not found: /etc/sv/$svc"; return 0; }
  if [ -L "/var/service/$svc" ]; then info "service already enabled: $svc"; return 0; fi
  if [ "$DRY" = 1 ]; then printf '[dry-run] ln -s /etc/sv/%s /var/service/%s\n' "$svc" "$svc"; return 0; fi
  if [ -n "$SUDO" ]; then run $SUDO ln -s "/etc/sv/$svc" "/var/service/$svc"; else run ln -s "/etc/sv/$svc" "/var/service/$svc"; fi
  info "enabled service: $svc"
}

if [ "$DO_SERVICES" = 1 ]; then
  info "Configuring runit services"
  enable_service dbus
  if [ -d /etc/sv/NetworkManager ]; then enable_service NetworkManager; fi
  # seat/logind: prefer elogind if present, else seatd
  if [ -d /etc/sv/elogind ]; then enable_service elogind
  elif [ -d /etc/sv/seatd ]; then enable_service seatd; fi
  if [ -d /etc/sv/polkitd ]; then enable_service polkitd; fi
  if [ -d /etc/sv/bluetoothd ]; then info "bluetoothd available (not enabled by default)"; fi
  # greetd optional: don't force switch if a DM already exists
  if [ -d /etc/sv/greetd ] && [ ! -L /var/service/greetd ]; then
    info "greetd installed but not enabled (enable manually or use installer/greetd/install-system.sh)"
  fi
else
  info "Skipping service setup (--no-services)"
fi

# --- PAM config for lock screen (no pam_securetty; required for Wayland locker) ---
install_pam() {
  local src="$ROOT/installer/pam/rei-lock" dst="/etc/pam.d/rei-lock"
  if [ -f "$src" ]; then
    local needs=0
    if [ ! -f "$dst" ]; then needs=1
    elif grep -q 'pam_securetty' "$dst"; then needs=1  # broken for Wayland locker
    elif ! grep -q '^auth' "$dst"; then needs=1
    fi
    if [ "$needs" = 1 ]; then
      if [ -f "$dst" ]; then
        local bak="$BACKUP$(dirname "$dst")"
        if [ "$DRY" = 1 ]; then printf '[dry-run] backup %s -> %s/%s
' "$dst" "$bak" "$(basename "$dst")"
        else mkdir -p "$bak"; if [ -n "$SUDO" ]; then run $SUDO cp -a "$dst" "$bak/"; else run cp -a "$dst" "$bak/"; fi; fi
      fi
      if [ "$DRY" = 1 ]; then printf '[dry-run] install %s -> %s
' "$src" "$dst"
      elif [ -n "$SUDO" ]; then run $SUDO install -Dm644 "$src" "$dst"; else run install -Dm644 "$src" "$dst"; fi
      info "installed PAM config: $dst"
    else
      info "PAM config exists: $dst"
    fi
  fi
  # polkit helper needs /etc/pam.d/polkit-1 (Void ships it in /usr/lib/pam.d)
  if [ ! -f /etc/pam.d/polkit-1 ] && [ -f /usr/lib/pam.d/polkit-1 ]; then
    if [ "$DRY" = 1 ]; then printf '[dry-run] install /usr/lib/pam.d/polkit-1 -> /etc/pam.d/polkit-1
'
    elif [ -n "$SUDO" ]; then run $SUDO install -Dm644 /usr/lib/pam.d/polkit-1 /etc/pam.d/polkit-1
    else run install -Dm644 /usr/lib/pam.d/polkit-1 /etc/pam.d/polkit-1; fi
    info "installed PAM config: /etc/pam.d/polkit-1"
  fi
}
install_pam

# --- polkit agent: REI has a built-in agent; do not autostart a second one ---
install_polkit_autostart() {
  local dir="$CONFIG/autostart"
  local f="$dir/polkit-gnome-authentication-agent-1.desktop"
  # Remove the autostart we previously created for REI sessions; it conflicts with
  # REI's built-in polkit agent (only one agent can register per session).
  if [ -f "$f" ] && grep -q 'polkit-gnome-authentication-agent-1' "$f"; then
    if grep -q 'OnlyShowIn=mango;sway;niri;Hyprland' "$f" || grep -q 'rei' "$f"; then
      if [ "$DRY" = 1 ]; then printf '[dry-run] disable conflicting polkit autostart: %s
' "$f"
      else mv "$f" "$f.rei-disabled"; info "disabled conflicting polkit autostart: $f (REI has a built-in agent)"; fi
    else
      info "polkit autostart left untouched (not REI-owned): $f"
    fi
  fi
  # Also disable common system/user agent autostarts only inside the REI session by
  # not creating any replacement. REI starts its own agent from the shell binary.
}
install_polkit_autostart

# --- PipeWire config (system-wide, per Void docs) ---
setup_pipewire() {
  local conf=/etc/pipewire/pipewire.conf.d alsa=/etc/alsa/conf.d
  if [ "$DRY" = 1 ]; then
    printf '[dry-run] mkdir -p %s && ln -s wireplumber/pipewire-pulse examples\n' "$conf"
    printf '[dry-run] mkdir -p %s && ln -s alsa-pipewire confs\n' "$alsa"
    return 0
  fi
  if [ -n "$SUDO" ]; then
    run $SUDO mkdir -p "$conf" "$alsa"
    [ -e "$conf/10-wireplumber.conf" ] || [ ! -f /usr/share/examples/wireplumber/10-wireplumber.conf ] || run $SUDO ln -s /usr/share/examples/wireplumber/10-wireplumber.conf "$conf/10-wireplumber.conf"
    [ -e "$conf/20-pipewire-pulse.conf" ] || [ ! -f /usr/share/examples/pipewire/20-pipewire-pulse.conf ] || run $SUDO ln -s /usr/share/examples/pipewire/20-pipewire-pulse.conf "$conf/20-pipewire-pulse.conf"
    [ -e "$alsa/50-pipewire.conf" ] || [ ! -f /usr/share/alsa/alsa.conf.d/50-pipewire.conf ] || run $SUDO ln -s /usr/share/alsa/alsa.conf.d/50-pipewire.conf "$alsa/50-pipewire.conf"
    [ -e "$alsa/99-pipewire-default.conf" ] || [ ! -f /usr/share/alsa/alsa.conf.d/99-pipewire-default.conf ] || run $SUDO ln -s /usr/share/alsa/alsa.conf.d/99-pipewire-default.conf "$alsa/99-pipewire-default.conf"
  else
    run mkdir -p "$conf" "$alsa"
    [ -e "$conf/10-wireplumber.conf" ] || [ ! -f /usr/share/examples/wireplumber/10-wireplumber.conf ] || run ln -s /usr/share/examples/wireplumber/10-wireplumber.conf "$conf/10-wireplumber.conf"
    [ -e "$conf/20-pipewire-pulse.conf" ] || [ ! -f /usr/share/examples/pipewire/20-pipewire-pulse.conf ] || run ln -s /usr/share/examples/pipewire/20-pipewire-pulse.conf "$conf/20-pipewire-pulse.conf"
    [ -e "$alsa/50-pipewire.conf" ] || [ ! -f /usr/share/alsa/alsa.conf.d/50-pipewire.conf ] || run ln -s /usr/share/alsa/alsa.conf.d/50-pipewire.conf "$alsa/50-pipewire.conf"
    [ -e "$alsa/99-pipewire-default.conf" ] || [ ! -f /usr/share/alsa/alsa.conf.d/99-pipewire-default.conf ] || run ln -s /usr/share/alsa/alsa.conf.d/99-pipewire-default.conf "$alsa/99-pipewire-default.conf"
  fi
  info "PipeWire/WirePlumber/Pulse config linked in $conf (ALSA: $alsa)"
}
setup_pipewire

# --- build & install ---
info "Building and installing end4PC"
cd "$ROOT"
if [ "$DRY" = 1 ]; then
  printf '[dry-run] meson setup build --prefix=/usr/local -Dbuildtype=release -Db_lto=true -Dapps=\n'
  printf '[dry-run] ninja -C build && sudo meson install -C build\n'
else
  APPS_OPT="-Dapps=player,files,text,images,calculator,viewer,videos,software,disks"
  if [ -d build/meson-private ]; then
    meson setup --reconfigure build --prefix=/usr/local -Dbuildtype=release -Db_lto=true $APPS_OPT >/dev/null
  else
    meson setup build --prefix=/usr/local -Dbuildtype=release -Db_lto=true $APPS_OPT
  fi
  ninja -C build
  if [ -w /usr/local/bin ] || [ "$(id -u)" -eq 0 ]; then meson install -C build
  else $SUDO meson install -C build; fi
  "$ROOT/scripts/install-desktop-entries.sh" >/dev/null 2>&1 || true
fi

# --- config setup (safe, no overwrite) ---
copy_if_missing() {
  local src="$1" dst="$2"
  if [ -e "$dst" ]; then info "config exists, kept: $dst"; return 0; fi
  mkdir -p "$(dirname "$dst")"
  if [ "$DRY" = 1 ]; then printf '[dry-run] cp %s %s\n' "$src" "$dst"; return 0; fi
  cp -a "$src" "$dst"
  info "installed config: $dst"
}

fix_mango_polkit() {
  # Idempotent repair: old configs started polkit-gnome, which conflicts with
  # REI's built-in polkit agent (only one agent can register per session).
  local f
  for f in "$CONFIG/mango/config.conf" "$CONFIG/mango/rei.conf"; do
    [ -f "$f" ] || continue
    grep -q "polkit-gnome-authentication-agent-1" "$f" || continue
    if [ "$DRY" = 1 ]; then printf '[dry-run] remove conflicting polkit-gnome autostart in %s\n' "$f"; continue; fi
    if python3 - "$f" <<'PY2'
import sys
p = sys.argv[1]; s = open(p).read()
old = "exec_once=sh -c 'pgrep -af polkit-.*authentication-agent-1 >/dev/null || exec /usr/libexec/polkit-gnome-authentication-agent-1'\n"
if old not in s:
    raise SystemExit(1)
open(p, 'w').write(s.replace(old, "# Polkit agent is built into the rei shell (do not start a second agent).\n"))
PY2
    then info "removed conflicting polkit-gnome autostart from $f"; fi
  done
}

fix_mango_audio() {
  # Idempotent repair: old configs started only pipewire (no session manager / pulse compat).
  local f
  for f in "$CONFIG/mango/config.conf" "$CONFIG/mango/rei.conf"; do
    [ -f "$f" ] || continue
    grep -q "pgrep -x pipewire" "$f" || continue
    grep -q "wireplumber" "$f" && continue
    if [ "$DRY" = 1 ]; then printf '[dry-run] patch audio autostart in %s\n' "$f"; continue; fi
    if python3 - "$f" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
old = "exec_once=sh -c 'pgrep -x pipewire >/dev/null || pipewire'"
new = ("exec_once=sh -c 'pgrep -x pipewire >/dev/null || pipewire &'\n"
       "exec_once=sh -c 'pgrep -x wireplumber >/dev/null || wireplumber &'\n"
       "exec_once=sh -c 'pgrep -x pipewire-pulse >/dev/null || pipewire-pulse &'")
if old not in s:
    raise SystemExit(1)
open(p, 'w').write(s.replace(old, new))
PY
    then info "fixed audio autostart in $f"; fi
  done
  f="$CONFIG/mango/config.toml"
  if [ -f "$f" ] && ! grep -q "wireplumber" "$f"; then
    if [ "$DRY" = 1 ]; then printf '[dry-run] patch audio autostart in %s\n' "$f"; else
      if python3 - "$f" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
old = 'exec_once = ['
ins = old + '''
  "sh -c 'pgrep -x pipewire >/dev/null || pipewire &'",
  "sh -c 'pgrep -x wireplumber >/dev/null || wireplumber &'",
  "sh -c 'pgrep -x pipewire-pulse >/dev/null || pipewire-pulse &'",'''
if old not in s:
    raise SystemExit(1)
open(p, 'w').write(s.replace(old, ins, 1))
PY
      then info "fixed audio autostart in $f"; fi
    fi
  fi
}

if [ "$DO_CONFIG" = 1 ]; then
  info "Setting up minimal desktop config"
  mkdir -p "$CONFIG" "$STATE" "$HOME/.local/state/rei/generated" "$HOME/.local/share/rei"
  # rei config
  if [ ! -f "$HOME/.local/share/rei/config.json" ] && [ ! -f "$PROJECT/assets/default-config.json" ]; then :; fi
  if [ ! -f "$HOME/.local/share/rei/config.json" ] && [ -f "$ROOT/assets/default-config.json" ]; then
    copy_if_missing "$ROOT/assets/default-config.json" "$HOME/.local/share/rei/config.json"
  fi
  # MangoWC session config
  if [ -d "$ROOT/installer/templates/mango" ]; then
    mkdir -p "$CONFIG/mango"
    if [ ! -f "$CONFIG/mango/config.conf" ] && [ ! -f "$CONFIG/mango/config.toml" ]; then
      if [ "$DRY" = 1 ]; then printf '[dry-run] install mango config\n'
      else
        sed "s|@HOME@|$HOME|g" "$ROOT/installer/templates/mango/config.conf" > "$CONFIG/mango/config.conf"
        info "installed config: $CONFIG/mango/config.conf"
      fi
    else
      info "mango config exists, kept"
    fi
  fi
  fix_mango_audio
  fix_mango_polkit
  # wayland session entry for display managers
  if [ -d /usr/share/wayland-sessions ] || [ "$DRY" = 1 ]; then
    session_tmp="$(mktemp)"
    cat > "$session_tmp" <<SESSION
[Desktop Entry]
Name=rei (MangoWC)
Comment=Minimal MangoWC session with rei shell
Exec=mango
Type=Application
DesktopNames=mango
SESSION
    if [ "$DRY" = 1 ]; then printf '[dry-run] install /usr/share/wayland-sessions/rei-mango.desktop\n'
    else
      if [ -n "$SUDO" ]; then run $SUDO mkdir -p /usr/share/wayland-sessions; run $SUDO cp "$session_tmp" /usr/share/wayland-sessions/rei-mango.desktop
      else run mkdir -p /usr/share/wayland-sessions; run cp "$session_tmp" /usr/share/wayland-sessions/rei-mango.desktop; fi
      info "installed session: /usr/share/wayland-sessions/rei-mango.desktop"
    fi
    rm -f "$session_tmp"
  fi
else
  info "Skipping config setup (--no-config)"
fi

info "Done."
echo "Next steps:"
echo "  - log out and select 'rei (MangoWC)' in your display manager, or run: mango"
echo "  - if services were enabled, a reboot may be needed for dbus/elogind/NetworkManager"
echo "  - optional greetd login screen: installer/greetd/install-system.sh"
echo "  - update later: rei update"
