#!/usr/bin/env bash
# REI installer for Void Linux (glibc or musl).
# Installs the packages, the runit services, the PipeWire session, the MangoWC/REI
# configuration and builds the shell, then verifies what it set up.
#
#   ./install.sh              minimal usable desktop (default)
#   ./install.sh --full       also install the optional convenience programs
#   ./install.sh --no-services  do not touch runit services
#   ./install.sh --no-config    do not touch the MangoWC/REI configuration
#   ./install.sh --no-verify    skip the final verification
#   ./install.sh --dry-run     show what would happen, change nothing
#   ./install.sh -y|--yes      do not ask anything
#   ./install.sh --help
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MODE="minimal"    # minimal|full
DO_SERVICES=1
DO_CONFIG=1
DO_VERIFY=1
DRY=0
APPS_ALL="player,files,text,images,calculator,viewer,videos,software,disks"

usage() {
  sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'
}

die() { printf 'error: %s\n' "$*" >&2; exit 1; }
info() { printf '\n==> %s\n' "$*"; }
note() { printf '  [..] %s\n' "$*"; }

# --- result counters (PASS/FIXED/WARNING/FAILED) ---
PASS=0 FIXED=0 WARNING=0 FAILED=0
FAILURES=()
pass() { PASS=$((PASS + 1)); printf '  [PASS] %s\n' "$*"; }
fixed() { FIXED=$((FIXED + 1)); printf '  [FIXED] %s\n' "$*"; }
warn() { WARNING=$((WARNING + 1)); printf '  [WARNING] %s\n' "$*" >&2; }
fail() { FAILED=$((FAILED + 1)); FAILURES+=("$*"); printf '  [FAILED] %s\n' "$*" >&2; }

# --- options ---
while [ $# -gt 0 ]; do
  case "$1" in
    --minimal) MODE="minimal" ;;
    --full) MODE="full" ;;
    --no-services) DO_SERVICES=0 ;;
    --no-config) DO_CONFIG=0 ;;
    --no-verify) DO_VERIFY=0 ;;
    --dry-run) DRY=1 ;;
    -y|--yes) ;;  # accepted for compatibility: the installer asks nothing
    -h|--help) usage; exit 0 ;;
    *) die "unknown option: $1 (try --help)" ;;
  esac
  shift
done
# a dry run changes nothing, so it does not run the verification (which asks for root)
[ "$DRY" = 1 ] && DO_VERIFY=0

# --- who we are, and whose configuration we install ---
EUID_NOW="$(id -u)"
if [ "$EUID_NOW" -eq 0 ]; then
  # sudo (or doas) as root: configure the user who asked, not /root
  TARGET_USER="${SUDO_USER:-root}"
  SUDO=()
elif command -v sudo >/dev/null 2>&1; then
  TARGET_USER="$(id -un)"
  SUDO=(sudo)
elif command -v doas >/dev/null 2>&1; then
  TARGET_USER="$(id -un)"
  SUDO=(doas)
else
  TARGET_USER="$(id -un)"
  SUDO=()
fi
TARGET_HOME="$(awk -F: -v u="$TARGET_USER" '$1 == u { print $6; exit }' /etc/passwd 2>/dev/null || true)"
TARGET_HOME="${TARGET_HOME:-$HOME}"
TARGET_UID="$(id -u "$TARGET_USER" 2>/dev/null || id -u)"
CONFIG="${XDG_CONFIG_HOME:-$TARGET_HOME/.config}"
DATA="${XDG_DATA_HOME:-$TARGET_HOME/.local/share}"

need_root() {
  [ "$EUID_NOW" -eq 0 ] && return 0
  [ "${#SUDO[@]}" -gt 0 ] && return 0
  die "this step needs root: run as root or install sudo/doas"
}
asroot() {
  if [ "$EUID_NOW" -eq 0 ]; then "$@"; else need_root; "${SUDO[@]}" "$@"; fi
}
run_root() {
  if [ "$DRY" = 1 ]; then printf '  [dry-run] %s\n' "$*"; return 0; fi
  asroot "$@"
}
chown_target() {
  [ "$EUID_NOW" -eq 0 ] || return 0
  [ "$TARGET_USER" = "root" ] && return 0
  chown -h "$TARGET_USER:" "$@" 2>/dev/null || true
}
chown_tree() {
  [ "$EUID_NOW" -eq 0 ] || return 0
  [ "$TARGET_USER" = "root" ] && return 0
  chown -R "$TARGET_USER:" "$@" 2>/dev/null || true
}
mkdir_user() {
  if [ "$DRY" = 1 ]; then note "would create $1"; return 0; fi
  mkdir -p "$1"
  chown_target "$1"
}

# --- detect Void Linux, architecture and libc ---
[ -r /etc/os-release ] || die "/etc/os-release not found (Void Linux required)"
# shellcheck disable=SC1091
. /etc/os-release
[ "${ID:-}" = "void" ] || die "this installer targets Void Linux only (detected: ${ID:-unknown})"
ARCH="$(uname -m)"
LIBC="glibc"
if ldd --version 2>&1 | grep -i musl >/dev/null || ls /lib/ld-musl-*.so.1 >/dev/null 2>&1; then
  LIBC="musl"  # XBPS picks the matching repository; package names are the same
fi
info "Void Linux ($LIBC, $ARCH), user=$TARGET_USER, mode=$MODE"
[ "$DRY" = 1 ] && note "dry run: nothing is changed"

command -v xbps-install >/dev/null 2>&1 || die "xbps-install not found (XBPS required)"
if [ "$DRY" = 0 ] && command -v ping >/dev/null 2>&1 && ! ping -c1 -W2 repo-default.voidlinux.org >/dev/null 2>&1; then
  warn "no network connectivity detected; package installation may fail"
fi

# --- packages ---
pkg_installed() { xbps-query "$1" >/dev/null 2>&1; }
pkg_available() { xbps-query -R "$1" >/dev/null 2>&1; }

read_list() { sed -e 's/#.*//' -e 's/[[:space:]]*$//' -e '/^[[:space:]]*$/d' "$1"; }
read_field() { read_list "$1" | awk -F'|' -v f="$2" '{ gsub(/^[ \t]+|[ \t]+$/, "", $f); if ($f != "") print $f }'; }

install_pkgs() {
  local -a want=("$@") todo=() unavailable=()
  local -A seen=()
  local p
  for p in "${want[@]}"; do
    [ -n "$p" ] || continue
    [ -n "${seen[$p]:-}" ] && continue
    seen[$p]=1
    pkg_installed "$p" && continue
    if pkg_available "$p"; then todo+=("$p"); else unavailable+=("$p"); fi
  done
  if [ "${#unavailable[@]}" -gt 0 ]; then
    warn "not in the Void repositories (skipped): ${unavailable[*]}"
  fi
  if [ "${#todo[@]}" -eq 0 ]; then
    note "all requested packages are already installed"
    return 0
  fi
  info "installing ${#todo[@]} packages: ${todo[*]}"
  if [ "$DRY" = 1 ]; then
    printf '  [dry-run] %sxbps-install -Sy %s\n' "${SUDO[*]:+${SUDO[*]} }" "${todo[*]}"
    return 0
  fi
  if ! asroot xbps-install -Sy "${todo[@]}"; then
    fail "xbps-install failed for: ${todo[*]}"
    for p in "${todo[@]}"; do
      pkg_installed "$p" && continue
      asroot xbps-install -Sy "$p" || warn "could not install $p"
    done
  fi
  for p in "${todo[@]}"; do
    pkg_installed "$p" || fail "package still missing after installation: $p"
  done
}

# Sync the repository data first: a fresh Void install has no cached repodata,
# so every availability check would otherwise fail.
if [ "$DRY" = 1 ]; then
  note "would sync the XBPS repositories"
else
  asroot xbps-install -S || warn "xbps-install -S failed; using the cached repository data"
fi

info "Packages"
[ -f "$ROOT/installer/packages/xbps.txt" ] || die "package list missing: installer/packages/xbps.txt"
[ -f "$ROOT/installer/packages/compositors/mango.xbps.txt" ] || die "package list missing: installer/packages/compositors/mango.xbps.txt"
all_pkgs=()
mapfile -t base_pkgs < <(read_list "$ROOT/installer/packages/xbps.txt")
mapfile -t mango_pkgs < <(read_list "$ROOT/installer/packages/compositors/mango.xbps.txt")
all_pkgs+=("${base_pkgs[@]}" "${mango_pkgs[@]}")
if [ -f "$ROOT/installer/packages/apps-build.xbps.txt" ]; then
  mapfile -t build_pkgs < <(read_field "$ROOT/installer/packages/apps-build.xbps.txt" 2)
  all_pkgs+=("${build_pkgs[@]}")
fi
if [ -f "$ROOT/installer/packages/apps-runtime.xbps.txt" ]; then
  mapfile -t runtime_pkgs < <(read_field "$ROOT/installer/packages/apps-runtime.xbps.txt" 2)
  all_pkgs+=("${runtime_pkgs[@]}")
fi
if [ "$MODE" = "full" ]; then
  mapfile -t full_pkgs < <(read_field "$ROOT/installer/packages/apps.xbps.txt" 1)
  all_pkgs+=("${full_pkgs[@]}")
fi
install_pkgs "${all_pkgs[@]}"

# --- runit services ---
RUNIT_DIR=""
runit_dir() {
  local d
  for d in /var/service /run/runit/service /etc/runit/runsvdir/current /etc/runit/runsvdir/default; do
    if [ -d "$d" ]; then printf '%s\n' "$d"; return 0; fi
  done
  printf '%s\n' /var/service
}
RUNIT_DIR="$(runit_dir)"
runit_live() { command -v pgrep >/dev/null 2>&1 && pgrep -x runsvdir >/dev/null 2>&1; }

service_running() {
  local name="$1" st
  st="$(asroot sv status "$RUNIT_DIR/$name" 2>/dev/null || true)"
  case "$st" in
    run:*) return 0 ;;
  esac
  case "$name" in
    dbus) pgrep -f 'dbus-daemon --system' >/dev/null 2>&1 ;;
    elogind) pgrep -x elogind >/dev/null 2>&1 ;;
    NetworkManager) pgrep -x NetworkManager >/dev/null 2>&1 ;;
    polkitd) pgrep -x polkitd >/dev/null 2>&1 ;;
    bluetoothd) pgrep -x bluetoothd >/dev/null 2>&1 ;;
    rtkit) pgrep -x rtkit-daemon >/dev/null 2>&1 ;;
    *) return 1 ;;
  esac
}

ensure_service() {
  local name="$1" pkg="$2" label="${3:-$1}" link target
  info "service: $label ($name)"
  if [ "$DRY" = 1 ]; then
    note "would enable $label ($name) and check that it runs"
    return
  fi
  if ! pkg_installed "$pkg"; then
    fail "$label: package '$pkg' is not installed"
    return
  fi
  if [ ! -d "/etc/sv/$name" ]; then
    fail "$label: /etc/sv/$name is missing (package '$pkg' provides no runit service)"
    return
  fi
  link="$RUNIT_DIR/$name"
  if [ -L "$link" ]; then
    if [ -d "$link" ]; then
      note "$label: already enabled"
    else
      target="$(readlink "$link" 2>/dev/null || true)"
      run_root rm -f "$link"
      run_root ln -s "/etc/sv/$name" "$link"
      fixed "$label: repaired a stale service link (was -> ${target:-missing})"
    fi
  elif [ -e "$link" ]; then
    warn "$label: $link exists but is not a symlink; left untouched"
  else
    run_root ln -s "/etc/sv/$name" "$link"
    fixed "$label: enabled"
  fi
  [ "$DRY" = 1 ] && return
  if runit_live; then
    if service_running "$name"; then
      pass "$label: running"
    else
      run_root sv up "$link" >/dev/null 2>&1 || true
      sleep 1
      if service_running "$name"; then
        fixed "$label: started"
      else
        fail "$label: enabled but not running (check: sv status $link)"
      fi
    fi
  else
    warn "$label: enabled, but runit is not running here (it starts at the next boot)"
  fi
}

if [ "$DO_SERVICES" = 1 ]; then
  info "Services"
  ensure_service dbus dbus "D-Bus"
  ensure_service elogind elogind "elogind (seat, runtime dir)"
  ensure_service NetworkManager NetworkManager "NetworkManager"
  ensure_service polkitd polkit "Polkit"
  ensure_service bluetoothd bluez "Bluetooth"
  if [ -d /etc/sv/rtkit ]; then
    ensure_service rtkit rtkit "realtime audio (rtkit)"
  fi
  # seatd is only a fallback when elogind is not there; never run both.
  if [ ! -d /etc/sv/elogind ] && [ -d /etc/sv/seatd ]; then
    warn "elogind has no service; seatd is the seat fallback (enable it yourself if needed)"
  fi
else
  info "Services skipped (--no-services)"
fi

# --- system audio configuration (PipeWire) ---
link_audio_config() {
  local src="$1" dst="$2"
  if [ -L "$dst" ]; then
    if [ "$(readlink "$dst")" = "$src" ]; then
      pass "audio config link: $dst"
    elif [ -e "$dst" ]; then
      warn "audio config link points elsewhere, left untouched: $dst -> $(readlink "$dst")"
    else
      run_root ln -sfn "$src" "$dst"
      fixed "repaired stale audio config link: $dst"
    fi
  elif [ -e "$dst" ]; then
    warn "audio config exists and was not made by us, left untouched: $dst"
  else
    run_root mkdir -p "$(dirname "$dst")"
    run_root ln -s "$src" "$dst"
    fixed "linked audio config: $dst"
  fi
}

info "Audio (PipeWire system configuration)"
if pkg_installed pulseaudio; then
  warn "pulseaudio is installed and conflicts with pipewire-pulse; the installer leaves it alone, remove it if sound misbehaves"
fi
if pgrep -x pulseaudio >/dev/null 2>&1; then
  warn "pulseaudio is running; PipeWire's PulseAudio compatibility cannot start until it stops"
fi
if [ -d "$CONFIG/pipewire" ]; then
  note "your PipeWire configuration in $CONFIG/pipewire is kept (stale files there can override the defaults)"
fi
if [ -f /usr/share/examples/wireplumber/10-wireplumber.conf ]; then
  link_audio_config /usr/share/examples/wireplumber/10-wireplumber.conf /etc/pipewire/pipewire.conf.d/10-wireplumber.conf
else
  warn "wireplumber example config missing (is wireplumber installed?)"
fi
if [ -f /usr/share/examples/pipewire/20-pipewire-pulse.conf ]; then
  link_audio_config /usr/share/examples/pipewire/20-pipewire-pulse.conf /etc/pipewire/pipewire.conf.d/20-pipewire-pulse.conf
else
  warn "pipewire-pulse example config missing (is pipewire installed?)"
fi
for f in 50-pipewire.conf 99-pipewire-default.conf; do
  if [ -f "/usr/share/alsa/alsa.conf.d/$f" ]; then
    link_audio_config "/usr/share/alsa/alsa.conf.d/$f" "/etc/alsa/conf.d/$f"
  else
    warn "ALSA PipeWire config missing: /usr/share/alsa/alsa.conf.d/$f (is alsa-pipewire installed?)"
  fi
done

# --- backups and managed files ---
BACKUP_PATH=""
backup_file() { # backup_file FILE ROOTED(0|1); the path ends up in BACKUP_PATH
  local f="$1" rooted="${2:-0}" dest="$1.bak" n=1
  BACKUP_PATH=""
  [ -e "$f" ] || [ -L "$f" ] || return 0
  while [ -e "$dest" ] || [ -L "$dest" ]; do dest="$1.bak.$n"; n=$((n + 1)); done
  if [ "$DRY" = 1 ]; then
    note "would back up $f -> $dest"
    BACKUP_PATH="$dest"
    return 0
  fi
  if [ "$rooted" = 1 ]; then run_root cp -a "$f" "$dest"; else cp -a "$f" "$dest"; chown_target "$dest"; fi
  [ -e "$dest" ] || { fail "could not back up $f"; return 1; }
  BACKUP_PATH="$dest"
}

sync_file() { # sync_file SRC DST MODE ROOTED(0|1)
  local src="$1" dst="$2" mode="$3" rooted="${4:-0}"
  if [ ! -e "$dst" ]; then
    if [ "$DRY" = 1 ]; then
      note "would install $dst"
    else
      if [ "$rooted" = 1 ]; then run_root install -Dm"$mode" "$src" "$dst"; else mkdir -p "$(dirname "$dst")"; chown_target "$(dirname "$dst")"; install -Dm"$mode" "$src" "$dst"; chown_target "$dst"; fi
      fixed "installed $dst"
    fi
    return 0
  fi
  if cmp -s "$src" "$dst"; then
    pass "up to date: $dst"
    return 0
  fi
  backup_file "$dst" "$rooted" || return 1
  if [ "$DRY" = 1 ]; then
    note "would update $dst (backup: $BACKUP_PATH)"
    return 0
  fi
  if [ "$rooted" = 1 ]; then run_root install -Dm"$mode" "$src" "$dst"; else install -Dm"$mode" "$src" "$dst"; chown_target "$dst"; fi
  fixed "updated $dst (backup: $BACKUP_PATH)"
}

# --- PAM (lock screen and polkit) ---
info "PAM"
if [ -f "$ROOT/installer/pam/rei-lock" ]; then
  sync_file "$ROOT/installer/pam/rei-lock" /etc/pam.d/rei-lock 644 1
  if [ "$DRY" = 0 ] && grep -q 'pam_securetty' /etc/pam.d/rei-lock 2>/dev/null; then
    fail "/etc/pam.d/rei-lock still has pam_securetty (the Wayland lock screen cannot authenticate)"
  fi
else
  warn "installer/pam/rei-lock is missing"
fi
if [ ! -f /etc/pam.d/polkit-1 ] && [ -f /usr/lib/pam.d/polkit-1 ]; then
  sync_file /usr/lib/pam.d/polkit-1 /etc/pam.d/polkit-1 644 1
elif [ -f /etc/pam.d/polkit-1 ]; then
  pass "polkit PAM config: /etc/pam.d/polkit-1"
else
  warn "no polkit PAM config found (/etc/pam.d/polkit-1); polkit prompts may fail"
fi

# --- MangoWC / REI configuration ---
TMPDIR_INSTALL="$(mktemp -d)"
trap 'rm -rf "$TMPDIR_INSTALL"' EXIT

mango_supports_toml() {
  command -v mango >/dev/null 2>&1 || return 1
  local tmp="$TMPDIR_INSTALL/mango-probe.toml" out
  # drop the source line: rei.conf may not exist yet, and a missing include is an error
  sed -e "s|@HOME@|$TARGET_HOME|g" -e '/mango\/rei.conf/d' "$ROOT/installer/templates/mango/config.toml" >"$tmp"
  out="$(timeout 10 mango -c "$tmp" -p 2>&1 || true)"
  ! grep -q '\[ERROR\]' <<<"$out"
}

mango_format() {
  if [ -f "$CONFIG/mango/config.conf" ]; then
    printf 'conf\n'
  elif [ -f "$CONFIG/mango/config.toml" ]; then
    printf 'toml\n'
  elif mango_supports_toml; then
    printf 'toml\n'
  else
    printf 'conf\n'
  fi
}

if [ "$DO_CONFIG" = 1 ]; then
  info "Configuration"
  mkdir_user "$CONFIG"
  mkdir_user "$DATA"
  mkdir_user "$DATA/rei-installer"
  mkdir_user "$TARGET_HOME/.local/state/rei"
  mkdir_user "$DATA/rei"

  # the shell's own settings: created once, never overwritten
  if [ ! -f "$DATA/rei/config.json" ] && [ -f "$ROOT/assets/default-config.json" ]; then
    if [ "$DRY" = 1 ]; then
      note "would create $DATA/rei/config.json"
    else
      install -Dm644 "$ROOT/assets/default-config.json" "$DATA/rei/config.json"
      chown_target "$DATA/rei/config.json"
      fixed "created $DATA/rei/config.json"
    fi
  else
    pass "shell settings kept: $DATA/rei/config.json"
  fi

  # MangoWC: keep using the format already there (MangoWC reads .conf first),
  # otherwise prefer TOML when MangoWC supports it.
  mkdir_user "$CONFIG/mango"
  MANGO_FMT="$(mango_format)"
  if [ -f "$CONFIG/mango/config.conf" ] && [ -f "$CONFIG/mango/config.toml" ]; then
    warn "both MangoWC configs exist; MangoWC uses config.conf and ignores config.toml"
  fi
  MANGO_TEMPLATE="$ROOT/installer/templates/mango/config.$MANGO_FMT"
  MANGO_DST="$CONFIG/mango/config.$MANGO_FMT"
  if [ -f "$MANGO_TEMPLATE" ]; then
    sed "s|@HOME@|$TARGET_HOME|g" "$MANGO_TEMPLATE" >"$TMPDIR_INSTALL/mango-config"
    sync_file "$TMPDIR_INSTALL/mango-config" "$MANGO_DST" 644 0
    # the one line that starts the shell: kept apart so a shell update never rewrites the config
    {
      printf '# rei shell on MangoWC: written by the rei installer (updated with the shell).\n'
      # MangoWC parses sourced files line by line, even when the main config is TOML.
      # Audio first: the shell reads wpctl/pactl when it starts.
      printf 'exec_once=%s/.config/rei/scripts/session-audio.sh\n' "$TARGET_HOME"
      printf 'exec_once=%s/.config/rei/scripts/watchdog.sh\n' "$TARGET_HOME"
    } >"$TMPDIR_INSTALL/rei.conf"
    sync_file "$TMPDIR_INSTALL/rei.conf" "$CONFIG/mango/rei.conf" 644 0
    if command -v mango >/dev/null 2>&1 && [ "$DRY" = 0 ]; then
      out="$(timeout 10 mango -c "$MANGO_DST" -p 2>&1 || true)"
      if grep -q '\[ERROR\]' <<<"$out"; then
        fail "MangoWC refuses $MANGO_DST (run: mango -c $MANGO_DST -p)"
      else
        pass "MangoWC accepts $MANGO_DST"
      fi
    elif ! command -v mango >/dev/null 2>&1; then
      warn "mango is not installed; the configuration was not validated"
    fi
  else
    fail "MangoWC template missing: $MANGO_TEMPLATE"
  fi

  # Polkit agent: REI has its own; disable an autostart we would have created before.
  polkit_autostart="$CONFIG/autostart/polkit-gnome-authentication-agent-1.desktop"
  if [ -f "$polkit_autostart" ] && grep -q 'polkit-gnome-authentication-agent-1' "$polkit_autostart"; then
    if grep -qE 'OnlyShowIn=.*mango' "$polkit_autostart" || grep -q 'rei' "$polkit_autostart"; then
      if [ "$DRY" = 1 ]; then
        note "would disable the conflicting polkit agent autostart: $polkit_autostart"
      else
        mv "$polkit_autostart" "$polkit_autostart.rei-disabled"
        chown_target "$polkit_autostart.rei-disabled"
        fixed "disabled the conflicting polkit agent autostart (REI has its own): $polkit_autostart"
      fi
    else
      note "polkit autostart left untouched (not REI-owned): $polkit_autostart"
    fi
  fi

  # MangoWC session entry for display managers
  {
    printf '[Desktop Entry]\n'
    printf 'Name=rei (MangoWC)\n'
    printf 'Comment=MangoWC session with the rei shell\n'
    printf 'Exec=mango\n'
    printf 'TryExec=mango\n'
    printf 'Type=Application\n'
    printf 'DesktopNames=mango\n'
  } >"$TMPDIR_INSTALL/rei-mango.desktop"
  sync_file "$TMPDIR_INSTALL/rei-mango.desktop" /usr/share/wayland-sessions/rei-mango.desktop 644 1
else
  info "Configuration skipped (--no-config)"
fi

# --- build and install REI ---
info "Building and installing REI"
if [ "$DRY" = 1 ]; then
  printf '  [dry-run] meson setup build --prefix=/usr/local -Dbuildtype=release -Db_lto=true -Dapps=%s\n' "$APPS_ALL"
  printf '  [dry-run] ninja -C build && %s meson install -C build\n' "${SUDO[*]:-}"
else
  cd "$ROOT"
  if [ -f build/build.ninja ]; then
    meson setup --reconfigure build --prefix=/usr/local -Dbuildtype=release -Db_lto=true -Dapps="$APPS_ALL" >/dev/null
  else
    meson setup build --prefix=/usr/local -Dbuildtype=release -Db_lto=true -Dapps="$APPS_ALL"
  fi
  ninja -C build
  if [ "$EUID_NOW" -eq 0 ] || [ -w /usr/local/bin ]; then
    meson install -C build
  else
    asroot meson install -C build
  fi
  if [ "$EUID_NOW" -eq 0 ] && [ -f build/meson-logs/install-log.txt ]; then
    chown_target build/meson-logs/install-log.txt
  fi
  if env HOME="$TARGET_HOME" XDG_DATA_HOME="$DATA" "$ROOT/scripts/install-desktop-entries.sh" >/dev/null 2>&1; then
    chown_tree "$DATA/applications"
    note "application menu entries installed"
  else
    warn "could not install the application menu entries"
  fi
fi

# --- verification ---
CRITICAL_PKGS=(dbus elogind NetworkManager polkit bluez pipewire wireplumber mangowc foot
  xdg-desktop-portal-gtk xdg-desktop-portal-wlr pavucontrol rtkit alsa-pipewire libspa-bluetooth)

verify_packages() {
  info "Verification: packages"
  local p
  for p in "${CRITICAL_PKGS[@]}"; do
    if pkg_installed "$p"; then pass "package $p"; else fail "package $p is not installed"; fi
  done
}

verify_tools() {
  info "Verification: programs"
  local t
  for t in mango foot pipewire pipewire-pulse wireplumber wpctl pactl pavucontrol bluetoothctl nmcli \
           pkaction loginctl dbus-daemon dbus-run-session sv jq grim slurp wl-copy wl-paste cliphist \
           playerctl brightnessctl matugen python3 magick ffmpeg fd zenity udisksctl; do
    if command -v "$t" >/dev/null 2>&1; then pass "program $t"; else fail "program missing: $t"; fi
  done
  for t in wf-recorder qrencode tesseract-ocr; do
    if command -v "$t" >/dev/null 2>&1; then pass "program $t"; else warn "optional program missing: $t (the feature that uses it stays off)"; fi
  done
  if command -v tesseract-ocr >/dev/null 2>&1; then
    if tesseract-ocr --list-langs 2>/dev/null | grep -x eng >/dev/null; then pass "tesseract English data"; else warn "tesseract-ocr has no English data (tesseract-ocr-eng)"; fi
  fi
}

verify_services() {
  info "Verification: services"
  local name label
  for name in dbus elogind NetworkManager polkitd bluetoothd; do
    case "$name" in
      dbus) label="D-Bus" ;;
      elogind) label="elogind" ;;
      NetworkManager) label="NetworkManager" ;;
      polkitd) label="Polkit" ;;
      bluetoothd) label="Bluetooth" ;;
    esac
    if [ ! -d "/etc/sv/$name" ]; then
      fail "$label: no runit service (/etc/sv/$name)"
    elif [ -L "$RUNIT_DIR/$name" ] && [ -d "$RUNIT_DIR/$name" ]; then
      if runit_live; then
        if service_running "$name"; then pass "$label: enabled and running"; else fail "$label: enabled but not running"; fi
      else
        warn "$label: enabled (runit is not running here, so it starts at the next boot)"
      fi
    else
      fail "$label: service is not enabled"
    fi
  done
}

verify_dbus() {
  info "Verification: D-Bus"
  if ! command -v dbus-send >/dev/null 2>&1; then
    warn "dbus-send not found; the buses were not checked"
    return
  fi
  if [ -S /run/dbus/system_bus_socket ] && timeout 5 dbus-send --system --print-reply --dest=org.freedesktop.DBus / org.freedesktop.DBus.ListNames >/dev/null 2>&1; then
    pass "system bus responds"
  elif [ -S /run/dbus/system_bus_socket ]; then
    fail "system bus socket exists but does not respond"
  elif runit_live; then
    fail "system bus socket missing (/run/dbus/system_bus_socket)"
  else
    warn "system bus not started here (not booted; it starts with the dbus service)"
  fi
  if [ -S "/run/user/$TARGET_UID/bus" ] && DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$TARGET_UID/bus" timeout 5 dbus-send --session --print-reply --dest=org.freedesktop.DBus / org.freedesktop.DBus.ListNames >/dev/null 2>&1; then
    pass "session bus responds (/run/user/$TARGET_UID/bus)"
  else
    warn "no D-Bus session bus here (normal from a TTY; the graphical session starts one)"
  fi
}

verify_elogind() {
  info "Verification: elogind"
  if [ -d /run/elogind ] || [ -d /run/systemd/seats ]; then
    pass "elogind runtime directory present"
  elif pgrep -x elogind >/dev/null 2>&1; then
    pass "elogind is running"
  elif runit_live; then
    fail "elogind is enabled but no elogind runtime directory was found"
  else
    warn "elogind runtime directory absent (not booted here)"
  fi
}

verify_network() {
  info "Verification: NetworkManager"
  if service_running NetworkManager; then
    local state connectivity
    state="$(nmcli -t -f STATE general 2>/dev/null || true)"
    connectivity="$(nmcli -t -f CONNECTIVITY general 2>/dev/null || true)"
    if [ -n "$state" ]; then
      pass "NetworkManager responds (state: $state)"
    else
      fail "NetworkManager runs but nmcli does not respond"
    fi
    case "$connectivity" in
      full) pass "network connectivity: full" ;;
      ""|unknown) warn "network connectivity: unknown" ;;
      *) warn "network connectivity: $connectivity (a network may still need to be configured)" ;;
    esac
  elif runit_live; then
    fail "NetworkManager is not running"
  else
    warn "NetworkManager not started here (starts at the next boot)"
  fi
}

verify_polkit() {
  info "Verification: Polkit"
  if [ -x /usr/lib/polkit-1/polkitd ]; then pass "polkitd binary"; else fail "polkitd binary missing (/usr/lib/polkit-1/polkitd)"; fi
  if [ -f /etc/pam.d/polkit-1 ]; then pass "polkit PAM config"; else warn "no /etc/pam.d/polkit-1 (authentication prompts may fail)"; fi
  if service_running polkitd; then pass "polkitd running"; elif runit_live; then fail "polkitd is not running"; else warn "polkitd not started here (starts at the next boot)"; fi
}

verify_bluetooth() {
  info "Verification: Bluetooth"
  if service_running bluetoothd; then
    pass "bluetoothd running"
    if command -v bluetoothctl >/dev/null 2>&1; then
      if [ -n "$(timeout 5 bluetoothctl list 2>/dev/null)" ]; then
        pass "Bluetooth adapter found"
      else
        warn "bluetoothd is up but no Bluetooth adapter was found"
      fi
    fi
  elif runit_live; then
    fail "bluetoothd is not running"
  else
    warn "bluetoothd not started here (starts at the next boot)"
  fi
  if [ -f /usr/lib/spa-0.2/bluez5/libspa-bluez5.so ]; then
    pass "Bluetooth audio plugin (SPA)"
  else
    fail "Bluetooth audio plugin missing (libspa-bluetooth)"
  fi
}

audio_probe() {
  info "Verification: audio"
  if [ "$DRY" = 1 ]; then
    note "would check the PipeWire session (live, or a temporary probe)"
  elif timeout 5 wpctl status >/dev/null 2>&1; then
    pass "PipeWire session responds (wpctl)"
    if timeout 5 pactl info >/dev/null 2>&1; then
      pass "pactl connects to PipeWire ($(pactl info 2>/dev/null | awk -F: '/^Server Name:/{print $2; exit}'))"
    else
      fail "pactl cannot connect to PipeWire"
    fi
    if timeout 5 wpctl status 2>/dev/null | sed -n "/Sinks:/,/Sources:/p" | grep -q "[0-9]"; then
      pass "audio device detected by wpctl"
    elif [ -d /dev/snd ] || grep -qs '[^ ]' /proc/asound/cards; then
      fail "a sound card exists but wpctl lists no sink or source"
    else
      warn "no audio device detected (no sound card in this environment)"
    fi
  else
    local tmp out rc
    tmp="$(mktemp -d "$TMPDIR_INSTALL/audio.XXXXXX")" || { fail "could not create a temporary directory"; return; }
    chmod 700 "$tmp"
    # A private bus and runtime dir: the running session is never touched.
    # The output goes to a file: a daemon left holding a pipe must not block us.
    rc=0
    XDG_RUNTIME_DIR="$tmp" timeout 30 dbus-run-session -- bash -c '
      set -u
      pipewire >/dev/null 2>&1 & pw=$!
      i=0
      while [ ! -S "$XDG_RUNTIME_DIR/pipewire-0" ] && [ "$i" -lt 30 ]; do sleep 0.1; i=$((i+1)); done
      wireplumber >/dev/null 2>&1 & wp=$!
      pipewire-pulse >/dev/null 2>&1 & pp=$!
      sleep 1.5
      rc=0
      if timeout 5 wpctl status >/dev/null 2>&1; then echo "WPCTL_OK"; else rc=1; fi
      if timeout 5 pactl info >/dev/null 2>&1; then echo "PACTL_OK"; else rc=1; fi
      if timeout 5 wpctl status 2>/dev/null | sed -n "/Sinks:/,/Sources:/p" | grep -q "[0-9]"; then echo "DEVICES_OK"; fi
      echo "SERVER=$(timeout 5 pactl info 2>/dev/null | awk -F: "/^Server Name:/{print \$2; exit}")"
      kill "$pp" "$wp" "$pw" 2>/dev/null || true
      exit $rc
    ' >"$tmp/probe.log" 2>&1 || rc=$?
    out="$(cat "$tmp/probe.log")"
    if [ "$rc" -eq 0 ] && grep -q WPCTL_OK <<<"$out"; then
      pass "PipeWire, WirePlumber and pipewire-pulse start and respond"
    else
      fail "PipeWire session did not start correctly: $(tr '\n' ' ' <<<"$out" | cut -c1-200)"
    fi
    if grep -q PACTL_OK <<<"$out"; then
      pass "pactl connects to PipeWire ($(sed -n 's/^SERVER=//p' <<<"$out" | head -1))"
    else
      fail "pactl cannot connect to PipeWire"
    fi
    if grep -q DEVICES_OK <<<"$out"; then
      pass "audio device detected by wpctl"
    elif [ -d /dev/snd ] || grep -qs '[^ ]' /proc/asound/cards; then
      fail "a sound card exists but wpctl lists no sink or source"
    else
      warn "no audio device detected (no sound card in this environment)"
    fi
  fi
  if command -v aplay >/dev/null 2>&1; then
    if aplay -L 2>/dev/null | grep -i pipewire >/dev/null; then
      pass "ALSA lists the PipeWire device"
    else
      fail "ALSA does not list a PipeWire device"
    fi
  else
    warn "aplay not found (alsa-utils); the ALSA routing was not checked"
  fi
}

verify_config() {
  info "Verification: MangoWC and REI"
  local f out s
  if [ "$DO_CONFIG" = 1 ]; then
    f="$CONFIG/mango/config.$MANGO_FMT"
    if [ -f "$f" ]; then pass "MangoWC config: $f"; else fail "MangoWC config missing: $f"; fi
    if [ -f "$CONFIG/mango/rei.conf" ]; then pass "shell start file: $CONFIG/mango/rei.conf"; else fail "shell start file missing: $CONFIG/mango/rei.conf"; fi
    if [ -f "$f" ] && ! grep -q 'mango/rei.conf' "$f"; then
      fail "$f does not source rei.conf (the shell would not start)"
    fi
    for s in "$TARGET_HOME/.config/rei/scripts/watchdog.sh" "$TARGET_HOME/.config/rei/scripts/session-audio.sh"; do
      if [ -x "$s" ]; then pass "session script: $s"; else fail "session script missing or not executable: $s"; fi
    done
    if [ -f "$f" ] && command -v mango >/dev/null 2>&1; then
      out="$(timeout 10 mango -c "$f" -p 2>&1 || true)"
      if grep -q '\[ERROR\]' <<<"$out"; then fail "MangoWC refuses $f"; else pass "MangoWC accepts $f"; fi
    fi
  else
    note "configuration verification skipped (--no-config)"
  fi
  if [ "$DO_CONFIG" = 1 ]; then
    f=/usr/share/wayland-sessions/rei-mango.desktop
    if [ -f "$f" ] && grep -q '^Exec=mango' "$f"; then pass "session entry: $f"; else fail "session entry missing or wrong: $f"; fi
  fi
  local b
  for b in rei rei-settings rei-tools rei-lock; do
    if [ -x "/usr/local/bin/$b" ] || command -v "$b" >/dev/null 2>&1; then pass "binary: $b"; else fail "binary missing: $b"; fi
  done
  for b in rei-player rei-files rei-text rei-images rei-calculator rei-viewer rei-videos rei-software rei-disks; do
    if [ -x "/usr/local/bin/$b" ] || command -v "$b" >/dev/null 2>&1; then pass "binary: $b"; else warn "binary not built: $b (a dependency may be missing)"; fi
  done
  if command -v rei >/dev/null 2>&1; then pass "rei is in PATH"; else warn "rei is not in PATH (add /usr/local/bin)"; fi
}

if [ "$DO_VERIFY" = 1 ]; then
  info "Verification"
  verify_packages
  verify_tools
  if [ "$DO_SERVICES" = 1 ]; then
    verify_services
    verify_dbus
    verify_elogind
    verify_network
    verify_polkit
    verify_bluetooth
  fi
  audio_probe
  verify_config
else
  info "Verification skipped (--no-verify)"
fi

# --- summary ---
printf '\n==> Summary: %d passed, %d fixed, %d warning(s), %d failed\n' "$PASS" "$FIXED" "$WARNING" "$FAILED"
if [ "$FAILED" -gt 0 ]; then
  printf 'Failed checks:\n' >&2
  printf '  - %s\n' "${FAILURES[@]}" >&2
  printf 'Fix the failures above and run the installer again (it is safe to repeat).\n' >&2
  exit 1
fi
printf 'Installation complete.\n'
printf 'Next steps:\n'
printf '  - log out and pick "rei (MangoWC)" in your display manager, or run: mango\n'
printf '  - audio starts with the session (%s/.config/rei/scripts/session-audio.sh)\n' "$TARGET_HOME"
printf '  - optional greetd login screen: installer/greetd/install-system.sh\n'
printf '  - update later: rei update\n'
