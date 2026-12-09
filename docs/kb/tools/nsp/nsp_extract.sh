#!/bin/sh
# usage: nsp_extract.sh <N> <TITLE_ID_BASE>   e.g. nsp_extract.sh 5 0100AA201415C000   (run from the repo root)
# needs tools/ref/NSP_DUMP/{prod.keys, <base>.nsp, <update>.nsp}; writes ~/nsp_work/ff<N>/ (outside the repo)
set -e
N=$1; TID=$2; W=$HOME/nsp_work; REPO=$(pwd); mkdir -p "$W"
P="http://$(getent hosts wsl-proxy | awk '{print $1}'):3129"
UPD_TID=$(echo "$TID" | sed 's/000$/800/')
run() { docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e HTTP_PROXY="$P" -e HTTPS_PROXY="$P" -e http_proxy="$P" -e https_proxy="$P" \
  -v "$W":/work -v "$REPO/tools/ref/NSP_DUMP":/nsp:ro -v "$REPO/tools/ref/NSP_DUMP/prod.keys":/keys/prod.keys:ro "$@"; }
IMG=ffprsm-pc:latest
[ -x "$W/bin/nstool" ] || run $IMG sh -c 'cd /work && rm -rf nstool_src && git clone --depth 1 --recursive https://github.com/jakcron/nstool.git nstool_src && cd nstool_src && make deps -j4 >/dev/null && make -j4 >/dev/null && mkdir -p /work/bin && cp bin/nstool /work/bin/'
BASE=""; UPD=""
for f in "$REPO"/tools/ref/NSP_DUMP/*.nsp; do b=$(basename "$f"); case "$b" in *"[$TID]"*) BASE=$b;; *"[$UPD_TID]"*) UPD=$b;; esac; done
[ -n "$BASE" ] || { echo "no base nsp for $TID"; exit 1; }
echo "base: $BASE"; echo "update: ${UPD:-none (base only)}"
run $IMG sh -c "set -e; D=/work/ff$N; N=/work/bin/nstool; K=/keys/prod.keys; rm -rf \$D; mkdir -p \$D/base_nca \$D/upd_nca; cd \$D
\$N -k \$K -x ./base_nca '/nsp/$BASE' >/dev/null
BN=\$(ls -S base_nca/*.nca | head -1); mkdir p1
if [ -n '$UPD' ]; then
  \$N -k \$K -x ./upd_nca '/nsp/$UPD' >/dev/null
  UN=\$(ls -S upd_nca/*.nca | head -1); TK=\$(ls upd_nca/*.tik | head -1)
  \$N -k \$K --tik \$TK --basenca=\$BN --part1 ./p1 \$UN >/dev/null
else
  TK=\$(ls base_nca/*.tik 2>/dev/null | head -1); if [ -n \"\$TK\" ]; then \$N -k \$K --tik \$TK --part1 ./p1 \$BN >/dev/null; else \$N -k \$K --part1 ./p1 \$BN >/dev/null; fi
fi
ls p1/Data/StreamingAssets/aa/Switch | wc -l"
sed "s#/work/ff5/#/work/ff$N/#g" "$REPO/docs/kb/tools/nsp/unity_extract.py" > "$W/unity_extract_$N.py"
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e HTTP_PROXY="$P" -e HTTPS_PROXY="$P" -e http_proxy="$P" -e https_proxy="$P" -v "$W":/work python:3.11-slim \
  sh -c "export PYTHONPATH=/work/pylib; [ -d /work/pylib/UnityPy ] || pip -q install --only-binary=:all: --target /work/pylib UnityPy >/dev/null 2>&1; python3 /work/unity_extract_$N.py"
echo "done: $W/ff$N/extracted_text"
