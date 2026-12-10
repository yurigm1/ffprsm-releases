#!/bin/sh
# Dev channel: host tests, Switch build, keeps the ELF in build-dev/elf/ (crash analysis), uploads <APP_ID>-dev.nro to the
# rolling "dev" pre-release of $RELEASES_REPO (sphaira entry <APP_ID>-dev.json). Never touches stable releases.
# Usage: scripts/deploy-dev.sh [BASE]
#   no argument: <VERSION>-dev.<git hash>[-dirty] (the version file's own number)
#   with BASE:   <BASE>-<git hash>[-dirty], for the roadmap's <last stable>-dev.pre-<next> scheme,
#                e.g. scripts/deploy-dev.sh 1.0.0-dev.pre-1.0.1 -> 1.0.0-dev.pre-1.0.1-a68b5ca
# BASE must contain "-dev" so a dev build can never look like a stable version.
. "$(dirname "$0")/lib.sh"
HASH=$(git rev-parse --short HEAD)
DIRTY=""; [ -z "$(git status --porcelain --untracked-files=no)" ] || DIRTY="-dirty"
BASE=${1:-}
if [ -n "$BASE" ]; then
    case "$BASE" in
        *[!A-Za-z0-9._-]*) echo "invalid base version: $BASE" >&2; exit 1 ;;
        *-dev*) : ;;
        *) echo "the base version must contain -dev (e.g. 1.0.0-dev.pre-1.0.1)" >&2; exit 1 ;;
    esac
    VERSION="$BASE-$HASH$DIRTY"
else
    VERSION="$APP_VERSION-dev.$HASH$DIRTY"
fi

make -f Makefile.host test
mkdir -p build-dev/elf
rm -rf build-ui-switch
scripts/ui-build.sh switch "$VERSION" "$APP_NAME (dev)" >/dev/null
cp "build-ui-switch/$APP_ID.elf" "build-dev/elf/$APP_ID-$VERSION.elf"
cp "build-ui-switch/$APP_ID.nro" "build-dev/$APP_ID-dev.nro"

if ! gh release view dev --repo "$RELEASES_REPO" >/dev/null 2>&1; then
    gh release create dev --repo "$RELEASES_REPO" --prerelease --title "Dev builds" \
        --notes "Rolling development build. Not stable; use the latest release instead."
fi
gh release upload dev "build-dev/$APP_ID-dev.nro" --repo "$RELEASES_REPO" --clobber
gh release edit dev --repo "$RELEASES_REPO" --notes "Rolling development build (not stable). Version $VERSION, built $(date -u '+%Y-%m-%d %H:%M UTC')."
echo "deployed $VERSION -> https://github.com/$RELEASES_REPO/releases/tag/dev"
