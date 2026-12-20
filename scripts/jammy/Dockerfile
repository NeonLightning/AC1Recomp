FROM ubuntu:22.04@sha256:f8094bc50f643efc04935a4bc01e4050c7e117cfaefc6653c8215aa876f7762f
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
 build-essential g++-12 git ca-certificates curl ninja-build pkg-config python3 python3-pip \
 libgl1-mesa-dev libxtst-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
 libxfixes-dev libxi-dev libxss-dev libxkbcommon-dev libasound2-dev libpulse-dev \
 libudev-dev libdbus-1-dev libwayland-dev libdecor-0-dev libdrm-dev libgbm-dev libcurl4-openssl-dev \
 libvulkan-dev zlib1g-dev libssl-dev libpng-dev zip unzip file patchelf \
 xvfb xauth xdotool libgl1-mesa-dri squashfs-tools && rm -rf /var/lib/apt/lists/*
RUN pip3 install --no-cache-dir cmake==3.31.6 tomli==2.2.1
ENV CC=gcc-12 CXX=g++-12
