#!/usr/bin/env bash
# rei update: brings the shell's git checkout to the latest published version, rebuilds it and
# refreshes the installed runtime files (~/.local/share/rei/runtime). Only the shell's own
# code and assets change; the user's settings (~/.local/share/rei), the dotfiles and every
# compositor config are never touched.
#
#   rei update              look for a newer version; show what changed and ask before applying it
#   rei update --check      only say whether there is one
#   rei update -y           apply it without asking
#   rei update --rollback   go back to the version and the build that ran before the last update
# It follows the `stable` branch of the checkout's own `origin` (`main` when there is no `stable`); REI_BRANCH picks another.
set -euo pipefail

REPO_URL="https://github.com/h-jangra/rei"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT="${REI_SOURCE:-}"
[ -n "$PROJECT" ] || [ ! -f "$HERE/../source-dir" ] || PROJECT="$(cat "$HERE/../source-dir")"
[ -n "$PROJECT" ] || PROJECT="$(cd "$HERE/.." && pwd)"
BUILD="$PROJECT/build"
ROLLBACK="$BUILD/.rollback"
BINS=(rei rei-settings rei-tools rei-lock rei-greet rei-player rei-files rei-text rei-images rei-calculator rei-viewer rei-videos rei-software rei-portal-filechooser)

if [ -t 1 ]; then B=$'\e[1m'; G=$'\e[32m'; R=$'\e[31m'; N=$'\e[0m'; else B= G= R= N=; fi
die() { echo "${R}error:${N} $*" >&2; exit 1; }
say() { echo "${B}==>${N} $*"; }
git() { command git --no-pager -C "$PROJECT" "$@"; }  # (no pager: a machine without less would fail on git log)

CHECK=0 YES=0 BACK=0
for a in "$@"; do
    case "$a" in
        --check) CHECK=1 ;;
        -y|--yes) YES=1 ;;
        --rollback) BACK=1 ;;
        -h|--help) sed -n '2,9p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $a (try --help)" ;;
    esac
done

restore_bins() { for b in "${BINS[@]}"; do [ -f "$ROLLBACK/$b" ] && install -m755 "$ROLLBACK/$b" "$BUILD/$b"; done; return 0; }
restart_hint() { echo "Restart the shell to load it: SUPER + R, or  rei restart"; }
version() { tr -d '[:space:]' < "$PROJECT/VERSION" 2>/dev/null || git rev-parse --short HEAD; }

[ -d "$PROJECT/.git" ] || die "$PROJECT is not a git checkout: install with  git clone <repository> <folder>  and run install.sh"
command -v git >/dev/null || die "git is needed"
command -v ninja >/dev/null || die "ninja is needed (the installer sets it up)"

if [ "$BACK" = 1 ]; then
    [ -f "$ROLLBACK/commit" ] || die "there is no previous version to go back to"
    [ -z "$(git status --porcelain --untracked-files=no)" ] || die "you have uncommitted changes here: commit or stash them first (rollback would erase them)"
    git reset --hard "$(cat "$ROLLBACK/commit")" >/dev/null
    restore_bins
    (meson install -C "$BUILD" ${DESTDIR:+--destdir "$DESTDIR"} || sudo meson install -C "$BUILD" ${DESTDIR:+--destdir "$DESTDIR"}) || true
    "$PROJECT/scripts/install-runtime.sh" "$PROJECT" || true
    say "went back to $(version)"
    restart_hint
    exit 0
fi

git remote get-url origin >/dev/null 2>&1 || die "this checkout has no 'origin' remote to update from ($REPO_URL)"
say "installed: $(version). Looking for news on origin ..."
git fetch --quiet --prune origin || die "could not reach the repository (no network, or it is private)"
BRANCH="${REI_BRANCH:-}"
if [ -z "$BRANCH" ]; then
    if git rev-parse --verify --quiet "refs/remotes/origin/stable" >/dev/null; then BRANCH=stable; else BRANCH=main; fi
fi
git rev-parse --verify --quiet "refs/remotes/origin/$BRANCH" >/dev/null || die "origin has no branch '$BRANCH'"
TARGET="origin/$BRANCH"

BEHIND="$(git rev-list --count "HEAD..$TARGET")"
AHEAD="$(git rev-list --count "$TARGET..HEAD")"
if [ "$BEHIND" = 0 ]; then
    [ "$AHEAD" = 0 ] && say "${G}you are up to date${N} ($(version))" || say "nothing newer on $TARGET (this checkout has $AHEAD commit(s) of its own)"
    exit 0
fi
[ "$AHEAD" = 0 ] || die "this checkout has $AHEAD commit(s) that $TARGET does not: update it by hand (git pull --rebase) so they are not lost"
say "${G}$BEHIND new commit(s)${N} on $TARGET:"
git log --max-count=20 --format='  %h %s' "HEAD..$TARGET"  # (not piped into head: with pipefail the SIGPIPE ended the whole script when more than 20 commits were new)
[ "$BEHIND" -le 20 ] || echo "  ... and $((BEHIND - 20)) more"
[ "$CHECK" = 0 ] || exit 0

# Files of the shell edited here would be overwritten: they are set aside with
# `git stash` once the update is confirmed, and can be brought back afterwards.
CHANGED="$(git status --porcelain --untracked-files=no)"
if [ -n "$CHANGED" ]; then
    echo "${R}These files of the shell were changed here:${N}"
    echo "$CHANGED" | sed 's/^/  /'
    echo "The update would overwrite them, so it sets them aside first (git stash) and keeps going."
fi
if [ "$YES" = 0 ]; then
    [ -t 0 ] || die "it asks before updating: run it in a terminal, or add -y"
    read -r -p "Update now? Only the shell's code and assets change; your settings and dotfiles stay. [y/N] " ans
    case "$ans" in y|Y|yes|s|S|si) ;; *) echo "nothing changed"; exit 0 ;; esac
fi
STASHED=0
if [ -n "$CHANGED" ]; then
    git stash push --quiet -m "rei update $(date +%F-%H%M)" || die "could not set the changed files aside (git stash)"
    STASHED=1
fi

say "keeping the current version and build for --rollback"
PREV="$(git rev-parse HEAD)"
rm -rf "$ROLLBACK"; mkdir -p "$ROLLBACK"
echo "$PREV" > "$ROLLBACK/commit"
for b in "${BINS[@]}"; do [ -f "$BUILD/$b" ] && cp -p "$BUILD/$b" "$ROLLBACK/$b"; done

say "pulling"
git merge --ff-only --quiet "$TARGET" || { [ "$STASHED" = 1 ] && git stash pop --quiet; die "the fast-forward was refused"; }

say "building"
cd "$PROJECT"
if ! { if [ -d "$BUILD" ]; then meson setup --reconfigure "$BUILD" --prefix="${PREFIX:-/usr/local}" -Dbuildtype=release -Db_lto=true >/dev/null; else meson setup "$BUILD" --prefix="${PREFIX:-/usr/local}" -Dbuildtype=release -Db_lto=true; fi; } || ! ninja -C "$BUILD"; then
    echo "${R}the build failed:${N} going back to the previous version" >&2
    restore_bins
    git reset --hard "$PREV" >/dev/null
    if [ "$STASHED" = 1 ] && ! git stash pop --quiet; then
        echo "${R}your changes could not come back cleanly: they are kept in git stash${N} (git -C \"$PROJECT\" stash list)" >&2
    fi
    exit 1
fi
say "installing"
if ! (meson install -C "$BUILD" ${DESTDIR:+--destdir "$DESTDIR"} || sudo meson install -C "$BUILD" ${DESTDIR:+--destdir "$DESTDIR"}); then
    echo "${R}install failed:${N} going back to the previous version" >&2
    restore_bins
    git reset --hard "$PREV" >/dev/null
    if [ "$STASHED" = 1 ] && ! git stash pop --quiet; then
        echo "${R}your changes could not come back cleanly: they are kept in git stash${N} (git -C \"$PROJECT\" stash list)" >&2
    fi
    (meson install -C "$BUILD" ${DESTDIR:+--destdir "$DESTDIR"} || sudo meson install -C "$BUILD" ${DESTDIR:+--destdir "$DESTDIR"}) || true
    exit 1
fi
say "${G}updated to $(version)${N}"
"$PROJECT/scripts/install-runtime.sh" "$PROJECT" || die "the runtime files could not be refreshed"
# The programs of the shell that were built (the installer asks which ones you want: meson option `apps`): their entries in the application menu
# (the shell also does this by itself at its next start)
"$PROJECT/scripts/install-desktop-entries.sh" >/dev/null 2>&1 || true
chosen="$(meson introspect "$BUILD" --buildoptions 2>/dev/null | python3 -c 'import json, sys; print(" ".join(next((o["value"] for o in json.load(sys.stdin) if o["name"] == "apps"), [])))' 2>/dev/null || true)"
if [ -x "$BUILD/rei-player" ]; then
    echo "The programs you chose (Player, Files, Text...) are in your application menu: look for them in the launcher, or run  rei player / files / text / images / calculator / viewer / videos / software"
elif [[ "$chosen" == *player* ]]; then
    echo "Player (the music player) was not built: it needs ffmpeg, taglib and the PipeWire headers (Arch: pacman -S ffmpeg taglib pipewire; Fedora: dnf install ffmpeg-free-devel taglib-devel pipewire-devel), then  rei update  or  ninja -C $BUILD"
fi
if [ "$STASHED" = 1 ]; then
    echo "Your changes to the shell's files were set aside, not lost. To see them:  git -C \"$PROJECT\" stash show -p"
    echo "To bring them back (it may need a hand where the same lines changed):  git -C \"$PROJECT\" stash pop"
fi
restart_hint
