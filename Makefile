# ZipodOS — build principal
#
#   make                  -> kernel + initramfs pour $(TARGET) (qemu par défaut)
#   make TARGET=n78       -> image pour l'iPod touch 5 (expérimental)
#   make run-qemu         -> lance l'image QEMU
#   make test             -> autotest des commandes système dans QEMU
#
# Le build doit tourner sous Linux : sur macOS, utiliser ./scripts/docker.sh make

include config.mk

TOP   := $(CURDIR)
BUILD ?= $(TOP)/build
OUT   ?= $(TOP)/out
JOBS  ?= $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)

export TOP BUILD OUT TARGET KERNEL_VERSION BUSYBOX_VERSION CROSS_COMPILE JOBS ZIPOD_VERSION
export NCURSES_VERSION NANO_VERSION HTOP_VERSION XZ_VERSION E2FSPROGS_VERSION

.PHONY: all busybox extras userspace rootfs kernel run-qemu test clean distclean help

all: kernel

busybox:
	scripts/build-busybox.sh

extras:
	scripts/build-extras.sh

userspace:
	$(MAKE) -C userspace OUT=$(BUILD)/userspace CROSS_COMPILE=$(CROSS_COMPILE)

rootfs: busybox extras userspace
	scripts/build-rootfs.sh

# L'initramfs est intégré au kernel : une seule image à charger sur l'appareil.
kernel: rootfs
	scripts/build-kernel.sh

run-qemu:
	scripts/run-qemu.sh

# Démarre l'image QEMU, lance zipod-selftest et échoue si un test échoue
test:
	scripts/test-qemu.sh

clean:
	rm -rf $(BUILD)/rootfs $(BUILD)/kernel-* $(BUILD)/userspace $(OUT)

# Ne supprime que le contenu de build/ (qui peut être un volume Docker monté).
distclean:
	rm -rf $(BUILD)/* $(OUT)

help:
	@sed -n '3,9p' Makefile
