#!/usr/bin/env bash
# Exécute une commande dans le conteneur de build ipodOS.
#   ./scripts/docker.sh make
#   ./scripts/docker.sh make TARGET=n78
#   ./scripts/docker.sh          -> shell
#
# build/ est un volume Docker et non un dossier de l'hôte : les sources du kernel
# contiennent des fichiers qui ne diffèrent que par la casse, ce que le système
# de fichiers macOS (insensible à la casse) ne supporte pas. Les images finales
# sortent dans out/ sur l'hôte.
set -euo pipefail

TOP=$(cd "$(dirname "$0")/.." && pwd)
IMAGE=ipodos-builder

docker build -q -t "$IMAGE" "$TOP" >/dev/null

tty_flags=-i
[ -t 0 ] && tty_flags=-it

exec docker run --rm $tty_flags \
    -v "$TOP":/ipod \
    -v ipodos-build:/ipod/build \
    -w /ipod "$IMAGE" "${@:-bash}"
