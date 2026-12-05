# Programmes ZipodOS (liés en statique : pas de libc dans l'initramfs)
CROSS_COMPILE ?= arm-linux-gnueabihf-
CC     := $(CROSS_COMPILE)gcc
CFLAGS := -Os -Wall -Wextra -std=c99 -D_DEFAULT_SOURCE
OUT    ?= build

all: $(OUT)/zsplash

$(OUT)/zsplash: zsplash/zsplash.c
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -static -o $@ $<

clean:
	rm -rf $(OUT)

.PHONY: all clean
