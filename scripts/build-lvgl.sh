#!/usr/bin/env bash
# Récupère les sources de l'interface graphique : LVGL (bibliothèque d'interface,
# rendu logiciel) et la police Inter (licence OFL). La compilation se fait
# dans userspace/Makefile.
source "$(dirname "$0")/lib.sh"

fetch_extract "https://github.com/lvgl/lvgl/archive/refs/tags/v$LVGL_VERSION.tar.gz" \
    "$BUILD/lvgl-$LVGL_VERSION"

# Correctif du pilote tactile de LVGL 9.2 : un contact multipoint n'était
# reconnu que si son identifiant de suivi valait 0. Les vrais contrôleurs
# numérotent les contacts 1, 2, 3… ; tout identifiant positif = doigt posé.
# (Idempotent : sans effet si déjà appliqué.)
sed -i 's/else if(in.value == 0) dsc->state = LV_INDEV_STATE_PRESSED;/else if(in.value >= 0) dsc->state = LV_INDEV_STATE_PRESSED;/' \
    "$BUILD/lvgl-$LVGL_VERSION/src/drivers/evdev/lv_evdev.c"

fonts="$BUILD/fonts"
if [ ! -f "$fonts/Inter-Medium.ttf" ]; then
    zip="$DL/Inter-$INTER_VERSION.zip"
    if [ ! -f "$zip" ]; then
        log "Téléchargement de la police Inter $INTER_VERSION"
        wget -q --show-progress -O "$zip.part" \
            "https://github.com/rsms/inter/releases/download/v$INTER_VERSION/Inter-$INTER_VERSION.zip"
        mv "$zip.part" "$zip"
    fi
    mkdir -p "$fonts"
    python3 - "$zip" "$fonts" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
for name, dest in (("extras/ttf/Inter-Regular.ttf", "Inter-Regular.ttf"),
                   ("extras/ttf/Inter-SemiBold.ttf", "Inter-SemiBold.ttf"),
                   ("extras/ttf/Inter-Medium.ttf", "Inter-Medium.ttf"),          # horloges
                   ("LICENSE.txt", "Inter-LICENSE.txt")):
    open(f"{sys.argv[2]}/{dest}", "wb").write(z.read(name))
PY
fi
