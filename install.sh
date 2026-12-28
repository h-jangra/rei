#!/usr/bin/env bash
# REI installer for Void Linux (glibc or musl).
#   ./install.sh            install REI
#   ./install.sh --yes      no questions (base install only)
#   ./install.sh --dry-run  show the plan, change nothing
#   ./install.sh --uninstall  remove REI, restore backups
#
# Log: ~/.cache/rei/install.log. Each stage lives in its own function below.
set -uo pipefail

{
CFG="${XDG_CONFIG_HOME:-$HOME/.config}"
CACHE="${XDG_CACHE_HOME:-$HOME/.cache}/rei"
STATE="${XDG_STATE_HOME:-$HOME/.local/state}/rei"
STAMP="$(date +%Y%m%d-%H%M%S)"
LOG="$CACHE/install.log"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)"

# flags 
YES=0 DRY=0 UNINSTALL=0
while (($#)); do
  case "$1" in
    -y | --yes) YES=1 ;;
    --dry-run)  DRY=1 ;;
    --uninstall) UNINSTALL=1 ;;
    -h | --help) sed -n '2,/^set -uo/p' "${BASH_SOURCE[0]:-$0}" | sed -e '$d' -e 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option: $1 (see --help)" >&2; exit 2 ;;
  esac
  shift
done
[[ -t 0 && -t 1 ]] || YES=1

# ui
if [ -t 1 ]; then
  C_RESET=$'\e[0m' C_BOLD=$'\e[1m' C_DIM=$'\e[2m'
  C_RED=$'\e[31m' C_GREEN=$'\e[32m' C_YELLOW=$'\e[33m'
  C_BLUE=$'\e[34m' C_CYAN=$'\e[36m'
  C_BRIGHT_RED=$'\e[91m' C_BRIGHT_GREEN=$'\e[92m'
  C_BRIGHT_YELLOW=$'\e[93m' C_BRIGHT_BLUE=$'\e[94m' C_BRIGHT_CYAN=$'\e[96m'
  C_ACCENT=$'\e[38;2;203;166;247m' C_ACCENT_DIM=$'\e[38;2;125;105;157m'
else
  C_RESET='' C_BOLD='' C_DIM='' C_RED='' C_GREEN='' C_YELLOW='' C_BLUE='' C_CYAN=''
  C_BRIGHT_RED='' C_BRIGHT_GREEN='' C_BRIGHT_YELLOW='' C_BRIGHT_BLUE='' C_BRIGHT_CYAN=''
  C_ACCENT='' C_ACCENT_DIM=''
fi
if locale charmap 2>/dev/null | grep -qi utf-8; then
  UTF8=1
  B_ARROW='›' B_OK='✓' B_WARN='!' B_ERR='✗' B_FIX='+' B_DIAMOND='◆'
else
  UTF8=0
  B_ARROW='>' B_OK='+' B_WARN='!' B_ERR='x' B_FIX='+' B_DIAMOND='*'
fi

# what happened, one line per event: stages run in the background, so their
# counters cannot live in variables (a subshell's changes are lost); summary reads this
STATUS="$CACHE/status.log"

die()   { printf '%berror:%b %s\n' "$C_BRIGHT_RED" "$C_RESET" "$*" >&2; exit 1; }
say()   { printf '\n%b%s%b %s\n' "$C_BRIGHT_BLUE$C_BOLD" "$B_ARROW" "$C_RESET" "$*"; }
note()  { printf '   %b%s%b %s\n' "$C_DIM" "$B_ARROW" "$C_RESET" "$*"; }
pass()  { printf 'p %s\n' "$*" >>"$STATUS"; printf '   %b%s%b %s\n' "$C_GREEN" "$B_OK" "$C_RESET" "$*"; }
fixed() { printf 'f %s\n' "$*" >>"$STATUS"; printf '   %b%s%b %s\n' "$C_BRIGHT_GREEN" "$B_FIX" "$C_RESET" "$*"; }
warn()  { printf 'w %s\n' "$*" >>"$STATUS"; printf '   %b%s%b %s\n' "$C_BRIGHT_YELLOW" "$B_WARN" "$C_RESET" "$*" >&2; }
fail()  { printf 'e %s\n' "$*" >>"$STATUS"; printf '   %b%s%b %s\n' "$C_BRIGHT_RED" "$B_ERR" "$C_RESET" "$*" >&2; }
# the overall progress: bar percent [width]
bar() {
  local p=$1 w=${2:-16} fill j s="" full="█" empty="░"
  [ "$UTF8" = 1 ] || { full="#"; empty="-"; }
  fill=$((p * w / 100))
  for ((j = 0; j < w; j++)); do
    if ((j < fill)); then s+="$full"; else s+="$empty"; fi
  done
  printf '%s' "$s"
}
# stage name command: one installer stage; a real run shows it as one line that changes
# in place, a dry run keeps the sections (their headers carry the overall bar)
STAGE=0 STAGES=0
stage() {
  STAGE=$((STAGE + 1))
  if ((DRY)); then "$2"; else run_stage "$1" "$2"; fi
}
section() {
  printf '\n%b%s %s%b' "$C_BRIGHT_CYAN$C_BOLD" "$B_DIAMOND" "$1" "$C_RESET"
  ((STAGES)) && printf ' %b%s %d%%%b' "$C_ACCENT" "$(bar $(((STAGE - 1) * 100 / STAGES)))" $(((STAGE - 1) * 100 / STAGES)) "$C_RESET"
  printf '\n'
}

# logo: REI in half blocks, dissolving in on a Bayer grid
# (not LOGO: /etc/os-release sets LOGO=void-logo and detect_void sources it)
BAYER=(0 8 2 10 12 4 14 6 3 11 1 9 15 7 13 5)
REI_LOGO=(
  '█▀▀▄ █▀▀▀ █'
  '█▀▀▄ █▀▀  █'
  '▀  ▀ ▀▀▀▀ ▀'
)
logo_row() { # row frame
  local s=${REI_LOGO[$1]} f=$2 out="" i ch th
  for ((i = 0; i < ${#s}; i++)); do
    ch=${s:i:1}
    if [ "$ch" = " " ]; then out+=" "; continue; fi
    th=${BAYER[($1 % 4) * 4 + i % 4]}
    if [ "$th" -lt $((f - 2)) ]; then out+="$C_ACCENT$C_BOLD$ch$C_RESET"
    elif [ "$th" -lt "$f" ]; then out+="$C_ACCENT_DIM░$C_RESET"
    else out+=" "; fi
  done
  printf '  %s%s\e[K\n' "$out" "$C_RESET"
}
banner() {
  local f r
  printf '\n'
  if [ "$UTF8" != 1 ]; then
    printf '  %bREI%b installer\n\n' "$C_ACCENT$C_BOLD" "$C_RESET"
    return
  fi
  if [ -t 1 ]; then
    printf '\e[?25l'
    for ((f = 0; f <= 18; f++)); do
      for r in 0 1 2; do logo_row "$r" "$f"; done
      printf '\e[3A'
      sleep 0.022
    done
    printf '\e[?25h'
  fi
  for r in 0 1 2; do logo_row "$r" 99; done
  printf '  %b────────────────────────────────────────%b\n' "$C_DIM" "$C_RESET"
  printf '  %bVoid Linux · MangoWC · a desktop shell%b\n\n' "$C_DIM" "$C_RESET"
}

# a stage runs in the background while the terminal shows two lines, redrawn in
# place: the spinner with the stage name and time, and the overall bar. The stage's
# own output goes to the log; a failure brings its tail back.
SPIN=(⣾ ⣽ ⣻ ⢿ ⡿ ⣟ ⣯ ⣷)
[ "$UTF8" = 1 ] || SPIN=('|' '/' '-' '\')
run_stage() { # name command
  if [ ! -t 1 ]; then "$2"; return; fi
  local name=$1 i=0 pid rc p el t0=$SECONDS n=0 frac=0 prog from l1 l2 pl1="" pl2=""
  printf '\n### %s\n' "$name" >>"$LOG"
  from=$(($(wc -c <"$LOG") + 1))
  "$2" >>"$LOG" 2>&1 &
  pid=$!
  # the two lines are reserved first, so a redraw never has to scroll the screen
  printf '\e[?25l\n\n\e[2A'
  while kill -0 "$pid" 2>/dev/null; do
    if ((i % 3 == 0)); then
      # ninja prints [done/total]: the bar follows the work, not the clock
      prog=$(tail -c +"$from" "$LOG" 2>/dev/null | grep -o '\[[0-9]*/[0-9]*\]' | tail -n1)
      if [[ $prog =~ \[([0-9]+)/([0-9]+)\] ]] && ((BASH_REMATCH[2] > 0)); then
        n=$((BASH_REMATCH[1] * 100 / BASH_REMATCH[2]))
        ((n > frac)) && frac=$n # the bar never goes back
      fi
    fi
    el=$((SECONDS - t0))
    p=$((((STAGE - 1) * 100 + frac) / STAGES))
    l1=$(printf '   %s%s%s %s %s%ds%s' "$C_ACCENT" "${SPIN[i % 8]}" "$C_RESET" "$name" "$C_DIM" "$el" "$C_RESET")
    l2=$(printf '  %s%s%s %s%d%%%s' "$C_ACCENT" "$(bar "$p" 28)" "$C_RESET" "$C_DIM" "$p" "$C_RESET")
    # only what changed is written: erasing and redrawing an unchanged line is the flicker
    [[ $l1 == "$pl1" ]] || { printf '\r%s\e[K' "$l1"; pl1=$l1; }
    [[ $l2 == "$pl2" ]] || { printf '\n%s\e[K\e[1A\r' "$l2"; pl2=$l2; }
    i=$((i + 1))
    sleep 0.08
  done
  wait "$pid"; rc=$?
  printf '\r\e[K\n\e[K\e[1A\r\e[?25h'
  el=$((SECONDS - t0))
  if [ "$rc" -eq 0 ]; then
    printf '  %b%s%b %s %b%ds%b\n' "$C_BRIGHT_GREEN" "$B_OK" "$C_RESET" "$name" "$C_DIM" "$el" "$C_RESET"
  else
    printf 'e %s\n' "$name" >>"$STATUS"
    tail -c +"$from" "$LOG" | tail -n 20 | sed 's/^/      /' >&2
    printf '  %b%s%b %s %b%ds%b\n' "$C_BRIGHT_RED" "$B_ERR" "$C_RESET" "$name" "$C_DIM" "$el" "$C_RESET"
  fi
}

# root helpers
EUID_NOW="$(id -u)"
if [ "$EUID_NOW" -eq 0 ]; then
  TARGET_USER="${SUDO_USER:-}"
  if [ -z "$TARGET_USER" ]; then
    TARGET_USER="$(stat -c '%U' "$ROOT" 2>/dev/null || true)"
    [ "$TARGET_USER" = root ] && TARGET_USER=""
    [ -n "$TARGET_USER" ] && getent passwd "$TARGET_USER" >/dev/null 2>&1 || TARGET_USER=""
  fi
  TARGET_USER="${TARGET_USER:-root}"
  SUDO=()
elif command -v sudo >/dev/null 2>&1; then
  TARGET_USER="$(id -un)"; SUDO=(sudo)
elif command -v doas >/dev/null 2>&1; then
  TARGET_USER="$(id -un)"; SUDO=(doas)
else
  TARGET_USER="$(id -un)"; SUDO=()
fi
TARGET_HOME="$(awk -F: -v u="$TARGET_USER" '$1 == u { print $6; exit }' /etc/passwd 2>/dev/null || true)"
TARGET_HOME="${TARGET_HOME:-$HOME}"
CONFIG="${XDG_CONFIG_HOME:-$TARGET_HOME/.config}"
DATA="${XDG_DATA_HOME:-$TARGET_HOME/.local/share}"
RUNTIME="$DATA/rei/runtime"

need_root() { [ "$EUID_NOW" -eq 0 ] || [ "${#SUDO[@]}" -gt 0 ] || die "this step needs root: run as root or install sudo/doas"; }
# root shell: one password, then every root command runs inside it - also with doas,
# which remembers nothing. The channel is two pipes bash does not pass to the programs
# it starts; a command keeps the caller's stdin/stdout/stderr (through /proc), so the
# log redirection still works, and returns the command's exit code.
# shortcut: the root shell stays open through the build; close it first if the build ever runs untrusted code
ROOT_W="" ROOT_R=""
root_start() {
  [ "$EUID_NOW" -eq 0 ] && return 0
  [ "${#SUDO[@]}" -gt 0 ] || return 1
  coproc ROOTSH { "${SUDO[@]}" bash -c 'while IFS= read -r p && IFS= read -r c; do
    i=/proc/$p/fd/0 o=/proc/$p/fd/1 e=/proc/$p/fd/2
    { : <"$i"; } 2>/dev/null || i=/dev/null
    { : >>"$o"; } 2>/dev/null || o=/dev/null
    { : >>"$e"; } 2>/dev/null || e=/dev/null
    eval "$c" <"$i" >>"$o" 2>>"$e"; echo "$?"
  done'; }
  local w=${ROOTSH[1]} r=${ROOTSH[0]}
  exec {ROOT_W}>&"$w" {ROOT_R}<&"$r"
  # only the copies stay: closing them is the root shell's end of input
  eval "exec $w>&- $r<&-"
  # the password prompt happens here, on the terminal; a wrong one ends the root shell
  asroot true || { root_stop; return 1; }
  [ "${SUDO[0]}" = sudo ] && "${SUDO[@]}" -k
  return 0
}
root_begin() {
  [ "$EUID_NOW" -eq 0 ] && return 0
  [ "${#SUDO[@]}" -gt 0 ] || return 0
  say "the administrator password, once for the whole install"
  root_start || die "the password was not accepted; run the installer again"
  printf '\n'
}
root_stop() {
  [ -n "$ROOT_W" ] && exec {ROOT_W}>&- {ROOT_R}<&-
  ROOT_W="" ROOT_R=""
  return 0
}
asroot() {
  if [ "$EUID_NOW" -eq 0 ]; then "$@"; return; fi
  if [ -z "$ROOT_W" ]; then need_root; "${SUDO[@]}" "$@"; return; fi
  local q rc me=$BASHPID
  printf -v q '%q ' "$@"
  q="cd $(printf '%q' "$PWD") && $q"
  # the request is written from a subshell: the root shell maps this process's fds
  # while it waits, so a redirection here would swap them for that moment
  if ! (trap '' PIPE; printf '%s\n%s\n' "$me" "$q" >&"$ROOT_W") 2>/dev/null || ! IFS= read -r -u "$ROOT_R" rc; then
    printf 'the root shell is gone\n' >&2
    return 1
  fi
  return "$rc"
}
chown_target() { [ "$EUID_NOW" -eq 0 ] || return 0; [ "$TARGET_USER" = root ] && return 0; chown -h "$TARGET_USER:" "$@" 2>/dev/null || true; }

# package helpers
read_list() { sed -e 's/#.*//' -e 's/[[:space:]]*$//' -e '/^[[:space:]]*$/d' "$1"; }
pkg_installed() { xbps-query "$1" >/dev/null 2>&1; }
pkg_available() { xbps-query -R "$1" >/dev/null 2>&1; }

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
  ((${#unavailable[@]})) && warn "not in the Void repositories (skipped): ${unavailable[*]}"
  ((${#todo[@]})) || { note "all requested packages are already installed"; return 0; }
  note "installing ${#todo[@]} packages: ${todo[*]}"
  if ! asroot xbps-install -Sy "${todo[@]}"; then
    fail "xbps-install failed for: ${todo[*]}"
    for p in "${todo[@]}"; do
      pkg_installed "$p" && continue
      asroot xbps-install -Sy "$p" || warn "could not install $p"
    done
  fi
  for p in "${todo[@]}"; do pkg_installed "$p" || fail "package still missing after installation: $p"; done
}

# file helpers
sync_file() {
  local src="$1" dst="$2" mode="$3" rooted="${4:-0}"
  if [ ! -e "$dst" ]; then
    if [ "$rooted" = 1 ]; then asroot install -Dm"$mode" "$src" "$dst" || return 1
    else mkdir -p "$(dirname "$dst")"; chown_target "$(dirname "$dst")"; install -Dm"$mode" "$src" "$dst"; chown_target "$dst"; fi
    fixed "installed $dst"; return 0
  fi
  if cmp -s "$src" "$dst"; then pass "up to date: $dst"; return 0; fi
  local dest="$dst.bak-$STAMP"
  if [ "$rooted" = 1 ]; then
    asroot cp -a "$dst" "$dest" || return 1
    asroot install -Dm"$mode" "$src" "$dst" || return 1
  else
    cp -a "$dst" "$dest"; chown_target "$dest"; install -Dm"$mode" "$src" "$dst"; chown_target "$dst"; fi
  fixed "updated $dst (backup: $dest)"
}

# services
ensure_service() {
  local name="$1" pkg="$2" label="${3:-$1}"
  if ! pkg_installed "$pkg"; then fail "package '$pkg' is not installed"; return 0; fi
  if [ ! -d "/etc/sv/$name" ]; then fail "/etc/sv/$name is missing"; return 0; fi
  local runit_dir=""
  for d in /var/service /run/runit/service /etc/runit/runsvdir/current /etc/runit/runsvdir/default; do
    [ -d "$d" ] && { runit_dir="$d"; break; }
  done
  runit_dir="${runit_dir:-/var/service}"
  local link="$runit_dir/$name"
  if [ -L "$link" ] && [ -d "$link" ]; then pass "$label enabled"; return 0; fi
  if [ -L "$link" ]; then
    asroot rm -f "$link" || { fail "could not repair $link"; return; }
    asroot ln -s "/etc/sv/$name" "$link" || { fail "could not enable $label"; return; }
    fixed "$label: repaired link"
  elif [ -e "$link" ]; then
    warn "$label: $link exists but is not a symlink; left untouched"
  else
    asroot ln -s "/etc/sv/$name" "$link" || { fail "could not enable $label"; return; }
    fixed "$label enabled"
  fi
  if command -v pgrep >/dev/null 2>&1 && pgrep -x runsvdir >/dev/null 2>&1; then
    if sv status "$runit_dir/$name" >/dev/null 2>&1; then pass "$label running"
    else asroot sv up "$link" >/dev/null 2>&1 || true; sleep 1
      sv status "$runit_dir/$name" >/dev/null 2>&1 && fixed "$label started" || warn "$label: enabled but not running (may need a reboot)"
    fi
  else
    warn "$label: enabled, runit not running here (starts at next boot)"
  fi
}

# stages
detect_void() {
  [ -r /etc/os-release ] || die "/etc/os-release not found (Void Linux required)"
  . /etc/os-release
  [ "${ID:-}" = void ] || die "this installer targets Void Linux only (detected: ${ID:-unknown})"
  ARCH="$(uname -m)"
  LIBC=glibc
  if ldd --version 2>&1 | grep -qi musl || ls /lib/ld-musl-*.so.1 >/dev/null 2>&1; then LIBC=musl; fi
  command -v xbps-install >/dev/null 2>&1 || die "xbps-install not found (XBPS required)"
  banner
  printf '   %bvoid%b (%s, %s)  %b·%b user %s\n' "$C_DIM" "$C_RESET" "$LIBC" "$ARCH" "$C_DIM" "$C_RESET" "$TARGET_USER"
}

plan_repos() {
  section "Repositories"
  if ((DRY)); then note "would sync XBPS repos and update the system (xbps-install -Syu)"; return; fi
  asroot xbps-install -Sy || { fail "xbps-install -Sy failed; cannot continue"; return 1; }
  # Ensure nonfree repo is available before the main package batch (some fonts/drivers live there).
  if ! pkg_installed void-repo-nonfree; then
    asroot xbps-install -Sy void-repo-nonfree >/dev/null 2>&1 && asroot xbps-install -Sy || true
  fi
  asroot xbps-install -Syu || { fail "xbps-install -Syu failed; cannot continue with package install"; return 1; }
}

plan_packages() {
  section "Packages"
  [ -f "$ROOT/installer/packages/xbps.txt" ] || die "package list missing: installer/packages/xbps.txt"
  [ -f "$ROOT/installer/packages/compositors/mango.xbps.txt" ] || die "package list missing"
  local -a pkgs=()
  while IFS= read -r p; do pkgs+=("$p"); done < <(
    read_list "$ROOT/installer/packages/xbps.txt"
    read_list "$ROOT/installer/packages/compositors/mango.xbps.txt"
  )
  if ((DRY)); then note "would install ${#pkgs[@]} packages"; return; fi
  install_pkgs "${pkgs[@]}"
}

plan_services() {
  section "Services"
  if ((DRY)); then note "would enable dbus elogind NetworkManager polkitd bluetoothd rtkit"; return; fi
  ensure_service dbus dbus "D-Bus"
  ensure_service elogind elogind "elogind"
  ensure_service NetworkManager NetworkManager "NetworkManager"
  ensure_service polkitd polkit "Polkit"
  ensure_service bluetoothd bluez "Bluetooth"
  [ -d /etc/sv/rtkit ] && ensure_service rtkit rtkit "rtkit"
  if [ ! -d /etc/sv/elogind ] && [ -d /etc/sv/seatd ]; then
    warn "elogind has no service; seatd is the seat fallback"
  fi
}

plan_audio() {
  section "Audio"
  pkg_installed pulseaudio && warn "pulseaudio conflicts with pipewire-pulse; remove it if sound misbehaves"
  link_audio_config() {
    local src="$1" dst="$2"
    if [ -L "$dst" ]; then
      [ "$(readlink "$dst")" = "$src" ] && { pass "audio config link: $dst"; return; }
      [ -e "$dst" ] && { warn "audio config link points elsewhere: $dst"; return; }
    elif [ -e "$dst" ]; then warn "audio config exists, left untouched: $dst"; return; fi
    asroot mkdir -p "$(dirname "$dst")"; asroot ln -sfn "$src" "$dst" || { fail "could not link $dst"; return; }; fixed "linked audio config: $dst"
  }
  if ((DRY)); then note "would link PipeWire and ALSA configs"; return; fi
  [ -f /usr/share/examples/wireplumber/10-wireplumber.conf ] && \
    link_audio_config /usr/share/examples/wireplumber/10-wireplumber.conf /etc/pipewire/pipewire.conf.d/10-wireplumber.conf
  [ -f /usr/share/examples/pipewire/20-pipewire-pulse.conf ] && \
    link_audio_config /usr/share/examples/pipewire/20-pipewire-pulse.conf /etc/pipewire/pipewire.conf.d/20-pipewire-pulse.conf
  for f in 50-pipewire.conf 99-pipewire-default.conf; do
    [ -f "/usr/share/alsa/alsa.conf.d/$f" ] && link_audio_config "/usr/share/alsa/alsa.conf.d/$f" "/etc/alsa/conf.d/$f"
  done
}

plan_pam() {
  section "PAM"
  if ((DRY)); then note "would install /etc/pam.d/rei-lock and polkit PAM config"; return; fi
  if [ -f "$ROOT/installer/pam/rei-lock" ]; then
    sync_file "$ROOT/installer/pam/rei-lock" /etc/pam.d/rei-lock 644 1 || \
      fail "could not install /etc/pam.d/rei-lock"
    grep -q 'pam_securetty' /etc/pam.d/rei-lock 2>/dev/null && \
      fail "/etc/pam.d/rei-lock still has pam_securetty (lock screen cannot authenticate)"
  fi
  if [ ! -f /etc/pam.d/polkit-1 ] && [ -f /usr/lib/pam.d/polkit-1 ]; then
    sync_file /usr/lib/pam.d/polkit-1 /etc/pam.d/polkit-1 644 1 || \
      fail "could not install /etc/pam.d/polkit-1"
  elif [ -f /etc/pam.d/polkit-1 ]; then pass "polkit PAM config: /etc/pam.d/polkit-1"
  else warn "no polkit PAM config found; polkit prompts may fail"; fi
}

plan_fonts() {
  section "Fonts"
  local dir="$ROOT/installer/fonts" dst=/usr/local/share/fonts/rei f
  [ -d "$dir" ] || { note "no bundled fonts"; return; }
  if ((DRY)); then note "would install the fonts in $dir to $dst"; return; fi
  for f in "$dir"/*; do
    [ -f "$f" ] || continue
    sync_file "$f" "$dst/$(basename "$f")" 644 1 || fail "could not install font: $(basename "$f")"
  done
  command -v fc-cache >/dev/null 2>&1 && asroot fc-cache -f "$dst" >/dev/null 2>&1 || true
}

mkdir_user() {
  [ -d "$1" ] && { pass "directory $1"; return 0; }
  mkdir -p "$1"; chown_target "$1"; fixed "created $1"
}

# The old start file (~/.config/mango/rei.conf) started the audio session and the shell
# watchdog. Fold those lines into MangoWC's own config, then remove the file.
migrate_rei_start() {
  local dir="$1" toml="$1/config.toml" conf="$1/config.conf" rc="$1/rei.conf" ours=0
  if [ -f "$rc" ]; then
    if head -n1 "$rc" 2>/dev/null | grep -q '^# rei shell on MangoWC'; then ours=1
    else warn "$rc was not written by rei; left untouched"; return 0; fi
  fi
  if [ -f "$toml" ] && { [ "$ours" = 1 ] || grep -q 'rei\.conf' "$toml"; }; then
    cp -a "$toml" "$toml.bak-$STAMP"
    REI_RUNTIME="$RUNTIME" REI_PIPEWIRE="sh -c '[ -S \${XDG_RUNTIME_DIR:-/tmp}/pipewire-0 ] || exec pipewire'" \
    awk '
      BEGIN {
        wd = ENVIRON["REI_RUNTIME"] "/scripts/watchdog.sh"
        pw = ENVIRON["REI_PIPEWIRE"]
      }
      function flush(   s, e, ne, ent, i, kept, keep) {
        s = buf; ne = 0
        while (match(s, /"[^"]*"/)) {
          ent[++ne] = substr(s, RSTART + 1, RLENGTH - 2)
          s = substr(s, RSTART + RLENGTH)
        }
        kept = 0
        for (i = 1; i <= ne; i++) {
          e = ent[i]
          if (e ~ /(^|[[:space:]])rei[[:space:]]+run[[:space:]]*$/) continue
          if (e ~ /session-audio\.sh/ || e ~ /watchdog\.sh/) continue
          if (e ~ /pipewire-0/) continue
          if (e ~ /(^|[[:space:]\/])pipewire([[:space:]]|$)/) continue
          keep[++kept] = e
        }
        keep[++kept] = pw
        keep[++kept] = wd
        out[++n] = "exec_once = ["
        for (i = 1; i <= kept; i++) out[++n] = "  \"" keep[i] "\","
        out[++n] = "]"
        done = 1
      }
      {
        if (collect) {
          buf = buf $0 "\n"
          if ($0 ~ /][[:space:]]*(#.*)?$/) { collect = 0; flush() }
          next
        }
        if ($0 ~ /^[[:space:]]*source[[:space:]]*=/ && $0 ~ /rei\.conf/) next
        if ($0 ~ /^[[:space:]]*exec_once[[:space:]]*=/) {
          buf = $0 "\n"
          if ($0 ~ /][[:space:]]*(#.*)?$/) flush()
          else collect = 1
          next
        }
        out[++n] = $0
      }
      END {
        if (!done) {
          m = 0; inserted = 0
          for (i = 1; i <= n; i++) {
            o[++m] = out[i]
            if (!inserted && out[i] ~ /^\[global\][[:space:]]*$/) {
              o[++m] = "exec_once = ["
              o[++m] = "  \"" pw "\","
              o[++m] = "  \"" wd "\","
              o[++m] = "]"
              inserted = 1
            }
          }
          if (!inserted) {
            o[++m] = "exec_once = ["
            o[++m] = "  \"" pw "\","
            o[++m] = "  \"" wd "\","
            o[++m] = "]"
          }
          for (i = 1; i <= m; i++) print o[i]
        } else {
          for (i = 1; i <= n; i++) print out[i]
        }
      }
    ' "$toml" >"$toml.new" && mv "$toml.new" "$toml"
    fixed "moved the session start into $toml (backup: $toml.bak-$STAMP)"
  fi
  if [ -f "$conf" ] && { [ "$ours" = 1 ] || grep -q 'rei\.conf' "$conf"; }; then
    cp -a "$conf" "$conf.bak-$STAMP"
    sed -i '\|rei\.conf|d; \|exec_once=.*session-audio\.sh|d; \|exec_once=.*watchdog\.sh|d; \|exec_once=rei run[[:space:]]*$|d' "$conf"
    {
      printf "%s\n" "exec_once=sh -c '[ -S \${XDG_RUNTIME_DIR:-/tmp}/pipewire-0 ] || exec pipewire'"
      printf 'exec_once=%s/scripts/watchdog.sh\n' "$RUNTIME"
    } >>"$conf"
    fixed "moved the session start into $conf (backup: $conf.bak-$STAMP)"
  fi
  if [ "$ours" = 1 ]; then
    mv "$rc" "$rc.bak-$STAMP"
    fixed "removed the old start file $rc (backup: $rc.bak-$STAMP)"
  fi
}

plan_config() {
  section "Configuration"
  if ((DRY)); then note "would install the runtime files and write the MangoWC config"; return; fi
  mkdir_user "$CONFIG"
  mkdir_user "$TARGET_HOME/.local/state/rei"
  mkdir_user "$DATA/rei"
  if [ ! -f "$DATA/rei/config.json" ] && [ -f "$ROOT/assets/default-config.json" ]; then
    install -Dm644 "$ROOT/assets/default-config.json" "$DATA/rei/config.json"
    chown_target "$DATA/rei/config.json"; fixed "created $DATA/rei/config.json"
  else pass "shell settings kept: $DATA/rei/config.json"; fi

  if env HOME="$TARGET_HOME" "$ROOT/scripts/install-runtime.sh" "$ROOT" "$RUNTIME"; then
    if [ "$EUID_NOW" -eq 0 ]; then chown -R "$TARGET_USER:" "$RUNTIME" 2>/dev/null || true; fi
    fixed "installed the runtime files in $RUNTIME"
  else fail "could not install the runtime files in $RUNTIME"; fi

  mkdir_user "$CONFIG/mango"
  local tpl="$ROOT/installer/mango/config.toml" dst="$CONFIG/mango/config.toml"
  if [ -f "$CONFIG/mango/config.conf" ] && [ -f "$CONFIG/mango/config.toml" ]; then
    warn "both configs exist; MangoWC uses config.conf and ignores config.toml"
  fi
  migrate_rei_start "$CONFIG/mango"
  if [ -f "$tpl" ] && [ ! -f "$dst" ]; then
    sed -e "s|@RUNTIME@|$RUNTIME|g" "$tpl" >"$TMPDIR_INSTALL/mango-config"
    install -Dm644 "$TMPDIR_INSTALL/mango-config" "$dst"; chown_target "$dst"
    fixed "created $dst"
  elif [ -f "$dst" ]; then pass "MangoWC config kept: $dst"; else fail "MangoWC template missing: $tpl"; fi
  local tmux_tpl="$ROOT/installer/tmux/tmux.conf" tmux_dst="$CONFIG/tmux/tmux.conf"
  if [ -f "$tmux_tpl" ] && [ ! -f "$tmux_dst" ]; then
    sed -e "s|@TMUX_THEME@|${XDG_STATE_HOME:-$TARGET_HOME/.local/state}/rei/generated/tmux-theme.conf|g" "$tmux_tpl" >"$TMPDIR_INSTALL/tmux-conf"
    install -Dm644 "$TMPDIR_INSTALL/tmux-conf" "$tmux_dst"; chown_target "$tmux_dst"
    fixed "created $tmux_dst (its colors are generated by rei's tmux template, sourced last)"
  elif [ -f "$tmux_dst" ]; then pass "tmux config kept: $tmux_dst"; else fail "tmux template missing: $tmux_tpl"; fi
  # foot.ini launches tmux (shell=tmux); rei's foot template changes only its include= line when the theme changes
  local foot_tpl="$ROOT/installer/foot/foot.ini" foot_dst="$CONFIG/foot/foot.ini"
  if [ -f "$foot_tpl" ] && [ ! -f "$foot_dst" ]; then
    install -Dm644 "$foot_tpl" "$foot_dst"; chown_target "$foot_dst"
    fixed "created $foot_dst (launches tmux; only its include= line follows the theme)"
  elif [ -f "$foot_dst" ]; then pass "foot config kept: $foot_dst"; else fail "foot template missing: $foot_tpl"; fi
  local rei_tpl="$ROOT/installer/mango/rei.toml" rei_dst="$CONFIG/mango/rei.toml"
  if [ -f "$rei_tpl" ] && [ ! -f "$rei_dst" ]; then
    install -Dm644 "$rei_tpl" "$rei_dst"; chown_target "$rei_dst"
    fixed "created $rei_dst (overrides only; defaults stay in config.toml)"
  elif [ -f "$rei_dst" ]; then pass "MangoWC overrides kept: $rei_dst"; fi
  if [ -f "$dst" ] && command -v mango >/dev/null 2>&1; then
    local out; out="$(timeout 10 mango -c "$dst" -p 2>&1 || true)"
    grep -q '\[ERROR\]' <<<"$out" && warn "MangoWC config check reported errors for $dst (may be environment-specific)" || pass "MangoWC accepts $dst"
  elif [ -f "$dst" ]; then warn "mango is not installed; config was not validated"; fi
}

# greetd helpers
# The user greetd runs the default session as: taken from the existing config,
# else the first of the standard candidates (mirrors installer/greetd/install-system.sh).
greeter_user() {
  local u c conf="${1:-/etc/greetd/config.toml}"
  u="$(awk -F'"' '/^[[:space:]]*\[/ { s = $0 } s ~ /default_session/ && /^[[:space:]]*user[[:space:]]*=/ { print $2; exit }' "$conf" 2>/dev/null)"
  if [ -n "$u" ] && getent passwd "$u" >/dev/null; then printf '%s\n' "$u"; return 0; fi
  for c in greeter _greetd greetd _greeter; do
    getent passwd "$c" >/dev/null && { printf '%s\n' "$c"; return 0; }
  done
  return 1
}

# vt from the [terminal] section of a greetd config, if present.
greetd_vt() {
  awk '/^[[:space:]]*\[/ { s = $0 } s ~ /terminal/ && /^[[:space:]]*vt[[:space:]]*=/ { sub(/^[^=]*=[[:space:]]*/, ""); gsub(/[[:space:]]/, ""); print; exit }' "${1:-/etc/greetd/config.toml}" 2>/dev/null
}

plan_greetd() {
  section "Login screen"
  if ((DRY)); then note "would configure greetd + rei-greet"; return; fi
  pkg_installed greetd || install_pkgs greetd || { fail "greetd is needed for the login screen"; return 1; }
  pkg_installed greetd || { fail "greetd is not installed"; return 1; }
  local gs_dst=/usr/local/lib/rei/greet-session
  if [ ! -f "$gs_dst" ] || ! cmp -s "$ROOT/installer/greetd/greet-session" "$gs_dst"; then
    asroot mkdir -p /usr/local/lib/rei || { fail "could not create /usr/local/lib/rei"; return 1; }
    asroot install -Dm755 "$ROOT/installer/greetd/greet-session" "$gs_dst" || { fail "could not install greet-session"; return 1; }
    fixed "installed greet-session"
  else pass "greet-session up to date"; fi
  local is_dst=/usr/local/lib/rei/install-system.sh
  if [ ! -f "$is_dst" ] || ! cmp -s "$ROOT/installer/greetd/install-system.sh" "$is_dst"; then
    asroot mkdir -p /usr/local/lib/rei || { fail "could not create /usr/local/lib/rei"; return 1; }
    asroot install -Dm755 "$ROOT/installer/greetd/install-system.sh" "$is_dst" || { fail "could not install install-system.sh"; return 1; }
    fixed "installed install-system.sh"
  else pass "install-system.sh up to date"; fi
  local conf=/etc/greetd/config.toml
  # The greeter user must really exist (greetd has no user named greetd; the
  # candidates below mirror installer/greetd/install-system.sh's greeter_user).
  local g vt
  g="$(greeter_user)" || { fail "greetd has no greeter user"; return 1; }
  case $g in ''|*[!A-Za-z0-9._-]*) fail "greetd greeter user has an unsafe name: $g"; return 1 ;; esac
  vt=2
  if [ -f "$conf" ]; then
    vt="$(greetd_vt)"
    [ -n "$vt" ] || vt=2
  fi
  case $vt in ''|*[!0-9]*) vt=2 ;; esac
  local base=/var/lib/rei-greet
  asroot install -d -m755 "$base" || { fail "could not create $base"; return 1; }
  asroot install -d -m755 -o "$TARGET_USER" -g "$(id -gn "$TARGET_USER")" "$base/look" 2>/dev/null || true
  asroot install -d -m700 -o "$g" -g "$(id -gn "$g")" "$base/state" 2>/dev/null || true
  asroot install -d -m755 -o "$g" -g "$(id -gn "$g")" "$base/log" 2>/dev/null || true
  local runit_dir=""
  for d in /var/service /run/runit/service /etc/runit/runsvdir/current /etc/runit/runsvdir/default; do
    [ -d "$d" ] && { runit_dir="$d"; break; }
  done
  runit_dir="${runit_dir:-/var/service}"
  # Without logind/elogind seat, the greeter needs seatd group access.
  if [ ! -d /run/systemd/seats ] && [ ! -d /run/elogind/seats ]; then
    local grp
    for grp in _seatd seat; do
      if getent group "$grp" >/dev/null; then
        if ! id -nG "$g" | tr ' ' '\n' | grep -qx "$grp"; then
          asroot usermod -aG "$grp" "$g" && fixed "added $g to $grp" || warn "could not add $g to $grp"
        fi
        [ -d /etc/sv/seatd ] && [ -d "$runit_dir" ] && [ ! -e "$runit_dir/seatd" ] && asroot ln -s /etc/sv/seatd "$runit_dir/seatd" && fixed "enabled seatd"
        break
      fi
    done
  fi
  printf '%s\n' "# rei: login screen (installer; manual undo reverses this)" \
    "[terminal]" "vt = $vt" "" "[default_session]" \
    'command = "/usr/local/lib/rei/greet-session"' "user = \"$g\"" > "$TMPDIR_INSTALL/config.toml"
  if [ ! -f "$conf" ]; then
    asroot install -Dm644 "$TMPDIR_INSTALL/config.toml" "$conf" || { fail "could not create $conf"; return 1; }
    fixed "created $conf"
  elif ! cmp -s "$TMPDIR_INSTALL/config.toml" "$conf"; then
    [ -f "$conf.rei-orig" ] || asroot cp -p "$conf" "$conf.rei-orig" || { fail "could not back up $conf"; return 1; }
    asroot install -Dm644 "$TMPDIR_INSTALL/config.toml" "$conf" || { fail "could not install $conf"; return 1; }
    fixed "updated $conf (backup: $conf.rei-orig)"
  else pass "greetd config up to date"; fi

  # Verify before touching the running display manager. A broken greeter here would strand logins.
  local greet_bin=/usr/local/bin/rei-greet
  [ -x "$greet_bin" ] || { fail "rei-greet is not installed at $greet_bin (build/install must succeed first)"; return 1; }
  [ -x "$gs_dst" ] || { fail "greet-session is missing or not executable: $gs_dst"; return 1; }
  [ -f "$conf" ] || { fail "greetd config missing: $conf"; return 1; }
  grep -q 'command = "/usr/local/lib/rei/greet-session"' "$conf" || { fail "greetd config does not point at rei-greet session: $conf"; return 1; }
  [ -d /etc/sv/greetd ] || { fail "runit service /etc/sv/greetd is missing; install greetd's runit files first"; return 1; }
  if [ -L "$runit_dir/greetd" ] || [ -d "$runit_dir/greetd" ]; then
    pass "greetd already enabled"
  else
    local s
    for s in sddm gdm lightdm lxdm ly emptty cosmic-greeter plasmalogin display-manager xdm slim; do
      if [ -L "$runit_dir/$s" ] || [ -e "$runit_dir/$s" ]; then
        asroot rm -f "$runit_dir/$s" && fixed "removed conflicting DM: $s" || { fail "could not remove conflicting DM: $s"; return 1; }
      fi
    done
    asroot ln -sf /etc/sv/greetd "$runit_dir/greetd" || { fail "could not enable greetd"; return 1; }
    fixed "enabled greetd"
  fi
  # Start/restart only after verification succeeded.
  if command -v sv >/dev/null 2>&1 && command -v pgrep >/dev/null 2>&1 && pgrep -x runsvdir >/dev/null 2>&1; then
    asroot sv restart "$runit_dir/greetd" >/dev/null 2>&1 && fixed "restarted greetd" || asroot sv up "$runit_dir/greetd" >/dev/null 2>&1 && fixed "started greetd" || warn "greetd enabled but could not be started now"
  else
    warn "greetd enabled; it will start at next boot (runit not running here)"
  fi
}

plan_build() {
  section "Build"
  if ((DRY)); then note "would build and install REI to /usr/local"; return; fi
  command -v meson >/dev/null 2>&1 || { fail "meson is not installed (package install failed?)"; return; }
  command -v ninja >/dev/null 2>&1 || { fail "ninja is not installed (package install failed?)"; return; }
  cd "$ROOT"
  if [ -f build/build.ninja ]; then
    meson setup --reconfigure build --prefix=/usr/local -Dbuildtype=release -Db_lto=true >/dev/null || { fail "meson setup failed"; return 1; }
  else
    meson setup build --prefix=/usr/local -Dbuildtype=release -Db_lto=true || { fail "meson setup failed"; return 1; }
  fi
  ninja -C build || { fail "build failed"; return 1; }
  if [ "$EUID_NOW" -eq 0 ] || [ -w /usr/local/bin ]; then meson install -C build || { fail "meson install failed"; return 1; }
  else asroot meson install -C build || { fail "meson install failed"; return 1; }; fi
  [ "$EUID_NOW" -eq 0 ] && [ -f build/meson-logs/install-log.txt ] && chown_target build/meson-logs/install-log.txt
  if env HOME="$TARGET_HOME" XDG_DATA_HOME="$DATA" "$ROOT/scripts/install-desktop-entries.sh" >/dev/null 2>&1; then
    note "application menu entries installed"
  else warn "could not install application menu entries"; fi
}

plan_verify() {
  section "Verification"
  if ((DRY)); then note "would verify packages, programs, services and binaries"; return; fi
  local -a critical=(dbus elogind NetworkManager polkit bluez pipewire wireplumber mangowc foot tmux)
  local p
  for p in "${critical[@]}"; do pkg_installed "$p" && pass "package $p" || fail "package $p is not installed"; done
  local t
  for t in mango foot tmux pipewire wireplumber wpctl pactl bluetoothctl nmcli pkaction loginctl dbus-daemon dbus-run-session sv jq grim slurp wl-copy wl-paste cliphist playerctl brightnessctl matugen python3; do
    command -v "$t" >/dev/null 2>&1 && pass "program $t" || fail "program missing: $t"
  done

  local runit_dir=""
  for d in /var/service /run/runit/service /etc/runit/runsvdir/current /etc/runit/runsvdir/default; do
    [ -d "$d" ] && { runit_dir="$d"; break; }
  done
  runit_dir="${runit_dir:-/var/service}"
  local name label
  for name in dbus elogind NetworkManager polkitd bluetoothd; do
    case "$name" in dbus) label="D-Bus" ;; elogind) label="elogind" ;;
      NetworkManager) label="NetworkManager" ;; polkitd) label="Polkit" ;; bluetoothd) label="Bluetooth" ;; esac
    if [ ! -d "/etc/sv/$name" ]; then fail "$label: no runit service"
    elif [ -L "$runit_dir/$name" ] && [ -d "$runit_dir/$name" ]; then pass "$label enabled"
    else fail "$label: service not enabled"; fi
  done
  [ -f "$CONFIG/mango/config.toml" ] && pass "MangoWC config" || fail "MangoWC config missing"
  [ -f "$CONFIG/foot/foot.ini" ] && pass "foot config" || fail "foot config missing"
  [ -f "$CONFIG/tmux/tmux.conf" ] && pass "tmux config" || fail "tmux config missing"
  for f in "$ROOT/installer/fonts"/*; do
    [ -f "$f" ] || continue
    [ -f "/usr/local/share/fonts/rei/$(basename "$f")" ] && pass "font $(basename "$f")" || fail "font missing: $(basename "$f")"
  done
  [ -x "$RUNTIME/scripts/watchdog.sh" ] && pass "shell runtime files" || fail "shell runtime files missing: $RUNTIME"
  local b
  for b in rei rei-settings rei-tools rei-lock rei-greet; do
    [ -x "/usr/local/bin/$b" ] || command -v "$b" >/dev/null 2>&1 && pass "binary $b" || fail "binary missing: $b"
  done
  command -v rei >/dev/null 2>&1 && pass "rei in PATH" || warn "rei is not in PATH"
}

# uninstall
uninstall() {
  section "Uninstall"
  note "removing REI binaries and session entries"
  local b
  for b in rei rei-settings rei-tools rei-lock rei-greet; do
    [ -e "/usr/local/bin/$b" ] && { asroot rm -f "/usr/local/bin/$b"; fixed "removed /usr/local/bin/$b"; }
  done
  for f in /etc/greetd/config.toml.rei-orig; do
    [ -f "$f" ] && { asroot mv "$f" /etc/greetd/config.toml; fixed "restored /etc/greetd/config.toml"; }
  done
  if [ -f /etc/greetd/config.toml ] && grep -q '^# rei: login screen (installer;' /etc/greetd/config.toml 2>/dev/null && [ ! -f /etc/greetd/config.toml.rei-orig ]; then
    asroot rm -f /etc/greetd/config.toml && fixed "removed rei-generated /etc/greetd/config.toml"
    local runit_dir="" d
    for d in /var/service /run/runit/service /etc/runit/runsvdir/current /etc/runit/runsvdir/default; do
      [ -d "$d" ] && { runit_dir="$d"; break; }
    done
    if [ -n "$runit_dir" ] && [ -L "$runit_dir/greetd" ]; then
      asroot rm -f "$runit_dir/greetd" && fixed "disabled greetd service (no previous greetd config to restore)"
    fi
    note "re-enable your previous display manager if you had one"
  fi
  if [ -d "$RUNTIME" ]; then rm -rf "$RUNTIME"; fixed "removed $RUNTIME"; fi
  if [ -d /usr/local/share/fonts/rei ]; then
    asroot rm -rf /usr/local/share/fonts/rei; fixed "removed /usr/local/share/fonts/rei"
    command -v fc-cache >/dev/null 2>&1 && asroot fc-cache -f >/dev/null 2>&1 || true
  fi
  if [ -d /usr/local/lib/rei ]; then
    asroot rm -rf /usr/local/lib/rei; fixed "removed /usr/local/lib/rei"
  fi
  for f in "$DATA/applications"/rei-*.desktop; do
    [ -e "$f" ] && { rm -f "$f"; fixed "removed $f"; }
  done
  note "user configuration left in place: $CONFIG/mango, $DATA/rei"
  summary
}

summary() {
  local k m PASS=0 FIXED=0 WARNING=0 FAILED=0
  local -a FAILURES=()
  while read -r k m; do
    case "$k" in
      p) PASS=$((PASS + 1)) ;;
      f) FIXED=$((FIXED + 1)) ;;
      w) WARNING=$((WARNING + 1)) ;;
      e) FAILED=$((FAILED + 1)); FAILURES+=("$m") ;;
    esac
  done <"$STATUS"
  ((STAGES)) && printf '\n  %b%s%b %b100%%%b\n' "$C_ACCENT" "$(bar 100 32)" "$C_RESET" "$C_DIM" "$C_RESET"
  printf '\n%b%s%b %d passed, %d fixed, %d warning(s), %d failed\n' "$C_BOLD$C_BRIGHT_CYAN" "$B_DIAMOND" "$C_RESET" "$PASS" "$FIXED" "$WARNING" "$FAILED"
  if ((FAILED)); then
    printf 'Failed checks:\n' >&2
    printf '   %s\n' "${FAILURES[@]}" >&2
    printf 'Fix the failures and run the installer again (it is safe to repeat).\n' >&2
    exit 1
  fi
}

# run
TMPDIR_INSTALL="$(mktemp -d)"
trap 'root_stop; [ -t 1 ] && printf "\e[?25h"; rm -rf "$TMPDIR_INSTALL"' EXIT
if [ -z "${XDG_RUNTIME_DIR:-}" ]; then
  if [ -d "/run/user/$(id -u)" ]; then export XDG_RUNTIME_DIR="/run/user/$(id -u)"
  else export XDG_RUNTIME_DIR="$TMPDIR_INSTALL/xdg-runtime"; mkdir -p -m 700 "$XDG_RUNTIME_DIR"; fi
fi
mkdir -p "$CACHE"; : >"$LOG" 2>/dev/null || true; : >"$STATUS"

detect_void

if ((UNINSTALL)); then
  uninstall
  exit 0
fi

((DRY)) && say "dry run: nothing will be changed" || say "installing REI"

((DRY)) || root_begin
STAGES=10
stage Repositories plan_repos
stage Packages plan_packages
stage Services plan_services
stage Audio plan_audio
stage PAM plan_pam
stage Fonts plan_fonts
stage Configuration plan_config
stage Build plan_build
stage "Login screen" plan_greetd
stage Verification plan_verify
summary

if ((DRY)); then
  note "dry run: nothing was changed"
  exit 0
fi

printf '\nInstallation complete.\n'
printf 'Next steps:\n'
printf '   %b·%b log out and pick "rei (MangoWC)" in your display manager, or run: mango\n' "$C_DIM" "$C_RESET"
printf '   %b·%b audio starts with the session (PipeWire, from the MangoWC exec_once)\n' "$C_DIM" "$C_RESET"
printf '   %b·%b login screen: rei-greet in greetd (starts at next boot)\n' "$C_DIM" "$C_RESET"
printf '   %b·%b update later: rei update\n' "$C_DIM" "$C_RESET"

}
