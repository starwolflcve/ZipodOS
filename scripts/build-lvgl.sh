#!/usr/bin/env bash
# Récupère les sources de l'interface graphique : LVGL (bibliothèque d'interface,
# rendu logiciel) et la police Inter (licence OFL). La compilation se fait
# dans userspace/Makefile.
source "$(dirname "$0")/lib.sh"

fetch_extract "https://github.com/lvgl/lvgl/archive/refs/tags/v$LVGL_VERSION.tar.gz" \
    "$BUILD/lvgl-$LVGL_VERSION"

fonts="$BUILD/fonts"
if [ ! -f "$fonts/Inter-SemiBold.ttf" ]; then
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
                   ("LICENSE.txt", "Inter-LICENSE.txt")):
    open(f"{sys.argv[2]}/{dest}", "wb").write(z.read(name))
PY
fi
