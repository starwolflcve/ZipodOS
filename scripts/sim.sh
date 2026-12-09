#!/usr/bin/env bash
# Simulateur ipodOS : l'interface (ipod-ui), le lecteur de musique (zmusic) et
# le service Bluetooth (zbt) tournent directement sur l'ordinateur, sans QEMU
# ni Docker. C'est le même code que sur l'iPod ; seule la couche matérielle
# change (userspace/sim/) : le Bluetooth y est imaginaire (bt-sim.c), avec
# quelques appareils pour essayer l'écran Bluetooth.
#
#   make sim                       compile si besoin et lance le simulateur
#   make sim MUSIQUE=~/Music/X     joue la musique d'un dossier de l'ordinateur
#
# Prérequis : un compilateur C et SDL3 (macOS : brew install sdl3 ;
# Linux : paquet libsdl3-dev).
# Compilation dans build/sim/. L'iPod simulé est dans out/sim/, une copie
# miniature de l'arborescence de l'iPod ; sa musique est dans out/sim/musique.
set -euo pipefail

TOP=$(cd "$(dirname "$0")/.." && pwd)
cfg() { sed -n "s/^$1 *?= *//p" "$TOP/config.mk"; }
LVGL_VERSION=${LVGL_VERSION:-$(cfg LVGL_VERSION)}
INTER_VERSION=${INTER_VERSION:-$(cfg INTER_VERSION)}
IPOD_VERSION=${IPOD_VERSION:-$(cfg IPOD_VERSION)}
B="$TOP/build/sim"
R="$TOP/out/sim"

log() { printf '\033[1;35m[sim]\033[0m %s\n' "$*"; }
die() { printf '\033[1;31m[sim]\033[0m %s\n' "$*" >&2; exit 1; }

# --- SDL3 ----------------------------------------------------------------------
if command -v pkg-config >/dev/null && pkg-config --exists sdl3; then
    SDL_CFLAGS=$(pkg-config --cflags sdl3)
    SDL_LIBS=$(pkg-config --libs sdl3)
elif command -v brew >/dev/null && p=$(brew --prefix sdl3 2>/dev/null) && [ -f "$p/include/SDL3/SDL.h" ]; then
    SDL_CFLAGS="-I$p/include"
    SDL_LIBS="-L$p/lib -lSDL3"
else
    die "SDL3 est nécessaire. macOS : brew install sdl3 ; Linux : paquet libsdl3-dev"
fi

# --- Sources : LVGL et police Inter (téléchargées une seule fois) -----------------
mkdir -p "$B/dl"
fetch() {
    [ -f "$2" ] && return 0
    log "Téléchargement de ${2##*/}"
    curl -fL --progress-bar -o "$2.part" "$1"
    mv "$2.part" "$2"
}
LVGL_DIR="$B/lvgl-$LVGL_VERSION"
if [ ! -d "$LVGL_DIR" ]; then
    fetch "https://github.com/lvgl/lvgl/archive/refs/tags/v$LVGL_VERSION.tar.gz" "$B/dl/lvgl-$LVGL_VERSION.tar.gz"
    tar -xzf "$B/dl/lvgl-$LVGL_VERSION.tar.gz" -C "$B"
fi
fonts="$R/usr/share/fonts"
if [ ! -f "$fonts/Inter-Medium.ttf" ]; then
    zip="$B/dl/Inter-$INTER_VERSION.zip"
    fetch "https://github.com/rsms/inter/releases/download/v$INTER_VERSION/Inter-$INTER_VERSION.zip" "$zip"
    mkdir -p "$fonts"
    python3 -I - "$zip" "$fonts" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
for name, dest in (("extras/ttf/Inter-Regular.ttf", "Inter-Regular.ttf"),
                   ("extras/ttf/Inter-SemiBold.ttf", "Inter-SemiBold.ttf"),
                   ("extras/ttf/Inter-Medium.ttf", "Inter-Medium.ttf"),          # horloges
                   ("LICENSE.txt", "Inter-LICENSE.txt")):
    open(f"{sys.argv[2]}/{dest}", "wb").write(z.read(name))
PY
fi

# Icônes d'applications (les mêmes que sur l'iPod)
mkdir -p "$R/usr/share/ipod-ui"
cp -R "$TOP/rootfs/overlay/usr/share/ipod-ui/icons" "$R/usr/share/ipod-ui/"

# --- Compilation -------------------------------------------------------------------
log "Compilation (build/sim)"
make -s -C "$TOP/userspace/sim" -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" \
    OUT="$B" LVGL_DIR="$LVGL_DIR" SDL_CFLAGS="$SDL_CFLAGS" SDL_LIBS="$SDL_LIBS"

# --- iPod simulé ---------------------------------------------------------------------
mkdir -p "$R/run" "$R/etc" "$R/media/ipod/Jeux" "$R/media/ipod/.ipod"
sed "s/@IPOD_VERSION@/$IPOD_VERSION/g" "$TOP/rootfs/overlay/etc/os-release" > "$R/etc/os-release"

# Musique : media/ipod/Musique est un lien, vers out/sim/musique (la musique
# du simulateur : morceaux de démo au premier lancement, puis ce qu'on y
# copie) ou, le temps d'un lancement, vers le dossier MUSIQUE=.
own="$R/musique"
if [ ! -d "$own" ]; then
    log "Création de morceaux de démonstration"
    demo="$own/ipodOS/Démo"
    mkdir -p "$demo"
    python3 "$TOP/scripts/gen-sounds.py" demo "$demo"
    mv "$demo/1.wav" "$demo/01 Premier démarrage.wav"
    mv "$demo/2.wav" "$demo/02 Mode disque.wav"
    mv "$demo/3.wav" "$demo/03 Batterie pleine.wav"
fi
MUSIQUE=${MUSIQUE:-}
MUSIQUE=${MUSIQUE/#\~/$HOME}            # « ~ » n'est pas développé par zsh dans make X=~/...
if [ -n "$MUSIQUE" ]; then
    target=$(cd "$MUSIQUE" 2>/dev/null && pwd) || die "Dossier introuvable : $MUSIQUE"
    music=$target
else
    target=../../musique                 # relatif à media/ipod
    music=out/sim/musique
fi
M="$R/media/ipod/Musique"
[ -L "$M" ] || [ ! -e "$M" ] || die "$M doit être un lien : déplacer ce dossier dans out/sim/musique"
ln -sfn "$target" "$M"

# --- Lancement -----------------------------------------------------------------------
cd "$R"
rm -f run/zmusic.sock run/zbt.sock
# À la sortie, quelle qu'en soit la cause (fenêtre fermée, Ctrl+C, terminal
# fermé, signal), arrêter l'interface et les services.
upid= bpid=
cleanup() { kill $upid $zpid $bpid 2>/dev/null || true; wait 2>/dev/null || true; }
trap cleanup EXIT
trap 'exit 130' INT TERM HUP
"$B/zmusic" daemon &
zpid=$!
"$B/zbt" daemon 2>/dev/null &
bpid=$!
for _ in $(seq 50); do [ -S run/zmusic.sock ] && [ -S run/zbt.sock ] && break; sleep 0.1; done

if [[ " $* " != *" --stdin "* ]]; then
    cat <<EOF

  Simulateur ipodOS : fermer la fenêtre (ou Cmd+Q) pour quitter
    souris          le doigt : toucher, glisser ; molette ou trackpad : défiler
    Échap ou H      bouton principal (2 appuis rapides : En écoute)
    P               marche/veille (maintenir 2 s : éteindre)
    ↑ ↓             volume
    espace  ← →     lecture/pause, morceau précédent/suivant
    C               capture d'écran dans out/sim/captures/
  Musique : $music

EOF
fi
# En arrière-plan, pour que « wait » laisse les signaux interrompre le script
# (<&0 : garder l'entrée standard, utilisée par --stdin).
"$B/ipod-ui" "$@" <&0 &
upid=$!
wait $upid
