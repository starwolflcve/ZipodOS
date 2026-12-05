# Fonctions communes aux scripts de build (à sourcer).
set -euo pipefail

: "${TOP:?lancer via make}"
: "${BUILD:?lancer via make}"
: "${OUT:?lancer via make}"

DL="$BUILD/dl"
mkdir -p "$DL" "$OUT"

log() { printf '\033[1;35m[zipod]\033[0m %s\n' "$*"; }

# fetch_extract URL DOSSIER_ATTENDU : télécharge (avec cache) et extrait dans $BUILD
fetch_extract() {
    local url=$1 dest=$2 file="$DL/${1##*/}"
    [ -d "$dest" ] && return 0
    if [ ! -f "$file" ]; then
        log "Téléchargement de ${url##*/}"
        wget -q --show-progress -O "$file.part" "$url"
        mv "$file.part" "$file"
    fi
    log "Extraction de ${file##*/}"
    tar -xf "$file" -C "$BUILD"
}
