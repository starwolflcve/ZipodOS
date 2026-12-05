# Programmes ZipodOS (liés en statique : pas de libc dans l'initramfs)
CROSS_COMPILE ?= arm-linux-gnueabihf-
CC     := $(CROSS_COMPILE)gcc
CFLAGS := -Os -Wall -Wextra -std=c99 -D_DEFAULT_SOURCE
OUT    ?= build

all: $(OUT)/zsplash $(OUT)/zmusic

$(OUT)/zsplash: zsplash/zsplash.c
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -static -o $@ $<

# Décodeurs tiers (domaine public) : compilés à part, sans avertissements
ZMUSIC_SRC := zmusic/zmusic.c zmusic/pcm.c
$(OUT)/zmusic-decoder.o: zmusic/decoder.c zmusic/zmusic.h third_party/*.h third_party/stb_vorbis.c
	@mkdir -p $(OUT)
	$(CC) -O2 -std=gnu99 -w -c -o $@ $<

$(OUT)/stb_vorbis.o: third_party/stb_vorbis.c
	@mkdir -p $(OUT)
	$(CC) -O2 -std=gnu99 -w -DSTB_VORBIS_NO_PUSHDATA_API -c -o $@ $<

$(OUT)/zmusic: $(ZMUSIC_SRC) zmusic/zmusic.h $(OUT)/zmusic-decoder.o $(OUT)/stb_vorbis.o
	$(CC) -O2 -Wall -Wextra -std=gnu99 -static -pthread -o $@ $(ZMUSIC_SRC) $(OUT)/zmusic-decoder.o $(OUT)/stb_vorbis.o -lm
	$(CROSS_COMPILE)strip $@

clean:
	rm -rf $(OUT)

.PHONY: all clean
