#!/usr/bin/env bash
# Compile BusyBox en statique pour ARMv7.
. "$(dirname "$0")/lib.sh"

src="$BUILD/busybox-$BUSYBOX_VERSION"
obj="$BUILD/busybox-obj"

fetch_extract "https://busybox.net/downloads/busybox-$BUSYBOX_VERSION.tar.bz2" "$src"

if [ ! -f "$obj/.config" ]; then
    log "Configuration de BusyBox"
    mkdir -p "$obj"
    make -C "$src" O="$obj" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" defconfig >/dev/null
    # Binaire statique ; 'tc' ne compile plus avec les en-têtes kernel récents.
    sed -i -e 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/' \
           -e 's/^CONFIG_TC=y/# CONFIG_TC is not set/' "$obj/.config"
    { yes "" || true; } | make -C "$obj" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" oldconfig >/dev/null
fi

log "Compilation de BusyBox"
make -C "$obj" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" -j"$JOBS"
