#!/usr/bin/env bash
# Démarre ZipodOS dans QEMU sans écran, lance zipod-selftest puis éteint.
# Code de sortie 0 si tous les tests passent.
set -euo pipefail

TOP=${TOP:-$(cd "$(dirname "$0")/.." && pwd)}
OUT=${OUT:-$TOP/out}
D="$OUT/qemu"
LOG="$D/selftest.log"
TIMEOUT=${TIMEOUT:-300}

[ -f "$D/zImage" ] || { echo "Image absente : lancer d'abord 'make TARGET=qemu'" >&2; exit 1; }

echo "Démarrage de ZipodOS dans QEMU pour l'autotest (max ${TIMEOUT}s)..."
qemu-system-arm -M vexpress-a9 -smp 2 -m 512M \
    -kernel "$D/zImage" -dtb "$D/zipod-qemu.dtb" \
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
grep -q "^RESULTAT : .* 0 echec" "$LOG"
