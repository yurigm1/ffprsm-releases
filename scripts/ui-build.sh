#!/bin/sh
# Builds the app. Usage: scripts/ui-build.sh pc|switch [version] [title]
#   pc     -> build-ui-pc/<APP_ID>        (PC preview; run it with scripts/ui-run.sh)       image: $PC_IMAGE
#   switch -> build-ui-switch/<APP_ID>.nro (and .elf: keep it for crash analysis)            image: devkitpro/devkita64
. "$(dirname "$0")/lib.sh"
TARGET=${1:?usage: ui-build.sh pc|switch [version] [title]}
VERSION=${2:-$APP_VERSION-local}
TITLE=${3:-$APP_NAME}
case "$TARGET" in
  pc)
    exec docker run --rm -u "$U" -v "$ROOT":/work -w /work "$PC_IMAGE" sh -c \
      "cmake -S . -B build-ui-pc -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPP_VERSION='$VERSION' -DAPP_TITLE='$TITLE' >/dev/null && ninja -C build-ui-pc $APP_ID" ;;
  switch)
    exec docker run --rm -u "$U" -v "$ROOT":/work -w /work devkitpro/devkita64 sh -c \
      "cmake -S . -B build-ui-switch -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake -DCMAKE_BUILD_TYPE=Release -DAPP_VERSION='$VERSION' -DAPP_TITLE='$TITLE' >/dev/null && make -C build-ui-switch $APP_ID.nro -j\$(nproc)" ;;
  *) echo "unknown target $TARGET (pc or switch)" >&2; exit 2 ;;
esac
