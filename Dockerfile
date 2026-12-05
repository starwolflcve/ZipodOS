# Environnement de build ZipodOS (Linux requis pour compiler le kernel).
FROM debian:bookworm

# kbd + console-data : génération des dispositions clavier (AZERTY…) pour BusyBox
# dosfstools, mtools, lame, flac, vorbis-tools : disque de musique et sons de démo
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        kbd console-data \
        build-essential gcc-arm-linux-gnueabihf libc6-dev-armhf-cross \
        bc bison flex libssl-dev libelf-dev kmod cpio rsync file \
        xz-utils bzip2 wget ca-certificates python3 \
        device-tree-compiler qemu-system-arm \
        dosfstools mtools lame flac vorbis-tools \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /zipod
