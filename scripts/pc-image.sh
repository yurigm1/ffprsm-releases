#!/bin/sh
# Builds the PC preview Docker image ($PC_IMAGE from project.conf) from docker/pc.Dockerfile. Run once per machine.
. "$(dirname "$0")/lib.sh"
P=$(proxy_url)
exec docker build -f docker/pc.Dockerfile -t "$PC_IMAGE" \
  --build-arg http_proxy="$P" --build-arg https_proxy="$P" --build-arg HTTP_PROXY="$P" --build-arg HTTPS_PROXY="$P" docker
