#!/bin/sh
# Writes the C header with this project's identity (project.conf -> FFSM_* macros) for framework/core/include/ffsm/project.h.
# Run by Makefile.host and CMakeLists.txt; never edit the output.   Usage: tools/project-conf-header.sh project.conf OUT.h
set -eu
CONF=${1:?project.conf}; OUT=${2:?output header}
case "$CONF" in */*) ;; *) CONF="./$CONF" ;; esac  # "." needs a path, or sh searches PATH
# shellcheck disable=SC1090
. "$CONF"
# KIND: "game" (default, a save manager) or "hub" (no game: FFSM Hub). A hub needs no GAME_NAME / TITLE_ID (placeholders are used).
KIND=${KIND:-game}
case "$KIND" in game|hub) ;; *) echo "$CONF: KIND must be game or hub" >&2; exit 1;; esac
if [ "$KIND" = hub ]; then GAME_NAME=${GAME_NAME:-FFSM}; TITLE_ID=${TITLE_ID:-0000000000000000}; fi
for v in APP_ID APP_NAME GAME_NAME TITLE_ID CODE_REPO; do
  eval "val=\${$v:-}"
  [ -n "$val" ] || { echo "$CONF: $v is empty" >&2; exit 1; }
  case "$val" in *'"'*|*'\'*) echo "$CONF: $v must not contain quotes or backslashes" >&2; exit 1;; esac
done
# TITLES (optional): "ID|Name[|Short];ID|Name[|Short]": every title (game) this app can manage; TITLE_ID stays the first / default one.
TITLES=${TITLES:-}
case "$TITLES" in *'"'*|*'\\'*) echo "$CONF: TITLES must not contain quotes or backslashes" >&2; exit 1;; esac
if [ -n "$TITLES" ]; then
  echo "$TITLES" | tr ';' '\n' | while IFS='|' read -r tid tname tshort; do
    echo "$tid" | grep -Eq '^[0-9A-Fa-f]{16}$' && [ -n "$tname" ] || { echo "$CONF: TITLES entry '$tid|$tname|$tshort' must be 16 hex digits | name [| short name]" >&2; exit 1; }
  done || exit 1
fi
case "$APP_ID" in *[!a-z0-9_-]*) echo "$CONF: APP_ID must be lower case letters, digits, _ or -" >&2; exit 1;; esac
mkdir -p "$(dirname "$OUT")"
TMP="$OUT.tmp"
{
  echo "// Generated from project.conf by tools/project-conf-header.sh. Do not edit."
  echo "#pragma once"
  echo "#define FFSM_APP_ID \"$APP_ID\""
  echo "#define FFSM_APP_NAME \"$APP_NAME\""
  echo "#define FFSM_GAME_NAME \"$GAME_NAME\""
  echo "#define FFSM_TITLE_ID \"$TITLE_ID\""
  echo "#define FFSM_CODE_REPO \"$CODE_REPO\""
  echo "#define FFSM_TITLES \"$TITLES\""
  [ "$KIND" = hub ] && echo "#define FFSM_KIND_HUB 1"
} > "$TMP"
# only replace when it changed, so builds do not recompile everything for nothing
if [ -f "$OUT" ] && cmp -s "$TMP" "$OUT"; then rm -f "$TMP"; else mv "$TMP" "$OUT"; fi
