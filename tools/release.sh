#!/usr/bin/env bash
# Makes a release: test, bump the version, build, zip, commit, tag, push, publish on GitHub.
#   tools/release.sh patch|minor|major|X.Y.Z [--dry-run] [--yes] [--skip-tests]
# --dry-run builds and zips but changes, pushes and publishes nothing.
set -euo pipefail
cd "$(dirname "$0")/.."
die() { echo "release: $*" >&2; exit 1; }

BUMP="" DRY=0 YES=0 TESTS=1
for a in "$@"; do
    case "$a" in
        --dry-run) DRY=1 ;;
        --yes) YES=1 ;;
        --skip-tests) TESTS=0 ;;
        -*) die "unknown option $a" ;;
        *) BUMP="$a" ;;
    esac
done
[ -n "$BUMP" ] || die "usage: tools/release.sh patch|minor|major|X.Y.Z [--dry-run] [--yes] [--skip-tests]"

MAIN=sd-bgm/src/main.cpp
for t in git zip sha256sum make; do command -v "$t" >/dev/null || die "$t is not installed"; done
CUR=$(sed -n 's/^WUPS_PLUGIN_VERSION("v\([0-9]*\.[0-9]*\.[0-9]*\)");.*/\1/p' "$MAIN")
[ -n "$CUR" ] || die "no version found in $MAIN"
IFS=. read -r MA MI PA <<<"$CUR"
case "$BUMP" in
    patch) NEW="$MA.$MI.$((PA + 1))" ;;
    minor) NEW="$MA.$((MI + 1)).0" ;;
    major) NEW="$((MA + 1)).0.0" ;;
    *) [[ "$BUMP" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "not a version: $BUMP"; NEW="$BUMP" ;;
esac
TAG="v$NEW"

[ -z "$(git status --porcelain --ignore-submodules=untracked)" ] || die "commit or stash your changes first (git status)"
BRANCH=$(git symbolic-ref --short HEAD) || die "check out a branch first"
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null && die "$TAG already exists"
if [ "$DRY" = 0 ]; then
    command -v gh >/dev/null || die "install the GitHub CLI (sudo apt install gh)"
    gh auth status >/dev/null 2>&1 || die "run: gh auth login"
    git fetch --quiet --tags origin
    git rev-parse -q --verify "refs/tags/$TAG" >/dev/null && die "$TAG already exists on GitHub"
    if git rev-parse -q --verify "origin/$BRANCH" >/dev/null; then
        git merge-base --is-ancestor "origin/$BRANCH" HEAD || die "origin/$BRANCH has commits you don't: git pull first"
    fi
fi
git submodule update --init --recursive

PREV=$(git describe --tags --abbrev=0 2>/dev/null || true)
echo "Releasing $TAG (now v$CUR)"

# Until the release commit exists, put the working tree back however this script ends.
restore() { git checkout --quiet -- "$MAIN" sd-bgm/HELP.md 2>/dev/null || true; }
trap restore EXIT

sed -i "s/^WUPS_PLUGIN_VERSION(\"v$CUR\");/WUPS_PLUGIN_VERSION(\"$TAG\");/" "$MAIN"
[ "$TESTS" = 0 ] || make test
make clean
make package

OUT=dist/release
rm -rf "$OUT"
mkdir -p "$OUT/stage"
cp -r dist/sd/. "$OUT/stage/"
mkdir -p "$OUT/stage/licenses"
cp LICENSE THIRD_PARTY.md "$OUT/stage/licenses/"
cp sd-bgm/THIRD_PARTY.md "$OUT/stage/licenses/decoders.md"
ZIP="SD-BGM-$TAG.zip"
(cd "$OUT/stage" && zip -qr "../$ZIP" .)
(cd "$OUT" && sha256sum "$ZIP" > "$ZIP.sha256")

{
    echo "Unzip \`$ZIP\` onto the root of your SD card."
    echo
    echo "## Changes${PREV:+ since $PREV}"
    git log --no-merges --pretty='- %s' ${PREV:+"$PREV..HEAD"}
} > "$OUT/notes.md"

if [ "$DRY" = 1 ]; then
    echo "Dry run: built $OUT/$ZIP; nothing committed or published. Notes: $OUT/notes.md"
    exit 0
fi
if [ "$YES" = 0 ]; then
    cat "$OUT/notes.md"
    read -r -p "Publish $TAG from branch $BRANCH? [y/N] " ok
    [ "$ok" = y ] || [ "$ok" = Y ] || die "cancelled"
fi

git add "$MAIN" sd-bgm/HELP.md
git diff --cached --quiet || git commit --quiet -m "Release $TAG"
trap - EXIT
git tag -a "$TAG" -m "$TAG"
git push --atomic origin "$BRANCH" "$TAG" || die "push failed. Fix the cause, then: git push --atomic origin $BRANCH $TAG (and see gh release create)"
gh release create "$TAG" "$OUT/$ZIP" "$OUT/$ZIP.sha256" --verify-tag --title "SD Background Music $TAG" --notes-file "$OUT/notes.md" \
    || die "the tag is pushed but the release failed. Retry: gh release create $TAG $OUT/$ZIP $OUT/$ZIP.sha256 --notes-file $OUT/notes.md"
echo "Released $TAG"
