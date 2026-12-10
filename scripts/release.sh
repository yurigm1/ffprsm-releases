#!/bin/sh
# Stable channel (ONLY when the owner asks for a release):
#   scripts/release.sh            release the version in VERSION as tag v<VERSION> with asset <APP_ID>.nro
#   scripts/release.sh 0.4.0      the same, but the argument must equal VERSION (a guard against typos)
#   scripts/release.sh sync       only copy release-repo/ to $RELEASES_REPO: README, LICENSE and the sphaira JSONs; with PUBLIC_SOURCE=1 in
#                                 project.conf only the sphaira JSONs (README, LICENSE and the source come from tools/export-public.sh)
# Env: NOTES="release notes" (optional). Refuses an existing tag. Runs the host tests first.
. "$(dirname "$0")/lib.sh"

sync_repo() {
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    if gh repo clone "$RELEASES_REPO" "$tmp/r" -- -q 2>/dev/null; then :; else
        mkdir -p "$tmp/r" && git -C "$tmp/r" init -q -b main && git -C "$tmp/r" remote add origin "https://github.com/$RELEASES_REPO.git"
    fi
    if [ "${PUBLIC_SOURCE:-0}" = 1 ]; then
        cp release-repo/*.json "$tmp/r/"   # only the sphaira JSONs: README, LICENSE and the source come from tools/export-public.sh
        msg="Update sphaira json"; what="release-repo/*.json"
    else
        cp release-repo/* "$tmp/r/"
        msg="Update README / sphaira json"; what="release-repo/"
    fi
    git -C "$tmp/r" add -A
    if git -C "$tmp/r" diff --cached --quiet; then echo "releases repo already up to date"; return; fi
    git -C "$tmp/r" -c user.name="$(git config user.name)" -c user.email="$(git config user.email)" commit -q -m "$msg"
    env -u GITHUB_TOKEN git -C "$tmp/r" push -q -u origin HEAD
    echo "synced $what to $RELEASES_REPO"
}

if [ "${1:-}" = "sync" ]; then sync_repo; exit 0; fi

VERSION=${1:-$APP_VERSION}
[ "$VERSION" = "$APP_VERSION" ] || { echo "version $VERSION != $APP_VERSION in the VERSION file" >&2; exit 1; }
# a stable build is exactly x.y.z: anything else counts as a DEV build in the app (ffsm::is_dev_version) and would show the test tools
echo "$VERSION" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' || { echo "a release version must be exactly x.y.z (got '$VERSION'): suffixes such as -dev, -local, -rc make the app a dev build with test tools" >&2; exit 1; }
TAG="v$VERSION"
if gh release view "$TAG" --repo "$RELEASES_REPO" >/dev/null 2>&1; then echo "release $TAG already exists" >&2; exit 1; fi
[ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "commit your changes first: a release is built from a clean tree" >&2; exit 1; }

make -f Makefile.host test
rm -rf build-ui-switch
scripts/ui-build.sh switch "$VERSION" "$APP_NAME" >/dev/null
mkdir -p build-dev/elf dist
cp "build-ui-switch/$APP_ID.elf" "build-dev/elf/$APP_ID-$VERSION.elf"
cp "build-ui-switch/$APP_ID.nro" "dist/$APP_ID.nro"

sync_repo
gh release create "$TAG" "dist/$APP_ID.nro" --repo "$RELEASES_REPO" --title "$APP_NAME $TAG" --notes "${NOTES:-$APP_NAME $TAG}"
git tag -a "$TAG" -m "$APP_NAME $TAG" && git push -q origin "$TAG"
echo "published $TAG: https://github.com/$RELEASES_REPO/releases/tag/$TAG"
