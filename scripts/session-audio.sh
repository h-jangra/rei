#!/bin/sh
# Starts the user audio session in order: PipeWire, then WirePlumber (the session
# manager), then the PulseAudio compatibility socket. Safe to run again: only what
# is missing is started. Called from the compositor's autostart (MangoWC exec_once).
set -u

runtime="${XDG_RUNTIME_DIR:-/tmp}"
export PIPEWIRE_RUNTIME_DIR="${PIPEWIRE_RUNTIME_DIR:-$runtime}"

# PipeWire first: the socket is the sign that this session's server is up.
if [ ! -S "$runtime/pipewire-0" ]; then
    pipewire >/dev/null 2>&1 &
    i=0
    while [ ! -S "$runtime/pipewire-0" ] && [ "$i" -lt 30 ]; do
        sleep 0.1
        i=$((i + 1))
    done
fi

# WirePlumber needs the server; it manages devices and the default nodes.
if ! pgrep -u "$(id -u)" -x wireplumber >/dev/null 2>&1; then
    wireplumber >/dev/null 2>&1 &
fi

# The PulseAudio compatibility layer. A running PulseAudio owns the socket:
# do not fight it (the installer warns about it instead of removing it).
if ! pgrep -u "$(id -u)" -x pulseaudio >/dev/null 2>&1 && [ ! -S "$runtime/pulse/native" ]; then
    pipewire-pulse >/dev/null 2>&1 &
fi
