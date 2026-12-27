#!/usr/bin/env bash
# Install (or update) the rei login screen: greetd starts rei-greet inside a private
# MangoWC host. Run from the repo as yourself; it asks for sudo once.
#   install-system.sh [--no-enable] [--yes] [--dry-run]
#     --no-enable: install everything, leave the current login manager and greetd config alone
#     --dry-run:   print what would happen, change nothing
# The root half (run by sudo):
#   install-system.sh --system USER --bin FILE [--prev-dm DM] [--no-enable] [--bin-only]
#   install-system.sh --uninit       greetd's config and display managers back as they were
# systemd/OpenRC switch at the next boot; runit defers via a self-removing stage-1 hook.
# The previous greetd config is kept once as config.toml.rei-orig.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BASE=/var/lib/rei-greet
LOOK=$BASE/look STATE=$BASE/state LOGD=$BASE/log
REPLACED=$BASE/replaced
CONF=/etc/greetd/config.toml
DMS=(sddm gdm lightdm lxdm ly emptty cosmic-greeter plasmalogin display-manager xdm slim)

init_kind() {
  if [[ -d /run/systemd/system ]]; then echo systemd
  elif command -v rc-update >/dev/null 2>&1 && [[ -d /etc/runlevels ]]; then echo openrc
  elif [[ -d /etc/sv ]] && runit_dir >/dev/null; then echo runit
  else echo other; fi
}
runit_dir() {
  for d in /var/service /etc/runit/runsvdir/default /run/runit/service; do
    [[ -d $d ]] && { echo "$d"; return 0; }
  done
  return 1
}
greeter_user() {
  local u
  u="$(awk -F'"' '/^[[:space:]]*\[/ { s = $0 } s ~ /default_session/ && /^[[:space:]]*user[[:space:]]*=/ { print $2; exit }' "$CONF" 2>/dev/null)"
  if [[ -n $u ]] && getent passwd "$u" >/dev/null; then echo "$u"; return; fi
  for u in greeter _greetd greetd _greeter; do getent passwd "$u" >/dev/null && { echo "$u"; return; }; done
  return 1
}
note_replaced() { install -d -m755 "$BASE"; grep -qsx "$1 $2" "$REPLACED" 2>/dev/null || echo "$1 $2" >>"$REPLACED"; }

# Without logind/elogind the greeter user needs a seat from seatd.
seat_setup() {
  local g="$1" grp
  [[ -d /run/systemd/seats || -d /run/elogind/seats ]] && return 0
  for grp in _seatd seat; do
    if getent group "$grp" >/dev/null; then
      id -nG "$g" | tr ' ' '\n' | grep -qx "$grp" || usermod -aG "$grp" "$g"
      case "$INIT" in
        openrc) rc-update add seatd default >/dev/null 2>&1 || true ;;
        runit) [[ -d /etc/sv/seatd && ! -e "$(runit_dir)/seatd" ]] && ln -s /etc/sv/seatd "$(runit_dir)/" || true ;;
        systemd) systemctl enable seatd.service >/dev/null 2>&1 || true ;;
      esac
      echo "seat: $g joins $grp (seatd)"
      return 0
    fi
  done
  echo "no logind, elogind or seatd: the login screen has no seat (the text login takes over)" >&2
}

# runit starts/stops a service as soon as its link comes or goes, so a switch now would end
# the running session: defer it to a stage-1 hook at the next boot, which removes itself.
RUNIT_HOOK=/etc/runit/core-services/90-rei-greetd.sh
runit_switch() {
  if [[ -d /etc/runit/core-services ]]; then
    { echo "# rei: switches the login manager at this boot (install-system.sh), then removes itself"
      printf '%s\n' "$@"
      echo "rm -f $RUNIT_HOOK"; } >"$RUNIT_HOOK.new" && mv -f "$RUNIT_HOOK.new" "$RUNIT_HOOK"
    echo "runit: the login manager switches at the next boot (this session is untouched)"
  else
    local c
    for c in "$@"; do sh -c "$c"; done
    echo "runit: switched now"
  fi
}

enable_greetd() {
  local s d prev lines=()
  case "$INIT" in
    systemd)
      prev="$(basename "$(readlink /etc/systemd/system/display-manager.service 2>/dev/null)" .service)"
      [[ -n $prev && $prev != greetd ]] && note_replaced systemd "$prev"
      systemctl enable -f greetd.service
      echo "greetd: the login manager from the next boot (this session is untouched)" ;;
    openrc)
      [[ -x /etc/init.d/greetd ]] || { echo "no /etc/init.d/greetd: install greetd's OpenRC script first" >&2; return 1; }
      for s in "${DMS[@]}"; do
        if [[ -e /etc/runlevels/default/$s ]]; then
          rc-update del "$s" default >/dev/null && note_replaced openrc "$s"
        fi
      done
      rc-update add greetd default >/dev/null
      echo "greetd: in the default runlevel from the next boot (this session is untouched)" ;;
    runit)
      [[ -d /etc/sv/greetd ]] || { echo "no /etc/sv/greetd: install greetd" >&2; return 1; }
      d="$(runit_dir)"
      [[ -L $d/greetd ]] && { echo "runit: greetd is already the login manager"; return 0; }
      for s in "${DMS[@]}"; do
        [[ -L $d/$s ]] && { lines+=("rm -f '$d/$s'"); note_replaced runit "$s"; }
      done
      lines+=("ln -s /etc/sv/greetd '$d/greetd'")
      runit_switch "${lines[@]}" ;;
    *) echo "unknown init system: enable the greetd service yourself" >&2 ;;
  esac
}

uninit() {
  local kind s d lines=() found=0
  INIT="$(init_kind)"
  if [[ -f $CONF.rei-orig ]]; then
    cp -p "$CONF.rei-orig" "$CONF"
    echo "greetd config restored from $CONF.rei-orig"
  elif head -n1 "$CONF" 2>/dev/null | grep -q '^# rei:'; then
    rm -f "$CONF"  # there was no greetd config before ours; ours must not outlive the undo
    echo "greetd config removed (there was none before rei)"
  fi
  case "$INIT" in
    systemd)
      if [[ -r $REPLACED ]]; then
        while read -r kind s; do
          if [[ $kind == systemd && $s =~ ^[A-Za-z0-9_.@-]+$ ]] && systemctl enable -f "$s.service"; then
            echo "systemd: $s is the display manager again"; found=1
          fi
        done <"$REPLACED"
      fi
      if (( !found )) && systemctl is-enabled greetd.service >/dev/null 2>&1; then
        systemctl disable greetd.service >/dev/null 2>&1 && echo "systemd: greetd is no longer the display manager"
      fi ;;
    openrc)
      rc-update del greetd default >/dev/null 2>&1 || true
      if [[ -r $REPLACED ]]; then
        while read -r kind s; do
          [[ $kind == openrc && $s =~ ^[A-Za-z0-9_.@-]+$ ]] && rc-update add "$s" default >/dev/null 2>&1 && echo "openrc: $s back in the default runlevel"
        done <"$REPLACED"
      fi ;;
    runit)
      d="$(runit_dir)"
      lines=("rm -f '$d/greetd'")
      if [[ -r $REPLACED ]]; then
        while read -r kind s; do
          [[ $kind == runit && $s =~ ^[A-Za-z0-9_.@-]+$ && -d /etc/sv/$s ]] && lines+=("ln -s '/etc/sv/$s' '$d/'")
        done <"$REPLACED"
      fi
      runit_switch "${lines[@]}" ;;
  esac
  return 0
}

relabel() { command -v restorecon >/dev/null 2>&1 && restorecon -R "$@" 2>/dev/null || true; }

system() {
  local user="" bin="" enable=1 only=0
  while (($#)); do
    case "$1" in
      --system) user="$2"; shift ;;
      --bin) bin="$2"; shift ;;
      --no-enable) enable=0 ;;
      --bin-only) only=1 ;;
      --prev-dm) shift ;;
      *) echo "unknown: $1" >&2; exit 2 ;;
    esac
    shift
  done
  ((EUID == 0)) || { echo "install-system.sh --system runs as root" >&2; exit 1; }
  [[ $user =~ ^[a-z_][a-z0-9_.-]*\$?$ ]] && getent passwd "$user" >/dev/null || { echo "no such user: $user" >&2; exit 1; }
  if [[ -n $bin ]]; then
    install -Dm755 "$bin" /usr/local/bin/.rei-greet.new && mv -f /usr/local/bin/.rei-greet.new /usr/local/bin/rei-greet
    relabel /usr/local/bin/rei-greet
  fi
  ((only)) && return 0
  command -v greetd >/dev/null || { echo "greetd is not installed" >&2; exit 1; }
  INIT="$(init_kind)"
  local g gg
  g="$(greeter_user)" || { echo "greetd has no greeter user" >&2; exit 1; }
  gg="$(id -gn "$g")"
  install -d -m755 "$BASE"
  install -d -m755 -o "$user" -g "$(id -gn "$user")" "$LOOK"
  install -d -m700 -o "$g" -g "$gg" "$STATE"
  install -d -m755 -o "$g" -g "$gg" "$LOGD"
  if [[ ! -e $STATE/last && ! -L $STATE/last ]]; then
    local tmp ses=""
    tmp="$(mktemp "$BASE/.last.XXXXXX")"
    for f in /usr/share/wayland-sessions/*.desktop; do
      [[ -e $f ]] || continue
      ses="$(basename "$f" .desktop)"
      [[ $ses == mango ]] && break
      ses=""  # only mango is seeded; greet.cpp falls back to mango either way
    done
    printf '%s\n%s\n' "$user" "$ses" >"$tmp" && chown "$g:$gg" "$tmp" && chmod 600 "$tmp" && mv -fT "$tmp" "$STATE/last" || rm -f -- "$tmp"
  fi
  local gs_src="$ROOT/installer/greetd/greet-session"
  [[ -f $gs_src ]] || gs_src="$(dirname "${BASH_SOURCE[0]}")/greet-session"
  [[ -f $gs_src ]] || { echo "greet-session source is missing: $gs_src" >&2; exit 1; }
  install -Dm755 "$gs_src" /usr/local/lib/rei/greet-session
  seat_setup "$g"
  mkdir -p /etc/greetd
  if [[ -f $CONF ]] && ! head -n1 "$CONF" | grep -q '^# rei:' && [[ ! -e $CONF.rei-orig ]]; then
    cp -p "$CONF" "$CONF.rei-orig"
  fi
  local vt=""
  vt="$(awk '/^[[:space:]]*\[/ { s = $0 } s ~ /terminal/ && /^[[:space:]]*vt[[:space:]]*=/ { sub(/^[^=]*=[[:space:]]*/, ""); print; exit }' "$CONF.rei-orig" 2>/dev/null)"
  [[ $vt =~ ^([0-9]+|\"[a-z]+\")$ ]] || vt=1
  [[ $INIT != systemd && $vt == 1 ]] && vt=7
  printf '%s\n' "# rei: the login screen (install-system.sh; --uninit puts the old file back)" \
    "[terminal]" "vt = $vt" "" "[default_session]" "command = \"/usr/local/lib/rei/greet-session\"" "user = \"$g\"" >"$CONF.new"
  mv -f "$CONF.new" "$CONF"
  relabel "$BASE" /usr/local/lib/rei /etc/greetd

  # Never touch the running display manager unless the greeter is fully installed and runnable.
  [[ -x /usr/local/bin/rei-greet ]] || { echo "rei-greet is missing or not executable: /usr/local/bin/rei-greet" >&2; exit 1; }
  [[ -x /usr/local/lib/rei/greet-session ]] || { echo "greet-session is missing or not executable: /usr/local/lib/rei/greet-session" >&2; exit 1; }
  [[ -f $CONF ]] || { echo "greetd config missing: $CONF" >&2; exit 1; }
  grep -q '^command = "/usr/local/lib/rei/greet-session"$' "$CONF" || { echo "greetd config does not point at rei-greet session: $CONF" >&2; exit 1; }
  case "$INIT" in
    runit) [[ -d /etc/sv/greetd ]] || { echo "runit service /etc/sv/greetd is missing; install greetd's runit files first" >&2; exit 1; } ;;
  esac
  ((enable)) && enable_greetd
  return 0
}

if [[ ${1:-} == --system ]]; then
  system "$@"
  exit 0
fi
if [[ ${1:-} == --uninit ]]; then
  ((EUID == 0)) || { echo "install-system.sh --uninit runs as root: sudo installer/greetd/install-system.sh --uninit" >&2; exit 1; }
  uninit
  exit 0
fi

ENABLE=() YES=0 DRY=0
for a in "$@"; do
  case "$a" in
    --no-enable) ENABLE=(--no-enable) ;;
    -y | --yes) YES=1 ;;
    --dry-run) DRY=1 ;;
    *) echo "unknown: $a" >&2; exit 2 ;;
  esac
done
GREET="$ROOT/build/rei-greet"
if ((DRY)); then
  echo "dry run: would install $GREET to /usr/local/bin/rei-greet,"
  echo "  greet-session to /usr/local/lib/rei/,"
  echo "  create $BASE/{look,state,log}, and point $CONF at rei-greet (backup: $CONF.rei-orig)"
  echo "  init: $(init_kind); greeter user: $(greeter_user 2>/dev/null || echo none found)"
  (( ${#ENABLE[@]} )) && echo "  --no-enable: the login manager and greetd config stay untouched"
  exit 0
fi
((EUID != 0)) || { echo "run it as yourself: it asks for the password itself" >&2; exit 1; }
if ((!YES)) && [[ -t 0 && -t 1 ]]; then
  read -r -p "Install the rei login screen? It replaces the current login manager from the next boot and needs sudo. [y/N] " a || a=n
  [[ $a =~ ^[yY] ]] || { echo "cancelled"; exit 1; }
fi
SU=sudo
command -v sudo >/dev/null || SU=doas
if ! command -v greetd >/dev/null; then
  if command -v pacman >/dev/null; then $SU pacman -S --needed --noconfirm greetd greetd-agreety
  elif command -v dnf >/dev/null; then $SU dnf install -y greetd
  elif command -v apt-get >/dev/null; then $SU apt-get install -y greetd
  elif command -v zypper >/dev/null; then $SU zypper --non-interactive install greetd
  elif command -v xbps-install >/dev/null; then $SU xbps-install -y greetd
  elif command -v apk >/dev/null; then $SU apk add greetd greetd-agreety
  else echo "install greetd with your package manager first" >&2; exit 1; fi
fi
[[ -x $GREET ]] || {
  if [[ -f $ROOT/build/build.ninja ]]; then ninja -C "$ROOT/build" rei-greet; fi
  [[ -x $GREET ]] || { echo "no $GREET: build it first (meson setup build && ninja -C build rei-greet)" >&2; exit 1; }
}
$SU "$ROOT/installer/greetd/install-system.sh" --system "$(id -un)" --bin "$GREET" "${ENABLE[@]}"
"$GREET" --sync >/dev/null 2>&1 || true
echo "login screen: rei-greet in greetd ($("$GREET" --version))"
echo "It takes over at the next boot; this session is untouched. Undo: sudo installer/greetd/install-system.sh --uninit"
