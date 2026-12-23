#!/usr/bin/env bash
# One time: turns this folder into a git repository and publishes it on GitHub.
#   tools/setup-github.sh [--private] [name]      (name defaults to SD-BGM)
set -euo pipefail
cd "$(dirname "$0")/.."
die() { echo "setup: $*" >&2; exit 1; }
VIS=--public NAME=SD-BGM
for a in "$@"; do case "$a" in --private) VIS=--private ;; -*) die "unknown option $a" ;; *) NAME="$a" ;; esac; done
AB=https://github.com/antu2010/WiiU-AudioBridge.git

command -v git >/dev/null || die "git is not installed"
command -v gh >/dev/null || die "install the GitHub CLI: sudo apt install gh"
gh auth status >/dev/null 2>&1 || die "run: gh auth login   (being signed in to git is not enough for gh)"
[ ! -e .git ] || die "this folder is already a git repository"

git init --quiet -b main
# Use the released AudioBridge as a submodule, but only if the copy here holds nothing the release lacks.
TMP=$(mktemp -d)
git clone --quiet "$AB" "$TMP/ab"
CHANGED=$(diff -rq "$TMP/ab" audiobridge -x .git -x build -x dist -x '*.o' -x '*.a' -x '*.elf' -x '*.wms' -x '*.wps' \
    -x README.md -x LICENSE -x .sd-build-exclude || true)
rm -rf "$TMP"
if [ -z "$CHANGED" ]; then
    BACKUP="../$(basename "$PWD")-audiobridge-backup"
    [ ! -e "$BACKUP" ] || die "$BACKUP exists: move it away, delete .git here and run again"
    mv audiobridge "$BACKUP"
    git submodule add --quiet "$AB" audiobridge
    echo "AudioBridge is now a submodule (your old copy: $BACKUP)"
else
    echo "Your audiobridge/ differs from the released one, so it stays as a normal folder:"
    echo "$CHANGED"
fi

chmod +x tools/*.sh sd-bgm/tests/run_tests.sh   # zips unpacked on Windows lose this
git add -A
git status --short | awk '{print $2}' | cut -d/ -f1 | sort | uniq -c
read -r -p "Commit these and create the ${VIS#--} GitHub repository '$NAME'? [y/N] " ok
[ "$ok" = y ] || [ "$ok" = Y ] || die "stopped before committing. To start over: rm -rf .git .gitmodules"
git update-index --chmod=+x tools/*.sh sd-bgm/tests/run_tests.sh
git commit --quiet -m "SD Background Music"
gh repo create "$NAME" "$VIS" --source=. --remote=origin --push \
    --description "SD card background music plugin for Wii U (Aroma)"
echo "Done. Next: tools/release.sh 1.0.0 --dry-run"
