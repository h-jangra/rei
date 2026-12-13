#!/usr/bin/env bash
# Builds and runs the Phone Share test (src/phone_share.h). Also run by `meson test -C build`.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
g++ -std=c++20 -O1 -Wall -Wextra -pthread -fsanitize=address,undefined "$here/test_phone.cpp" -o "$out/test_phone"
"$out/test_phone"
