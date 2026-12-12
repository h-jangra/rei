#!/usr/bin/env bash
# Compatibility wrapper: the canonical installer is the repo-root install.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
exec "$ROOT/install.sh" "$@"
