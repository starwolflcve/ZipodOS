#!/usr/bin/env bash
# Compile le noyau Linux pour $TARGET avec l'initramfs ZipodOS intégré.
. "$(dirname "$0")/lib.sh"

case "$TARGET" in
    qemu|n78) ;;
    *) echo "TARGET inconnue : $TARGET (qemu ou n78)" >&2; exit 1 ;;
esac

src="$BUILD/linux-$KERNEL_VERSION"
obj="$BUILD/kernel-$TARGET"
dst="$OUT/$TARGET"
K=(make -C "$src" O="$obj" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE")

fetch_extract "https://cdn.kernel.org/pub/linux/kernel/v${KERNEL_VERSION%%.*}.x/linux-$KERNEL_VERSION.tar.xz" "$src"

log "Configuration du kernel ($TARGET)"
mkdir -p "$obj" "$dst"
# Base : vexpress_defconfig (petite config Cortex-A9) + fragments ZipodOS.
"${K[@]}" vexpress_defconfig >/dev/null
"$src/scripts/kconfig/merge_config.sh" -m -O "$obj" "$obj/.config" \
    "$TOP/kernel/configs/zipod.config" \
    "$TOP/kernel/configs/$TARGET.config" >/dev/null
"$src/scripts/config" --file "$obj/.config" \
    --set-str INITRAMFS_SOURCE "$BUILD/rootfs $TOP/rootfs/initramfs.list" \
    --set-val INITRAMFS_ROOT_UID "$(id -u)" \
    --set-val INITRAMFS_ROOT_GID "$(id -g)"
"${K[@]}" olddefconfig >/dev/null

log "Compilation du kernel"
"${K[@]}" -j"$JOBS" zImage dtbs

cp "$obj/arch/arm/boot/zImage" "$dst/zImage"

# Compile kernel/dts/zipod-$TARGET.dts (peut inclure les .dts/.dtsi du kernel).
log "Compilation du device tree zipod-$TARGET"
cpp -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
    -I "$src/include" -I "$src/scripts/dtc/include-prefixes" \
    -I "$src/arch/arm/boot/dts" \
    "$TOP/kernel/dts/zipod-$TARGET.dts" \
  | "$obj/scripts/dtc/dtc" -q -I dts -O dtb -o "$dst/zipod-$TARGET.dtb" -

if [ "$TARGET" = n78 ]; then
    # zImage + DTB concaténé (CONFIG_ARM_APPENDED_DTB) : une seule image à charger.
    cat "$dst/zImage" "$dst/zipod-n78.dtb" > "$dst/zipod-n78.img"
fi

log "Terminé -> $dst"
ls -lh "$dst"
