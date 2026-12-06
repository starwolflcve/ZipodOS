# ZipodOS — build principal
#
#   make                  -> kernel + initramfs pour $(TARGET) (qemu par défaut)
#   make TARGET=n78       -> image pour l'iPod touch 5 (expérimental)
#   make run-qemu         -> lance l'image QEMU
#   make disk             -> disque de musique de QEMU (créé une seule fois)
#   make test             -> autotest des commandes système dans QEMU
#
# Le build doit tourner sous Linux : sur macOS, utiliser ./scripts/docker.sh make

include config.mk

TOP   := $(CURDIR)
BUILD ?= $(TOP)/build
OUT   ?= $(TOP)/out
JOBS  ?= $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)

export TOP BUILD OUT TARGET KERNEL_VERSION BUSYBOX_VERSION CROSS_COMPILE JOBS ZIPOD_VERSION
export NCURSES_VERSION NANO_VERSION HTOP_VERSION XZ_VERSION E2FSPROGS_VERSION LVGL_VERSION INTER_VERSION

.PHONY: all busybox extras lvgl userspace rootfs kernel disk run-qemu test clean distclean help

ifeq ($(TARGET),qemu)
all: kernel disk
else
all: kernel
endif

busybox:
	scripts/build-busybox.sh

extras:
	scripts/build-extras.sh

lvgl:
	scripts/build-lvgl.sh

userspace: lvgl
	$(MAKE) -C userspace -j$(JOBS) OUT=$(BUILD)/userspace CROSS_COMPILE=$(CROSS_COMPILE) \
		LVGL_DIR=$(BUILD)/lvgl-$(LVGL_VERSION)

rootfs: busybox extras userspace
	scripts/build-rootfs.sh

# L'initramfs est intégré au kernel : une seule image à charger sur l'appareil.
kernel: rootfs
	scripts/build-kernel.sh

# Stockage de musique de QEMU (jamais écrasé : il contient la musique copiée)
disk:
	scripts/build-disk.sh

run-qemu:
	scripts/run-qemu.sh

# Démarre l'image QEMU, lance zipod-selftest et échoue si un test échoue
test:
	scripts/test-qemu.sh

# Le disque de musique (out/qemu/zipod-disk.img) n'est jamais supprimé : il
# contient la musique copiée. L'effacer à la main pour repartir de zéro.
KEEP := ! -name zipod-disk.img

clean:
	rm -rf $(BUILD)/rootfs $(BUILD)/kernel-* $(BUILD)/userspace
	-find $(OUT) -type f $(KEEP) -delete 2>/dev/null

# Ne supprime que le contenu de build/ (qui peut être un volume Docker monté).
distclean:
	rm -rf $(BUILD)/*
	-find $(OUT) -type f $(KEEP) -delete 2>/dev/null

help:
	@sed -n '3,10p' Makefile
