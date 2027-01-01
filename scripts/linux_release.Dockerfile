# The system scripts/linux_release.sh makes the Linux release on: an old enough glibc (2.35) for the launcher to start on
# the Steam Deck and on the distributions still supported.
FROM ubuntu:22.04
RUN apt-get update -q && DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends \
    ca-certificates curl git python3 g++ cmake ninja-build pkg-config make xz-utils squashfs-tools \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libxfixes-dev libxkbcommon-dev \
    libwayland-dev wayland-protocols libdecor-0-dev libegl-dev libgl-dev libgles-dev libudev-dev libdbus-1-dev \
    && rm -rf /var/lib/apt/lists/*
