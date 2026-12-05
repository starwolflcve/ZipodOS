#!/usr/bin/env bash
# Lance ZipodOS dans QEMU (machine vexpress-a9 : Cortex-A9, comme l'Apple A5).
#   NOGRAPHIC=1 ./scripts/run-qemu.sh   -> console série uniquement (Docker, SSH)
# Quitter : Ctrl-A puis X.
set -euo pipefail

TOP=${TOP:-$(cd "$(dirname "$0")/.." && pwd)}
OUT=${OUT:-$TOP/out}
D="$OUT/qemu"

[ -f "$D/zImage" ] || { echo "Image absente : lancer d'abord 'make TARGET=qemu'" >&2; exit 1; }

args=(-M vexpress-a9 -smp 2 -m 512M
      -kernel "$D/zImage" -dtb "$D/zipod-qemu.dtb"
      -nic user,model=lan9118          # réseau : NAT vers internet (DHCP)
      -serial mon:stdio)

if [ "${NOGRAPHIC:-0}" = 1 ]; then
    args+=(-display none -append "console=ttyAMA0 loglevel=6")
else
    # Écran : framebuffer (fbcon + splash) ; console de secours sur le port série.
    args+=(-append "console=tty0 console=ttyAMA0 loglevel=6")
fi

exec qemu-system-arm "${args[@]}"
