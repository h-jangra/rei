#!/bin/sh
# The list parsing of scripts/autostart.sh: what starts, what is skipped, how the workspace is read.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
data="$tmp/data"
state="$tmp/state"
mkdir -p "$data/rei" "$state/rei"
printf '%s\n' \
    '# comment' \
    '1	2	Firefox	f	firefox' \
    '0	3	Off	x	never' \
    '1	abc	Bad ws	i	true' \
    '	5	No flag	i	true' \
    '1	1	No cmd	i	' \
    '1	99	Clamped	i	top' >"$data/rei/autostart.tsv"
got=$(HOME="$tmp" XDG_DATA_HOME="$data" XDG_STATE_HOME="$state" "$root/scripts/autostart.sh" --list)
want=$(printf '1\t2\tFirefox\tfirefox\n1\t0\tBad ws\ttrue\n1\t20\tClamped\ttop')
[ "$got" = "$want" ] || {
    printf 'autostart --list differs\ngot:\n%s\nwant:\n%s\n' "$got" "$want" >&2
    exit 1
}
