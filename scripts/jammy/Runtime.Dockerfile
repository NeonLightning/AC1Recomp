FROM ubuntu:22.04@sha256:f8094bc50f643efc04935a4bc01e4050c7e117cfaefc6653c8215aa876f7762f
# Runtime only, so build dependencies cannot mask missing shared libraries.
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
 xvfb xauth xdotool libgl1-mesa-dri libgl1 libopengl0 libcurl4 libstdc++6 libasound2 \
 libxkbcommon0 libxrandr2 libxi6 libxcursor1 libxss1 libxfixes3 libxext6 \
 fonts-dejavu-core squashfs-tools binutils && rm -rf /var/lib/apt/lists/*
