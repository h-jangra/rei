#!/usr/bin/env bash
set -u

ok()   { printf '[ok] %s\n' "$*"; }
warn() { printf '[warn] %s\n' "$*"; }
fix()  { printf '[fix] %s\n' "$*"; }
info() { printf '[..] %s\n' "$*"; }

have() { command -v "$1" >/dev/null 2>&1; }

RUNTIME="${XDG_RUNTIME_DIR:-/tmp}"
running() { pgrep -f "$1" >/dev/null 2>&1; }
asroot() {
  if [ "$(id -u)" -eq 0 ]; then "$@"
  elif have pkexec; then pkexec "$@"
  elif have sudo; then sudo "$@"
  else warn "pkexec/sudo not found; run as root: $*"; return 1
  fi
}
ensure_pkg() {
  local p missing=()
  have xbps-query || { warn "xbps-query not found; install by hand: $*"; return 0; }
  for p in "$@"; do xbps-query "$p" >/dev/null 2>&1 || missing+=("$p"); done
  [ "${#missing[@]}" -eq 0 ] && return 0
  fix "installing ${missing[*]}"
  asroot xbps-install -S -y "${missing[@]}"
}

TIMEOUT=""
if have timeout; then TIMEOUT="timeout 2s"
elif have gtimeout; then TIMEOUT="gtimeout 2s"
fi

run_timeout() {
  if [ -n "$TIMEOUT" ]; then $TIMEOUT "$@"; else "$@"; fi
}

echo "rei diagnose (Void/Linux)"
echo "========================="

# 1) PipeWire / WirePlumber / wpctl
echo
echo "Audio (pipewire/wireplumber/wpctl)"
ensure_pkg pipewire wireplumber
need_restart=0
if ! have wpctl; then
  warn "wpctl not found (install wireplumber)."
  need_restart=1
elif out=$(run_timeout wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null) && [ -n "$out" ]; then
  ok "wpctl responds: $out"
else
  warn "wpctl is not responding (hung or pipewire session broken)."
  need_restart=1
fi
for p in pipewire wireplumber; do
  pgrep -u "$(id -u)" -x "$p" >/dev/null 2>&1 || { warn "$p is not running"; need_restart=1; }
done
if [ "$need_restart" = 0 ]; then
  ok "pipewire, wireplumber and pipewire-pulse are running"
else
  fix "restarting pipewire/wireplumber/pipewire-pulse..."
  # Kill hung clients first so they don't hold bad state.
  pkill -u "$(id -u)" -x wpctl 2>/dev/null || true
  pkill -u "$(id -u)" -x pipewire-pulse 2>/dev/null || true
  pkill -u "$(id -u)" -x wireplumber 2>/dev/null || true
  pkill -u "$(id -u)" -x pipewire 2>/dev/null || true
  sleep 0.5
  rm -f "$RUNTIME/pipewire-0" "$RUNTIME/pipewire-0.lock" "$RUNTIME/pipewire-0-manager" "$RUNTIME/pulse/native" "$RUNTIME/pulse/pid" 2>/dev/null || true
  # Restart in dependency order. Runs as user session daemons (Void/runit typical setup).
  if have pipewire; then pipewire >/dev/null 2>&1 & disown 2>/dev/null || true; fi
  for _ in 1 2 3 4 5; do [ -S "$RUNTIME/pipewire-0" ] && break; sleep 0.2; done
  if have wireplumber && ! pgrep -u "$(id -u)" -x wireplumber >/dev/null 2>&1; then wireplumber >/dev/null 2>&1 & disown 2>/dev/null || true; fi
  if have pipewire-pulse && ! pgrep -u "$(id -u)" -x pipewire-pulse >/dev/null 2>&1; then pipewire-pulse >/dev/null 2>&1 & disown 2>/dev/null || true; fi
  sleep 1
  if out=$(run_timeout wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null); then
    ok "wpctl now responds: $out"
  else
    warn "wpctl still not responding. Check that your user PipeWire session is set up (Void: run pipewire, wireplumber, pipewire-pulse in your session/autostart)."
  fi
fi

# 2) system services (runit): install the package when missing, enable and restart
svc_fix() {  # svc_fix <label> <service> <package> <process pattern>
  local label=$1 name=$2 pkg=$3 pat=$4
  local dir="/etc/sv/$name" link="/var/service/$name"
  echo
  echo "$label ($name)"
  ensure_pkg "$pkg"
  if [ ! -d "$dir" ]; then
    warn "$name: no service in /etc/sv (is $pkg installed?)"
    return
  fi
  if [ -e "$link" ]; then
    ok "$name: enabled"
  else
    fix "$name: enabling"
    asroot ln -sf "$dir" "$link"
  fi
  if running "$pat"; then
    ok "$name: running"
    return
  fi
  fix "$name: restarting"
  asroot sv restart "$link" >/dev/null 2>&1 || asroot sv up "$link" >/dev/null 2>&1
  sleep 1
  if running "$pat"; then ok "$name: running now"; else warn "$name: still not running (as root: sv status $link)"; fi
}

svc_fix "DBus" dbus dbus 'dbus-daemon.*--system'
svc_fix "Network" NetworkManager NetworkManager '(^|/)NetworkManager( |$)'
svc_fix "Bluetooth" bluetoothd bluez 'bluetoothd'
svc_fix "Power profiles" power-profiles-daemon power-profiles-daemon 'power-profiles-daemon'

# 3) Stale rei socket / hung rei
echo
echo "rei runtime"
SOCK="$RUNTIME/rei.sock"
if [ -S "$SOCK" ]; then
  if [ -n "$TIMEOUT" ] && have rei; then
    if run_timeout rei ping >/dev/null 2>&1; then
      ok "rei is running and responds (rei.sock)"
    else
      warn "rei.sock exists but rei does not respond (hung instance)."
      PID=$(pgrep -u "$(id -u)" -x rei | head -1 || true)
      if [ -n "${PID:-}" ]; then
        fix "killing hung rei pid $PID..."
        kill -9 "$PID" 2>/dev/null || true
        rm -f "$SOCK" 2>/dev/null || true
        ok "hung rei removed; run: rei run"
      else
        fix "removing stale socket $SOCK"
        rm -f "$SOCK"
      fi
    fi
  else
    info "socket exists: $SOCK"
  fi
else
  ok "no stale rei socket"
fi

# 4) Build/install mismatch
echo
echo "rei binary"
if have rei; then
  BIN=$(command -v rei)
  ok "rei: $BIN"
  VER=$(run_timeout rei --version 2>/dev/null || true)
  [ -n "$VER" ] && info "$VER"
else
  warn "rei not found in PATH"
fi
if [ -x "./build/rei" ]; then
  BVER=$(./build/rei --version 2>/dev/null || true)
  [ -n "$BVER" ] && info "build: ./build/rei ($BVER)"
fi

echo
echo "done."
