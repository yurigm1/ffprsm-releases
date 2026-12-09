# Linux build/run image for the PC UI test target (WSLg). Build with scripts/pc-image.sh (handles the proxy).
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build git pkg-config ca-certificates unzip xdotool \
      libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev \
      libwayland-dev libxkbcommon-dev wayland-protocols libdbus-1-dev dbus libcurl4-openssl-dev python3 libegl1-mesa-dev libgl1-mesa-dev \
      libgl1-mesa-dri libglx-mesa0 libegl1 mesa-utils x11-utils imagemagick fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*
