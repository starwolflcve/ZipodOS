# ipodOS — configuration globale du build

# Cible : qemu (simulateur : machine virt, écran 640x1136) ou n78 (iPod touch 5e gen.)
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
# Codec SBC du Bluetooth (zbt : son vers les casques)
SBC_VERSION     ?= 2.0

# Interface graphique : bibliothèque LVGL et police Inter
LVGL_VERSION    ?= 9.2.2
INTER_VERSION   ?= 4.1

# Toolchain ARMv7 hard-float
CROSS_COMPILE   ?= arm-linux-gnueabihf-

IPOD_VERSION   ?= 0.4-beta
