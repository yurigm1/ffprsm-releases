#!/bin/sh
# Dev channel: host tests, Switch build with version <VERSION>-dev.<git hash>[-dirty], keeps the ELF in build-dev/elf/ (crash
# analysis), uploads <APP_ID>-dev.nro to the rolling "dev" pre-release of $RELEASES_REPO (sphaira entry <APP_ID>-dev.json).
# Never touches stable releases. Run after every batch of changes the owner should test.
. "$(dirname "$0")/lib.sh"
HASH=$(git rev-parse --short HEAD)
DIRTY=""; [ -z "$(git status --porcelain --untracked-files=no)" ] || DIRTY="-dirty"
VERSION="$APP_VERSION-dev.$HASH$DIRTY"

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
