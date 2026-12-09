#!/bin/sh
# Diag channel: packs every diagnostics/*.nro (A/B test binaries, fallbacks) into <APP_ID>-diag.zip on the rolling "diag"
# pre-release; sphaira (entry <APP_ID>-diag.json) extracts it into /switch/ffsm/ (the .nro files sit at the zip root). Stable and dev are not touched.
. "$(dirname "$0")/lib.sh"
ls diagnostics/*.nro >/dev/null 2>&1 || { echo "no diagnostics/*.nro to publish" >&2; exit 1; }
mkdir -p build-dev
python3 -I - "$APP_ID" <<'PY'
import glob, os, sys, zipfile
with zipfile.ZipFile(f"build-dev/{sys.argv[1]}-diag.zip", "w", zipfile.ZIP_DEFLATED) as z:
    for f in sorted(glob.glob("diagnostics/*.nro")):
        z.write(f, os.path.basename(f))
PY
if ! gh release view diag --repo "$RELEASES_REPO" >/dev/null 2>&1; then
    gh release create diag --repo "$RELEASES_REPO" --prerelease --title "Diagnostic builds" --notes "Test binaries for troubleshooting. Not for normal use."
fi
for a in $(gh release view diag --repo "$RELEASES_REPO" --json assets --jq '.assets[].name' | grep -v "^$APP_ID-diag.zip$" || true); do
    gh release delete-asset diag "$a" --repo "$RELEASES_REPO" --yes
done
gh release upload diag "build-dev/$APP_ID-diag.zip" --repo "$RELEASES_REPO" --clobber
gh release edit diag --repo "$RELEASES_REPO" --notes "Test binaries for troubleshooting (not for normal use). Contains: $(ls diagnostics/*.nro | xargs -n1 basename | tr '\n' ' '). Updated $(date -u '+%Y-%m-%d %H:%M UTC')."
echo "published $APP_ID-diag.zip"
