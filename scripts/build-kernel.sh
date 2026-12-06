#!/usr/bin/env bash
# Compile le noyau Linux pour $TARGET avec l'initramfs ipodOS intégré.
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

# Pilotes propres à ipodOS (kernel/drivers/ipod), ajoutés à l'arbre du noyau.
# Sans effet sur la cible qemu : leurs options ne sont activées que pour n78.
ipod_drv="$src/drivers/ipod"
mkdir -p "$ipod_drv"
for f in "$TOP"/kernel/drivers/ipod/*; do
    cmp -s "$f" "$ipod_drv/${f##*/}" || cp "$f" "$ipod_drv/"
done
grep -q 'drivers/ipod/Kconfig' "$src/drivers/Kconfig" ||
    sed -i '$i source "drivers/ipod/Kconfig"' "$src/drivers/Kconfig"
grep -q '^obj-y += ipod/' "$src/drivers/Makefile" ||
    echo 'obj-y += ipod/' >> "$src/drivers/Makefile"

log "Configuration du kernel ($TARGET)"
mkdir -p "$obj" "$dst"
# Base : vexpress_defconfig (petite config ARMv7 : GIC, timer, PL011) + fragments ipodOS.
"${K[@]}" vexpress_defconfig >/dev/null
"$src/scripts/kconfig/merge_config.sh" -m -O "$obj" "$obj/.config" \
    "$TOP/kernel/configs/ipod.config" \
    "$TOP/kernel/configs/$TARGET.config" >/dev/null
"$src/scripts/config" --file "$obj/.config" \
    --set-str INITRAMFS_SOURCE "$BUILD/rootfs $TOP/rootfs/initramfs.list" \
    --set-val INITRAMFS_ROOT_UID "$(id -u)" \
    --set-val INITRAMFS_ROOT_GID "$(id -g)"
"${K[@]}" olddefconfig >/dev/null

log "Compilation du kernel"
"${K[@]}" -j"$JOBS" zImage

cp "$obj/arch/arm/boot/zImage" "$dst/zImage"

if [ "$TARGET" = n78 ]; then
    # Compile kernel/dts/ipod-n78.dts (peut inclure les .dts/.dtsi du kernel).
    # Sous QEMU (machine virt), c'est QEMU qui fournit le device tree.
    log "Compilation du device tree ipod-$TARGET"
    cpp -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
        -I "$src/include" -I "$src/scripts/dtc/include-prefixes" \
        -I "$src/arch/arm/boot/dts" \
        "$TOP/kernel/dts/ipod-$TARGET.dts" \
      | "$obj/scripts/dtc/dtc" -q -I dts -O dtb -o "$dst/ipod-$TARGET.dtb" -

    # zImage + DTB concaténé (CONFIG_ARM_APPENDED_DTB) : une seule image à charger.
    cat "$dst/zImage" "$dst/ipod-n78.dtb" > "$dst/ipod-n78.img"
fi

log "Terminé -> $dst"
ls -lh "$dst"
