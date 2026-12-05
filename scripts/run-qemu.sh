#!/usr/bin/env bash
# Lance ZipodOS dans QEMU (machine vexpress-a9 : Cortex-A9, comme l'Apple A5).
#   NOGRAPHIC=1 ./scripts/run-qemu.sh   -> console série uniquement (Docker, SSH)
# Quitter : Ctrl-A puis X.
set -euo pipefail

TOP=${TOP:-$(cd "$(dirname "$0")/.." && pwd)}
OUT=${OUT:-$TOP/out}
D="$OUT/qemu"

[ -f "$D/zImage" ] || { echo "Image absente : lancer d'abord 'make TARGET=qemu'" >&2; exit 1; }

DISK=${ZIPOD_DISK:-$D/zipod-disk.img}

# Son : sortie audio de l'ordinateur (QEMU_AUDIO=none pour couper)
case "$(uname)" in
    Darwin) AUDIO=${QEMU_AUDIO:-coreaudio} ;;
    *)      AUDIO=${QEMU_AUDIO:-pa} ;;
esac

args=(-M vexpress-a9,audiodev=snd0 -smp 2 -m 512M
      -kernel "$D/zImage" -dtb "$D/zipod-qemu.dtb"
      -audiodev "$AUDIO,id=snd0"
      -nic user,model=lan9118          # réseau : NAT vers internet (DHCP)
      -serial mon:stdio)

# Stockage de musique : carte SD (équivalent de la mémoire de l'iPod)
if [ -f "$DISK" ]; then
    if command -v hdiutil >/dev/null && hdiutil info 2>/dev/null | grep -F "$(basename "$DISK")" >/dev/null; then
        echo "Le disque de musique est ouvert sur le Mac : l'éjecter d'abord" >&2
        echo "  ./scripts/zipod-disk.sh eject" >&2
        exit 1
    fi
    args+=(-drive "if=sd,format=raw,file=$DISK")
else
    echo "Pas de disque de musique ($DISK) : musique en RAM. Le créer : make disk" >&2
fi

if [ "${NOGRAPHIC:-0}" = 1 ]; then
    args+=(-display none -append "console=ttyAMA0 loglevel=6")
else
    # Écran : framebuffer (fbcon + splash) ; console de secours sur le port série.
    args+=(-append "console=tty0 console=ttyAMA0 loglevel=6")
fi

exec qemu-system-arm "${args[@]}"
