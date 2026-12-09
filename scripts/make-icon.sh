#!/bin/sh
# game/assets/icon-source.png (square) -> game/assets/icon.jpg (256x256 JPEG, what the NRO needs), in a throwaway container.
. "$(dirname "$0")/lib.sh"
[ -f game/assets/icon-source.png ] || { echo "put a square PNG at game/assets/icon-source.png first" >&2; exit 1; }
P=$(proxy_url)
docker run --rm -u "$U" -e HTTP_PROXY="$P" -e HTTPS_PROXY="$P" -e HOME=/tmp -e PIP_ROOT_USER_ACTION=ignore \
  -v "$ROOT/game/assets":/icon python:3-slim sh -c '
  pip install -q --user pillow >/dev/null 2>&1 &&
  python3 -c "
from PIL import Image
im = Image.open(\"/icon/icon-source.png\").convert(\"RGB\")
assert im.width == im.height, \"the source must be square\"
im.resize((256, 256), Image.LANCZOS).save(\"/icon/icon.jpg\", \"JPEG\", quality=95, optimize=True)
"'
echo "wrote game/assets/icon.jpg"
