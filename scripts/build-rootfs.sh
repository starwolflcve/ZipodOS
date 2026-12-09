#!/usr/bin/env bash
# Assemble l'arborescence de l'initramfs ipodOS dans $BUILD/rootfs.
# Le kernel l'empaquette lui-même (CONFIG_INITRAMFS_SOURCE), avec les nœuds
# de périphériques décrits dans rootfs/initramfs.list : pas besoin d'être root.
. "$(dirname "$0")/lib.sh"

R="$BUILD/rootfs"
log "Assemblage du rootfs dans $R"
rm -rf "$R"
mkdir -p "$R"

make -C "$BUILD/busybox-obj" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" \
     CONFIG_PREFIX="$R" install >/dev/null

# overlay SOURCE : copie SOURCE dans le rootfs. Les chemins déjà présents sont
# d'abord supprimés : copier sur un lien BusyBox (xz, mkfs.ext2…) écraserait
# sinon le binaire BusyBox lui-même.
overlay() {
    (cd "$1" && find . ! -type d) | while read -r f; do rm -f "$R/$f"; done
    cp -a "$1/." "$R/"
}

# Outils compilés à part (nano, htop, xz, e2fsprogs) puis fichiers d'ipodOS
overlay "$BUILD/extras"
rm -f "$R/usr/bin/rnano"
overlay "$TOP/rootfs/overlay"
mkdir -p "$R"/{proc,sys,dev,tmp,run,root,mnt,media/ipod,home,var/log,var/lib,usr/bin,usr/sbin}
ln -sfn /run "$R/var/run"
ln -sfn /proc/mounts "$R/etc/mtab"
install -m 0755 "$BUILD/userspace/zsplash" "$R/usr/bin/zsplash"
install -m 0755 "$BUILD/userspace/zmusic" "$R/usr/bin/zmusic"
# Bluetooth : le service, et l'adaptateur virtuel des essais
install -m 0755 "$BUILD/userspace/zbt" "$R/usr/bin/zbt"
install -m 0755 "$BUILD/userspace/btfake" "$R/usr/bin/btfake"
# Interface graphique et sa police (Inter, licence OFL)
install -m 0755 "$BUILD/userspace/ipod-ui" "$R/usr/bin/ipod-ui"
install -D -m 0644 -t "$R/usr/share/fonts" "$BUILD/fonts/Inter-Regular.ttf" \
    "$BUILD/fonts/Inter-SemiBold.ttf" "$BUILD/fonts/Inter-Medium.ttf" \
    "$BUILD/fonts/Inter-LICENSE.txt"
# Son de test (3 s, 440 Hz) : vérifie la sortie audio sans musique copiée
python3 "$TOP/scripts/gen-sounds.py" test "$R/usr/share/ipod/test.wav"
chmod 0600 "$R/etc/shadow"
chmod 0700 "$R/root"

# Quelques descriptions de terminaux (terminfo) pour nano, htop, less…
for term in linux vt100 vt102 vt220 xterm xterm-color xterm-256color screen screen-256color tmux ansi dumb; do
    src=$(find /lib/terminfo /usr/share/terminfo -name "$term" 2>/dev/null | head -n 1)
    [ -n "$src" ] || { echo "terminfo introuvable : $term" >&2; exit 1; }
    install -D -m 0644 "$src" "$R/usr/share/terminfo/${term:0:1}/$term"
done

sed -i "s/@IPOD_VERSION@/$IPOD_VERSION/g" "$R/etc/os-release"

# Dispositions clavier au format binaire de BusyBox (loadkmap), nom:source
log "Génération des dispositions clavier"
mkdir -p "$R/usr/share/keymaps"
for spec in mac-fr:azerty/mac-usb-fr fr:azerty/fr-latin9 us:qwerty/us; do
    loadkeys -b "/usr/share/keymaps/i386/${spec#*:}.kmap.gz" \
        > "$R/usr/share/keymaps/${spec%%:*}.bmap"
done

# Le kernel exécute /init depuis l'initramfs -> init de BusyBox.
ln -sf sbin/init "$R/init"

log "Rootfs prêt ($(du -sh "$R" | cut -f1))"
