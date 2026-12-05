# ZipodOS — configuration globale du build

# Cible : qemu (vexpress-a9, Cortex-A9 émulé) ou n78 (iPod touch 5e gen.)
TARGET          ?= qemu

# Versions des composants
KERNEL_VERSION  ?= 6.12.20
BUSYBOX_VERSION ?= 1.36.1

# Outils compilés en plus de BusyBox (scripts/build-extras.sh)
NCURSES_VERSION ?= 6.5
NANO_VERSION    ?= 8.2
HTOP_VERSION    ?= 3.3.0
XZ_VERSION      ?= 5.6.3
E2FSPROGS_VERSION ?= 1.47.1

# Toolchain ARMv7 hard-float
CROSS_COMPILE   ?= arm-linux-gnueabihf-

ZIPOD_VERSION   ?= 0.1
