#!/bin/sh
# Kept for the people who already use it: Player and Files are both added by install-desktop-entries.sh.
exec "$(dirname "$0")/install-desktop-entries.sh" "$@"
