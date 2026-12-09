#!/bin/sh
# Prints the fixture zip the tests and the PC preview use: the project's own JKSV export in tests/fixtures/saves/ (any .zip
# except the template's demo_saves.zip), else demo_saves.zip. Fails when there is none. FRAMEWORK FILE (synced).
set -eu
cd "$(dirname "$0")/.."
own=$(ls tests/fixtures/saves/*.zip 2>/dev/null | grep -v '/demo_saves\.zip$' | head -n1 || true)
if [ -n "$own" ]; then echo "$own"; exit 0; fi
[ -f tests/fixtures/saves/demo_saves.zip ] && { echo tests/fixtures/saves/demo_saves.zip; exit 0; }
echo "no fixture zip in tests/fixtures/saves/ (commit the owner's JKSV export there)" >&2
exit 1
