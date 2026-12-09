# Programmes ipodOS (liés en statique : pas de libc dans l'initramfs)
CROSS_COMPILE ?= arm-linux-gnueabihf-
CC     := $(CROSS_COMPILE)gcc
AR     := $(CROSS_COMPILE)ar
CFLAGS := -Os -Wall -Wextra -std=c99 -D_DEFAULT_SOURCE
OUT    ?= build
# Sources de LVGL (téléchargées par scripts/build-lvgl.sh)
LVGL_DIR ?=
# Bibliothèques compilées pour la cible (libsbc : scripts/build-extras.sh)
SYSROOT  ?=

all: $(OUT)/zsplash $(OUT)/zmusic $(OUT)/btfake $(if $(LVGL_DIR),$(OUT)/ipod-ui) \
     $(if $(SYSROOT),$(OUT)/zbt)

$(OUT)/zsplash: zsplash/zsplash.c
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -static -o $@ $<

# ---- zmusic : lecteur de musique --------------------------------------------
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

# ---- zbt : service Bluetooth --------------------------------------------------
ZBT_SRC := zbt/zbt.c zbt/mgmt.c zbt/l2cap.c zbt/sdp.c zbt/hid.c zbt/a2dp.c zbt/avrcp.c
$(OUT)/zbt: $(ZBT_SRC) zbt/zbt.h zbt/bt.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -std=gnu99 -static -pthread -I$(SYSROOT)/usr/include -o $@ $(ZBT_SRC) \
		-L$(SYSROOT)/usr/lib -lsbc
	$(CROSS_COMPILE)strip $@

# btfake : adaptateur Bluetooth virtuel (essais sous QEMU)
$(OUT)/btfake: zbt/btfake.c
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -static -o $@ $<
	$(CROSS_COMPILE)strip $@

# ---- ipod-ui : interface graphique (LVGL) ----------------------------------
ifneq ($(LVGL_DIR),)
UI_DIR      := ipod-ui
UI_SRC      := $(wildcard $(UI_DIR)/*.c)
LVGL_SRC    := $(shell find $(LVGL_DIR)/src -name '*.c')
LVGL_OBJ    := $(patsubst $(LVGL_DIR)/%.c,$(OUT)/lvgl/%.o,$(LVGL_SRC))
LVGL_CFLAGS := -O2 -std=gnu99 -DLV_CONF_INCLUDE_SIMPLE -I$(UI_DIR) -I$(LVGL_DIR) \
               -ffunction-sections -fdata-sections

# LVGL : bibliothèque tierce, compilée sans avertissements
$(OUT)/lvgl/%.o: $(LVGL_DIR)/%.c $(UI_DIR)/lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(LVGL_CFLAGS) -w -c -o $@ $<

$(OUT)/liblvgl.a: $(LVGL_OBJ)
	@rm -f $@
	@echo "  AR      liblvgl.a ($(words $(LVGL_OBJ)) fichiers)"
	@$(AR) rcs $@ $(LVGL_OBJ)

$(OUT)/ipod-ui: $(UI_SRC) $(UI_DIR)/ui.h $(UI_DIR)/lv_conf.h $(OUT)/liblvgl.a
	$(CC) $(LVGL_CFLAGS) -Wall -Wextra -static -o $@ $(UI_SRC) $(OUT)/liblvgl.a -lm -Wl,--gc-sections
	$(CROSS_COMPILE)strip $@
endif

clean:
	rm -rf $(OUT)

.PHONY: all clean
