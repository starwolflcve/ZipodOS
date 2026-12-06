# Machine QEMU d'ipodOS, partagée par run-qemu.sh et test-qemu.sh (à sourcer).
#
# Machine « virt » avec un processeur Cortex-A15 (ARMv7 + NEON, comme l'Apple
# A5) et uniquement des périphériques virtio, choisis pour imiter l'iPod :
#   écran    640x1136, la résolution exacte de l'iPod touch 5
#   tactile  tablette virtio : un clic dans la fenêtre = un doigt sur l'écran
#   boutons  clavier virtio (voir docs/INTERFACE.md pour les touches)
#   musique  disque virtio (partition IPOD), son virtio, réseau virtio
#
# qemu_args AUDIODEV [DISQUE] [OPTIONS_DISQUE] remplit le tableau QEMU_ARGS
# (compatible avec le bash 3.2 de macOS). IPOD_W et IPOD_H changent la taille
# de l'écran simulé (par défaut 640x1136) ; l'interface s'y adapte.

qemu_args() {
    local audiodev=$1 disk=${2:-} diskopts=${3:-}
    QEMU_ARGS=(-M virt,highmem=off -cpu cortex-a15 -smp 2 -m 512M
        -kernel "$D/zImage"
        # transport virtio moderne (exigé par l'écran, le tactile et le son)
        -global virtio-mmio.force-legacy=false
        -device "virtio-gpu-device,xres=${IPOD_W:-640},yres=${IPOD_H:-1136}"
        -device virtio-tablet-device
        -device virtio-keyboard-device
        -audiodev "$audiodev,id=snd0" -device virtio-sound-device,audiodev=snd0
        -netdev user,id=net0 -device virtio-net-device,netdev=net0)
    if [ -n "$disk" ]; then
        QEMU_ARGS+=(-drive "if=none,id=ipod,format=raw,file=$disk$diskopts"
             -device virtio-blk-device,drive=ipod)
    fi
}
