#!/usr/bin/env bash
# Démarre ZipodOS dans QEMU sans écran, lance zipod-selftest puis éteint.
# Code de sortie 0 si tous les tests passent.
set -euo pipefail

TOP=${TOP:-$(cd "$(dirname "$0")/.." && pwd)}
OUT=${OUT:-$TOP/out}
D="$OUT/qemu"
LOG="$D/selftest.log"
AUDIO="$D/selftest-audio.wav"
DISK="$D/zipod-disk.img"
TIMEOUT=${TIMEOUT:-300}

[ -f "$D/zImage" ] || { echo "Image absente : lancer d'abord 'make TARGET=qemu'" >&2; exit 1; }

# Disque de musique en lecture seule pour le test (snapshot : rien n'est écrit)
drive=()
[ -f "$DISK" ] && drive=(-drive "if=sd,format=raw,file=$DISK,snapshot=on")

echo "Démarrage de ZipodOS dans QEMU pour l'autotest (max ${TIMEOUT}s)..."
rm -f "$AUDIO"
qemu-system-arm -M vexpress-a9,audiodev=snd0 -smp 2 -m 512M \
    -kernel "$D/zImage" -dtb "$D/zipod-qemu.dtb" \
    -audiodev "wav,id=snd0,path=$AUDIO" ${drive[@]+"${drive[@]}"} \
    -nic user,model=lan9118 -display none -monitor none \
    -serial "file:$LOG" -no-reboot \
    -append "console=ttyAMA0 loglevel=4 zipod.selftest" &
pid=$!

for _ in $(seq "$TIMEOUT"); do
    kill -0 "$pid" 2>/dev/null || break
    sleep 1
done
if kill -0 "$pid" 2>/dev/null; then
    kill "$pid"
    echo "ERREUR : délai dépassé. Journal : $LOG" >&2
    exit 1
fi

sed -n '/ZipodOS selftest -/,/^RESULTAT/p' "$LOG" | sed 's/^Please press Enter to activate this console\. //'
grep -q "^RESULTAT : .* 0 echec" "$LOG" || exit 1

# Le son joué par zmusic doit être arrivé sur la carte son émulée
heard=$(set +o pipefail; tail -c +45 "$AUDIO" 2>/dev/null | LC_ALL=C tr -d '\000' | head -c 4096 | wc -c)
if [ "${heard:-0}" -gt 1000 ]; then
    echo "Sortie audio : OK ($(( $(wc -c < "$AUDIO") / 1024 )) Kio de son reçus par QEMU)"
else
    echo "Sortie audio : ECHEC (aucun son reçu par QEMU, voir $AUDIO)" >&2
    exit 1
fi
