#!/usr/bin/env bash
# Crée le disque de musique de QEMU (out/qemu/zipod-disk.img) s'il n'existe pas.
# C'est l'équivalent du stockage de l'iPod : une partition FAT32 « ZIPOD »
# avec Musique/ et Jeux/, qui survit aux redémarrages. Un disque existant
# n'est jamais écrasé (il contient la musique de l'utilisateur).
#   DISK_SIZE=4G make disk     taille (puissance de 2, exigé par la carte SD de QEMU)
source "$(dirname "$0")/lib.sh"

IMG="$OUT/qemu/zipod-disk.img"
SIZE=${DISK_SIZE:-1G}

if [ -f "$IMG" ]; then
    log "Disque de musique déjà présent : $IMG (conservé)"
    exit 0
fi

log "Création du disque de musique ($SIZE) : $IMG"
mkdir -p "$OUT/qemu"
truncate -s "$SIZE" "$IMG.tmp"
mkfs.vfat -F 32 -n ZIPOD "$IMG.tmp" >/dev/null
export MTOOLS_SKIP_CHECK=1
export LC_ALL=C.UTF-8          # noms de fichiers accentués
mmd -i "$IMG.tmp" ::/Musique ::/Jeux ::/.zipod
# macOS : ne pas indexer ce disque avec Spotlight (évite des fichiers cachés)
touch "$BUILD/.metadata_never_index"
mcopy -i "$IMG.tmp" "$BUILD/.metadata_never_index" ::/

# Morceaux de démo générés (un par format : MP3, FLAC, OGG)
demo="$BUILD/demo-music"
rm -rf "$demo" && mkdir -p "$demo"
python3 "$TOP/scripts/gen-sounds.py" demo "$demo"
lame --quiet -V 4 --id3v2-only --id3v2-utf16 --tt "Premier démarrage" --ta ZipodOS --tl "Démo" --tn 1 \
    "$demo/1.wav" "$demo/01 Premier démarrage.mp3"
flac --silent -5 -T TITLE="Mode disque" -T ARTIST=ZipodOS -T ALBUM="Démo" -T TRACKNUMBER=2 \
    -o "$demo/02 Mode disque.flac" "$demo/2.wav"
oggenc --quiet -q 4 -t "Batterie pleine" -a ZipodOS -l "Démo" -N 3 \
    -o "$demo/03 Batterie pleine.ogg" "$demo/3.wav"
mmd -i "$IMG.tmp" ::/Musique/ZipodOS ::/Musique/ZipodOS/Démo
mcopy -i "$IMG.tmp" "$demo"/0*.* "::/Musique/ZipodOS/Démo/"

mv "$IMG.tmp" "$IMG"
log "Disque prêt. Ajouter de la musique : ./scripts/zipod-disk.sh open (macOS/Linux)"
