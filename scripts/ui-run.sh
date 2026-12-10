#!/bin/sh
# Runs the PC preview (build it first: scripts/ui-build.sh pc) in a WSLg window with the fixture saves (unzipped fresh into
# build-ui-pc/test_saves every run; KEEP_SAVES=1 keeps the previous run's saves, e.g. to restore a backup over them).
#   scripts/ui-run.sh                                   open the window for 10 minutes (close it any time)
#   scripts/ui-run.sh --seconds N                       open it for N seconds
#   scripts/ui-run.sh --keys "Right Down A" --shot out/x.png         press keys, take a screenshot, quit
#   scripts/ui-run.sh --script "wait:30 Right A shot:out/a.png B quit"   a full in-app script (framework/ui/main_pc.cpp)
#   scripts/ui-run.sh --config '{"save_mode":"append"}'  write the app's config.json first
# Scripts are fed to the app frame by frame (no sleeps, no window focus) and screenshots are the app's own framebuffer, so
# runs are repeatable. Screenshot paths are repo-relative. Read them with any image viewer.
# Test hooks passed through: FFSM_PC_FAIL=write|verify|commit|backup, FFSM_PC_FREE=<bytes>, FFSM_PC_USERS=2,
# FFSM_PC_APPLET=1 (applet mode), FAKE_GITHUB_TOKEN=<t> (starts tests/fake_github.py for the Diagnostics tab),
# FAKE_RELAY=1 (starts tests/fake_relay.py on port 8097, signature ffsm-switch-diag-v1; put {"diag_relay_url":"http://127.0.0.1:8097/"} in config.json).
# game/tools/pc-start.sh (optional, project file) is sourced inside the container before the app starts (fake servers, env).
. "$(dirname "$0")/lib.sh"
SECONDS_OPEN=600; SHOT=""; KEYS=""; CONFIG=""; SCRIPT=""
while [ $# -gt 0 ]; do
  case "$1" in
    --seconds) SECONDS_OPEN=$2; shift 2 ;;
    --shot) SHOT=$2; shift 2 ;;
    --keys) KEYS=$2; shift 2 ;;
    --script) SCRIPT=$2; shift 2 ;;
    --config) CONFIG=$2; shift 2 ;;
    *) echo "unknown arg $1" >&2; exit 2 ;;
  esac
done
B=build-ui-pc
[ -x "$B/$APP_ID" ] || { echo "build first: scripts/ui-build.sh pc" >&2; exit 1; }
if [ -n "$CONFIG" ]; then mkdir -p "$B/pc_sdmc/switch/ffsm/$APP_ID" && printf "%s" "$CONFIG" > "$B/pc_sdmc/switch/ffsm/$APP_ID/config.json"; fi
if grep -q '^KIND="hub"' project.conf; then :  # a hub has no game saves
elif [ "${KEEP_SAVES:-}" != 1 ]; then
  rm -rf "$B/test_saves" && mkdir -p "$B/test_saves"
  unzip -q -o "$(tools/fixture-zip.sh)" -d "$B/test_saves"
  # multi-title projects (project.conf TITLES): tests/fixtures/saves/<TITLE_ID>/*.zip -> test_saves/<TITLE_ID>/ (first zip each)
  for d in tests/fixtures/saves/????????????????/; do
    [ -d "$d" ] || continue
    z=$(ls "$d"*.zip 2>/dev/null | head -n1 || true)
    [ -n "$z" ] && { mkdir -p "$B/test_saves/$(basename "$d")" && unzip -q -o "$z" -d "$B/test_saves/$(basename "$d")"; }
  done
fi
case "$SHOT" in /*) echo "use a repo-relative path" >&2; exit 2;; esac
if [ -z "$SCRIPT" ] && { [ -n "$SHOT" ] || [ -n "$KEYS" ]; }; then
  SCRIPT="wait:20 $KEYS wait:10"
  [ -n "$SHOT" ] && SCRIPT="$SCRIPT shot:$SHOT"
  SCRIPT="$SCRIPT quit"
fi
# shot paths are repo-relative: make them absolute inside the container (its cwd is the build dir)
SCRIPT=$(printf "%s" "$SCRIPT" | sed 's#shot:\([^/ ][^ ]*\)#shot:/work/\1#g')
for p in $(printf "%s" "$SCRIPT" | tr ' ' '\n' | sed -n 's#^shot:/work/##p'); do mkdir -p "$(dirname "$p")"; done
exec docker run --rm -u "$U" -v "$ROOT":/work -w "/work/$B" \
  -v /tmp/.X11-unix:/tmp/.X11-unix -e DISPLAY=:0 -e HOME=/tmp -e XDG_RUNTIME_DIR=/tmp/xdg \
  -e FFSM_SAVES_DIR="/work/$B/test_saves" -e FFSM_PC_USERS="${FFSM_PC_USERS:-1}" -e FFSM_PC_APPLET="${FFSM_PC_APPLET:-}" \
  -e FFSM_PC_FAIL="${FFSM_PC_FAIL:-}" -e FFSM_PC_FREE="${FFSM_PC_FREE:-}" -e FFSM_SCRIPT="$SCRIPT" -e OPEN="$SECONDS_OPEN" \
  -e FAKE_GITHUB_TOKEN="${FAKE_GITHUB_TOKEN:-}" -e FAKE_RELAY="${FAKE_RELAY:-}" -e EXE="$APP_ID" -e B="$B" -e NO_PROXY=127.0.0.1,localhost -e no_proxy=127.0.0.1,localhost \
  "$PC_IMAGE" sh -c '
    mkdir -p -m 700 /tmp/xdg
    # optional project hook, run inside the container before the app starts: starts fake servers, exports env (FFSM Hub: a fake GitHub)
    [ -f /work/game/tools/pc-start.sh ] && . /work/game/tools/pc-start.sh
    if [ -n "$FAKE_GITHUB_TOKEN" ]; then mkdir -p /tmp/ghout; python3 /work/tests/fake_github.py 8099 /tmp/ghout "$FAKE_GITHUB_TOKEN" & sleep 1; fi
    if [ -n "$FAKE_RELAY" ]; then mkdir -p /tmp/relayout; python3 /work/tests/fake_relay.py 8097 /tmp/relayout ffsm-switch-diag-v1 & sleep 1; fi
    if [ -n "$FFSM_SCRIPT" ]; then ./"$EXE" > "/work/$B/ui.log" 2>&1; rc=$?; grep -v "^$" "/work/$B/ui.log" | tail -5; pkill -f fake_github.py || true; pkill -f fake_relay.py || true; exit $rc
    else timeout "$OPEN" ./"$EXE"; fi'
