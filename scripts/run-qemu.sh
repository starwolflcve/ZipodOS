#!/usr/bin/env bash
# Lance ZipodOS dans QEMU, dans une fenêtre à la taille de l'écran de l'iPod
# (machine décrite dans scripts/qemu-machine.sh).
#   NOGRAPHIC=1 ./scripts/run-qemu.sh   -> console série uniquement (Docker, SSH)
#   QEMU_AUDIO=none ./scripts/run-qemu.sh -> sans son
# Quitter : poweroff dans ZipodOS, ou Ctrl-A puis X dans le terminal.
set -euo pipefail

TOP=${TOP:-$(cd "$(dirname "$0")/.." && pwd)}
OUT=${OUT:-$TOP/out}
D="$OUT/qemu"

[ -f "$D/zImage" ] || { echo "Image absente : lancer d'abord 'make TARGET=qemu'" >&2; exit 1; }
. "$TOP/scripts/qemu-machine.sh"

DISK=${ZIPOD_DISK:-$D/zipod-disk.img}

# Son : sortie audio de l'ordinateur (QEMU_AUDIO=none pour couper)
case "$(uname)" in
    Darwin) AUDIO=${QEMU_AUDIO:-coreaudio} ;;
    *)      AUDIO=${QEMU_AUDIO:-pa} ;;
esac

# Stockage de musique : disque virtio (équivalent de la mémoire de l'iPod)
if [ -f "$DISK" ]; then
    if command -v hdiutil >/dev/null && hdiutil info 2>/dev/null | grep -F "$(basename "$DISK")" >/dev/null; then
        echo "Le disque de musique est ouvert sur le Mac : l'éjecter d'abord" >&2
        echo "  ./scripts/zipod-disk.sh eject" >&2
        exit 1
    fi
else
    echo "Pas de disque de musique ($DISK) : musique en RAM. Le créer : make disk" >&2
    DISK=
fi

qemu_args "$AUDIO" "$DISK"
args=("${QEMU_ARGS[@]}" -serial mon:stdio)

if [ "${NOGRAPHIC:-0}" = 1 ]; then
    args+=(-display none -append "console=ttyAMA0 loglevel=6")
else
    # Écran : interface ZipodOS ; shell de secours sur le port série (terminal).
    # zoom-to-fit : la fenêtre se redimensionne en gardant les proportions.
    [ "$(uname)" = Darwin ] && args+=(-display cocoa,zoom-to-fit=on)
    args+=(-append "console=tty0 console=ttyAMA0 loglevel=6")
fi

exec qemu-system-arm "${args[@]}"
