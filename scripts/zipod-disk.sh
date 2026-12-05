#!/usr/bin/env bash
# Branche le disque de musique de QEMU sur l'ordinateur, comme on brancherait
# l'iPod en USB : il apparaît dans le Finder (ou le gestionnaire de fichiers)
# et on y glisse sa musique dans le dossier Musique.
#
#   ./scripts/zipod-disk.sh open     ouvrir le disque (QEMU doit être arrêté)
#   ./scripts/zipod-disk.sh eject    l'éjecter avant de relancer QEMU
#   ./scripts/zipod-disk.sh status   disque ouvert ou non
#
# Formats lus par ZipodOS : MP3, FLAC, OGG, WAV. Ranger de préférence en
# Musique/Artiste/Album/01 Titre.mp3 (les étiquettes des fichiers priment).
set -euo pipefail

TOP=${TOP:-$(cd "$(dirname "$0")/.." && pwd)}
IMG=${ZIPOD_DISK:-$TOP/out/qemu/zipod-disk.img}

die() { echo "$*" >&2; exit 1; }

[ -f "$IMG" ] || die "Disque absent ($IMG). Le créer : ./scripts/docker.sh make disk"

qemu_running() { pgrep -f "qemu-system-arm.*$(basename "$IMG")" >/dev/null 2>&1; }

case "$(uname)" in
Darwin)
    attached() { hdiutil info 2>/dev/null | awk -v img="$IMG" '
        /^image-path/ { found = (index($0, img) > 0) }
        found && /^\/dev\/disk/ { print $1; exit }'; }
    case "${1:-}" in
    open)
        qemu_running && die "QEMU utilise le disque : éteindre ZipodOS d'abord (poweroff)."
        dev=$(attached)
        if [ -z "$dev" ]; then
            hdiutil attach -imagekey diskimage-class=CRawDiskImage "$IMG" >/dev/null 2>&1
            dev=$(attached)
        fi
        mnt=$(diskutil info "$dev" | sed -n 's/^ *Mount Point: *//p')
        [ -n "$mnt" ] || die "Disque attaché ($dev) mais non monté."
        open "$mnt/Musique"
        echo "Disque ZIPOD ouvert : $mnt"
        echo "Copier la musique dans Musique/, puis : ./scripts/zipod-disk.sh eject"
        ;;
    eject)
        dev=$(attached)
        [ -n "$dev" ] || { echo "Disque déjà éjecté."; exit 0; }
        mnt=$(diskutil info "$dev" | sed -n 's/^ *Mount Point: *//p')
        # fichiers cachés créés par macOS (._*, .DS_Store…) : inutiles sur l'iPod
        [ -n "$mnt" ] && { dot_clean -m "$mnt" 2>/dev/null || true
                           rm -rf "$mnt/.fseventsd" "$mnt/.Trashes" "$mnt/.Spotlight-V100" 2>/dev/null || true; }
        hdiutil detach "$dev" >/dev/null 2>&1
        echo "Disque éjecté : relancer ZipodOS (./scripts/run-qemu.sh)."
        ;;
    status)
        dev=$(attached)
        if [ -n "$dev" ]; then echo "Ouvert sur le Mac ($dev)"; else echo "Éjecté"; fi
        ;;
    *) sed -n '2,11s/^# \{0,1\}//p' "$0"; exit 1 ;;
    esac
    ;;
Linux)
    attached() { losetup -j "$IMG" 2>/dev/null | cut -d: -f1 | head -n 1; }
    case "${1:-}" in
    open)
        qemu_running && die "QEMU utilise le disque : éteindre ZipodOS d'abord (poweroff)."
        dev=$(attached)
        [ -n "$dev" ] || dev=$(udisksctl loop-setup -f "$IMG" | grep -o '/dev/loop[0-9]*')
        udisksctl mount -b "$dev" 2>/dev/null || true
        mnt=$(findmnt -n -o TARGET "$dev")
        xdg-open "$mnt/Musique" >/dev/null 2>&1 || true
        echo "Disque ZIPOD ouvert : $mnt"
        ;;
    eject)
        dev=$(attached)
        [ -n "$dev" ] || { echo "Disque déjà éjecté."; exit 0; }
        udisksctl unmount -b "$dev" >/dev/null 2>&1 || true
        udisksctl loop-delete -b "$dev"
        echo "Disque éjecté."
        ;;
    status)
        if [ -n "$(attached)" ]; then echo "Ouvert ($(attached))"; else echo "Éjecté"; fi
        ;;
    *) sed -n '2,11s/^# \{0,1\}//p' "$0"; exit 1 ;;
    esac
    ;;
*) die "Système non pris en charge" ;;
esac
