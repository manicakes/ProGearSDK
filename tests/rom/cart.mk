# Builds one test cartridge. Used by Makefile, which sets GAME_NAME.

SDK_PATH = ../../progear
include $(SDK_PATH)/progear.mk

GAME_SOURCES = src/$(GAME_NAME).c rt.c
GAME_CFLAGS = -I.
SONG = ../../demos/showcase/assets/downtown.yaml
SONG_YAML = $(SONG) $(SONG)
BUILD_DIR = build/$(GAME_NAME)
GEN_DIR = build/gen

include $(SDK_ROOT)/mk/game.mk

.PHONY: cart
cart: all mame-files
