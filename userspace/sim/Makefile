# Simulateur ipodOS : ipod-ui, zmusic et zbt compilés pour l'ordinateur (macOS
# ou Linux), avec SDL3 pour l'écran, la souris, le clavier et le son, et un
# faux Bluetooth (bt-sim.c).
# Se lance par « make sim » à la racine : scripts/sim.sh télécharge LVGL,
# trouve SDL3 et appelle ce Makefile.
CC          ?= cc
OUT         ?= ../../build/sim
LVGL_DIR    ?=
SDL_CFLAGS  ?=
SDL_LIBS    ?= -lSDL3

# Différences avec l'iPod : couche matérielle SDL, fichiers sous out/sim/ (".")
SIM_FLAGS   := -DIPOD_SIM -DIPOD_ROOT='"."'
UI_DIR      := ../ipod-ui
ZM_DIR      := ../zmusic
BT_DIR      := ../zbt
TP_DIR      := ../third_party
UI_SRC      := $(filter-out $(UI_DIR)/hal-linux.c,$(wildcard $(UI_DIR)/*.c)) hal-sim.c
ZM_SRC      := $(ZM_DIR)/zmusic.c pcm-sdl.c

LVGL_SRC    := $(shell find $(LVGL_DIR)/src -name '*.c')
LVGL_OBJ    := $(patsubst $(LVGL_DIR)/%.c,$(OUT)/lvgl/%.o,$(LVGL_SRC))
LVGL_CFLAGS := -O2 -std=gnu99 $(SIM_FLAGS) -DLV_CONF_INCLUDE_SIMPLE -I$(UI_DIR) -I$(LVGL_DIR)

all: $(OUT)/ipod-ui $(OUT)/zmusic $(OUT)/zbt

# LVGL : bibliothèque tierce, compilée sans avertissements
$(OUT)/lvgl/%.o: $(LVGL_DIR)/%.c $(UI_DIR)/lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(LVGL_CFLAGS) -w -c -o $@ $<

$(OUT)/liblvgl.a: $(LVGL_OBJ)
	@rm -f $@
	@echo "  AR      liblvgl.a ($(words $(LVGL_OBJ)) fichiers)"
	@ar rcs $@ $(LVGL_OBJ)

$(OUT)/ipod-ui: $(UI_SRC) $(UI_DIR)/ui.h $(UI_DIR)/lv_conf.h $(OUT)/liblvgl.a
	$(CC) $(LVGL_CFLAGS) $(SDL_CFLAGS) -g -Wall -Wextra -o $@ $(UI_SRC) $(OUT)/liblvgl.a $(SDL_LIBS) -lm

# zmusic : décodeurs tiers (domaine public) compilés à part, sans avertissements
$(OUT)/zmusic-decoder.o: $(ZM_DIR)/decoder.c $(ZM_DIR)/zmusic.h $(TP_DIR)/*.h $(TP_DIR)/stb_vorbis.c
	@mkdir -p $(OUT)
	$(CC) -O2 -std=gnu99 -w $(SIM_FLAGS) -c -o $@ $<

$(OUT)/stb_vorbis.o: $(TP_DIR)/stb_vorbis.c
	@mkdir -p $(OUT)
	$(CC) -O2 -std=gnu99 -w -DSTB_VORBIS_NO_PUSHDATA_API -c -o $@ $<

$(OUT)/zmusic: $(ZM_SRC) $(ZM_DIR)/zmusic.h $(OUT)/zmusic-decoder.o $(OUT)/stb_vorbis.o
	$(CC) -O2 -g -Wall -Wextra -std=gnu99 $(SIM_FLAGS) -I$(ZM_DIR) $(SDL_CFLAGS) -pthread \
		-o $@ $(ZM_SRC) $(OUT)/zmusic-decoder.o $(OUT)/stb_vorbis.o $(SDL_LIBS) -lm

# zbt : le vrai service, avec un contrôleur Bluetooth imaginaire
$(OUT)/zbt: $(BT_DIR)/zbt.c $(BT_DIR)/zbt.h bt-sim.c
	@mkdir -p $(OUT)
	$(CC) -O2 -g -Wall -Wextra -std=gnu99 $(SIM_FLAGS) -I$(BT_DIR) -pthread \
		-o $@ $(BT_DIR)/zbt.c bt-sim.c

clean:
	rm -rf $(OUT)/lvgl $(OUT)/liblvgl.a $(OUT)/ipod-ui $(OUT)/zmusic $(OUT)/zbt $(OUT)/*.o

.PHONY: all clean
