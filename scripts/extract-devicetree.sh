#!/usr/bin/env bash
# Extrait le DeviceTree Apple de l'iPod touch 5 (N78AP) et le convertit en texte.
#
# Le DeviceTree d'Apple décrit tout le matériel : adresses des blocs, interruptions,
# broches GPIO, puces sur les bus I2C/SPI. C'est la référence pour écrire le
# device tree Linux (kernel/dts/ipod-n78.dts) et les pilotes. Le résumé utile
# est dans docs/DEVICETREE-N78.md.
#
#   ./scripts/extract-devicetree.sh            iOS 9.3.5 (13G36), le plus récent
#   ./scripts/extract-devicetree.sh 13A452     une autre version (identifiant de build)
#
# Étapes : adresse du firmware chez Apple (api.ipsw.me), téléchargement du seul
# fichier DeviceTree dans l'archive (requêtes HTTP partielles : environ 80 Ko au
# lieu de 1,6 Go), clé de déchiffrement publiée (api.ipsw.me), AES-256 (openssl),
# conversion en texte.
#
# Résultat dans out/devicetree/ (non versionné : ce sont des données d'Apple).
set -euo pipefail

TOP=$(cd "$(dirname "$0")/.." && pwd)
DEV=iPod5,1
BUILD_ID=${1:-13G36}
DST="$TOP/out/devicetree"
T="$TOP/scripts/tools"
mkdir -p "$DST"

for c in curl openssl python3; do
    command -v "$c" >/dev/null || { echo "Commande manquante : $c" >&2; exit 1; }
done

echo "Recherche du firmware $DEV $BUILD_ID..."
url=$(curl -fsS "https://api.ipsw.me/v4/ipsw/$DEV/$BUILD_ID" |
      python3 -c 'import json,sys; print(json.load(sys.stdin)["url"])')
echo "  $url"

img="$DST/DeviceTree.n78ap.$BUILD_ID.img3"
python3 "$T/remotezip.py" "$url" get \
    Firmware/all_flash/all_flash.n78ap.production/DeviceTree.n78ap.img3 "$img" >/dev/null
echo "DeviceTree téléchargé ($(wc -c < "$img" | tr -d ' ') octets)"

read -r key iv < <(curl -fsS "https://api.ipsw.me/v4/keys/ipsw/$DEV/$BUILD_ID" | python3 -c '
import json, sys
for k in json.load(sys.stdin).get("keys", []):
    if k.get("image") == "DeviceTree":
        print(k["key"], k["iv"]); break
else:
    sys.exit("pas de clé publiée pour ce DeviceTree")')

python3 "$T/img3.py" "$img" "$DST/dt.enc"
openssl enc -d -aes-256-cbc -nopad -K "$key" -iv "$iv" -in "$DST/dt.enc" -out "$DST/dt.bin"
cat "$DST/dt.enc.tail" >> "$DST/dt.bin"
rm -f "$DST/dt.enc" "$DST/dt.enc.tail"
mv "$DST/dt.bin" "$DST/n78ap-$BUILD_ID.dtree"

python3 "$T/adt2txt.py" "$DST/n78ap-$BUILD_ID.dtree" > "$DST/n78ap-$BUILD_ID.txt"
head -c 300 "$DST/n78ap-$BUILD_ID.txt" | grep -q '"N78AP"' ||
    { echo "Le déchiffrement semble avoir échoué (clé ?)." >&2; exit 1; }
echo "Texte : $DST/n78ap-$BUILD_ID.txt ($(wc -l < "$DST/n78ap-$BUILD_ID.txt" | tr -d ' ') lignes)"
