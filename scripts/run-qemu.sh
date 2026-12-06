#!/usr/bin/env bash
# Lance ipodOS dans QEMU, dans une fenêtre à la taille de l'écran de l'iPod
# (machine décrite dans scripts/qemu-machine.sh).
#   NOGRAPHIC=1 ./scripts/run-qemu.sh   -> console série uniquement (Docker, SSH)
#   QEMU_AUDIO=none ./scripts/run-qemu.sh -> sans son
# Quitter : poweroff dans ipodOS, ou Ctrl-A puis X dans le terminal.
set -euo pipefail

TOP=${TOP:-$(cd "$(dirname "$0")/.." && pwd)}
OUT=${OUT:-$TOP/out}
D="$OUT/qemu"

[ -f "$D/zImage" ] || { echo "Image absente : lancer d'abord 'make TARGET=qemu'" >&2; exit 1; }
. "$TOP/scripts/qemu-machine.sh"

DISK=${IPOD_DISK:-$D/ipod-disk.img}

# Son : sortie audio de l'ordinateur (QEMU_AUDIO=none pour couper)
case "$(uname)" in
    Darwin) AUDIO=${QEMU_AUDIO:-coreaudio} ;;
    *)      AUDIO=${QEMU_AUDIO:-pa} ;;
esac

# Stockage de musique : disque virtio (équivalent de la mémoire de l'iPod)
if [ -f "$DISK" ]; then
    if command -v hdiutil >/dev/null && hdiutil info 2>/dev/null | grep -F "$(basename "$DISK")" >/dev/null; then
        echo "Le disque de musique est ouvert sur le Mac : l'éjecter d'abord" >&2
        echo "  ./scripts/ipod-disk.sh eject" >&2
        exit 1
    fi
else
    echo "Pas de disque de musique ($DISK) : musique en RAM. Le créer : make disk" >&2
    DISK=
fi

# Taille de l'écran simulé. L'iPod fait 640x1136 : sur la plupart des Mac,
# c'est plus haut que l'écran. On réduit alors l'écran simulé (mêmes
# proportions) pour que la fenêtre tienne en entier. IPOD_SCALE=100 force la
# taille réelle, IPOD_SCALE=60 force 60 %.
if [ -z "${IPOD_SCALE:-}" ] && [ "$(uname)" = Darwin ] && [ "${NOGRAPHIC:-0}" != 1 ]; then
    avail=$(osascript -l JavaScript -e \
        'ObjC.import("AppKit"); Math.floor($.NSScreen.mainScreen.visibleFrame.size.height)' 2>/dev/null || echo 0)
    if [ "${avail:-0}" -gt 0 ] && [ "$avail" -lt 1176 ]; then
        IPOD_SCALE=$(( (avail - 40) * 100 / 1136 ))   # 40 : barre de titre + marge
    fi
fi
IPOD_SCALE=${IPOD_SCALE:-100}
[ "$IPOD_SCALE" -lt 40 ] && IPOD_SCALE=40
[ "$IPOD_SCALE" -gt 100 ] && IPOD_SCALE=100
IPOD_W=$(( 640 * IPOD_SCALE / 100 / 40 * 40 ))        # multiple de 40 : proportions exactes
IPOD_H=$(( IPOD_W * 1136 / 640 ))
export IPOD_W IPOD_H
[ "$IPOD_SCALE" -lt 100 ] && echo "Écran simulé réduit à ${IPOD_W}x${IPOD_H} pour tenir dans l'écran du Mac (IPOD_SCALE=100 : taille réelle)."

qemu_args "$AUDIO" "$DISK"
args=("${QEMU_ARGS[@]}" -serial mon:stdio)

if [ "${NOGRAPHIC:-0}" = 1 ]; then
    args+=(-display none -append "console=ttyAMA0 loglevel=6")
else
    # Écran : interface ipodOS ; shell de secours sur le port série (terminal).
    # zoom-to-fit : la fenêtre se redimensionne en gardant les proportions.
    [ "$(uname)" = Darwin ] && args+=(-display cocoa,zoom-to-fit=on)
    args+=(-append "console=tty0 console=ttyAMA0 loglevel=6")
fi

exec qemu-system-arm "${args[@]}"
