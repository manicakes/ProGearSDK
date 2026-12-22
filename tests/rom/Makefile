# ROM tests: cartridges that check the SDK on an emulated console
#
# Every src/test_*.c becomes its own cartridge and runs in headless MAME with a
# stub BIOS, so no copyrighted ROM is needed. The demos are then run as smoke
# tests: they must survive scripted input without a 68000 fault.
#
#   make             Run everything (use -j to run cartridges in parallel)
#   make test_NAME   Run one cartridge
#   make smoke       Run only the demos
#
# Needs mame in PATH, /usr/games or $MAME.

SDK_PATH = ../../progear
include $(SDK_PATH)/progear.mk

BUILD = build
BIOS = $(BUILD)/bios/neogeo.zip
TESTS = $(patsubst src/%.c,%,$(sort $(wildcard src/test_*.c)))
RUN = python3 run.py --bios $(BUILD)/bios

.DEFAULT_GOAL := all
.PHONY: all clean smoke format format-check $(TESTS) smoke-template smoke-hal smoke-tidebreaker smoke-rottenapple \
	smoke-showcase

all: $(TESTS) smoke
	@echo "All ROM tests passed."

# Each cartridge is a normal game build. The assets are built once and shared.
CART = $(MAKE) --no-print-directory -f cart.mk

$(BUILD)/gen/progear_assets.h: progear
	+@$(CART) assets GAME_NAME=assets

$(TESTS): check-toolchain progear $(BIOS) $(BUILD)/gen/progear_assets.h
	+@$(CART) cart GAME_NAME=$@ >$(BUILD)/$@.log 2>&1 || { cat $(BUILD)/$@.log; exit 1; }
	@$(RUN) --cart $(BUILD)/$@/mame $@

$(BIOS): bios/bios.s bios/mkbios.py
	@mkdir -p $(BUILD)/bios
	$(AS) -m68000 $< -o $(BUILD)/bios/bios.o
	$(OBJCOPY) -O binary -j .text $(BUILD)/bios/bios.o $(BUILD)/bios/bios.bin
	python3 bios/mkbios.py $(BUILD)/bios/bios.bin $@

# === Demos ===
DEMOS = ../../demos

smoke: smoke-template smoke-hal smoke-tidebreaker smoke-rottenapple smoke-showcase

smoke-template: progear $(BIOS)
	+@$(MAKE) --no-print-directory -C $(DEMOS)/template mame-files
	@$(RUN) --cart $(DEMOS)/template/build/mame --smoke 300 --press 60:R,120:J template

smoke-hal: progear $(BIOS)
	+@$(MAKE) --no-print-directory -C $(DEMOS)/hal-template mame-files
	@$(RUN) --cart $(DEMOS)/hal-template/build/mame --smoke 300 --press 60:A haltemplate

# Coin, start, skip the dialog, shoot and jump. Then the fight with the boss from the menu
TIDEBREAKER_KEYS = 60:N,100:S,150:S,190:A,200:B,230:R,260:A,280:C,300:B,310:B,400:S,425:J,440:J,455:J,475:A,600:A,620:A,640:B,650:A,700:C,760:A,780:B,790:A,900:D

smoke-tidebreaker: progear $(BIOS)
	+@$(MAKE) --no-print-directory -C $(DEMOS)/tidebreaker mame-files
	@$(RUN) --cart $(DEMOS)/tidebreaker/build/mame --smoke 1100 --press $(TIDEBREAKER_KEYS) tidebreaker

# Through the first fight: hits, a parry, rolls, jumps, a hold with a throw
ROTTENAPPLE_KEYS = 60:N,100:S,190:S,250:S,320:A,345:A,370:A,400:C,430:D,450:B,520:A,560:B,575:A,640:D,660:A,700:C,740:A,760:A,780:A,820:D,840:C,860:D,900:B
smoke-rottenapple: progear $(BIOS)
	+@$(MAKE) --no-print-directory -C $(DEMOS)/rottenapple mame-files
	@$(RUN) --cart $(DEMOS)/rottenapple/build/mame --smoke 1100 --press $(ROTTENAPPLE_KEYS) rottenapple

# One run per scene, so a crash names its scene and -j can spread them out
SCENES := $(shell sed -n 's/^\#define DEMO_ID_\([A-Z0-9_]*\).*/\1/p' $(DEMOS)/showcase/src/demo_ids.h)
SCENE_RUNS = $(addprefix scene-,$(SCENES))
.PHONY: showcase-cart $(SCENE_RUNS)

smoke-showcase: $(SCENE_RUNS)

showcase-cart: progear
	+@$(MAKE) --no-print-directory -C $(DEMOS)/showcase mame-files

$(SCENE_RUNS): scene-%: showcase-cart $(BIOS)
	@python3 showcase.py $* --bios $(BUILD)/bios --cart $(DEMOS)/showcase/build/mame

clean:
	rm -rf $(BUILD)

SOURCES = rt.c rt.h $(wildcard src/*.c)
format:
	@clang-format -i $(SOURCES)
format-check:
	@clang-format --dry-run --Werror $(SOURCES)
	@echo "ROM tests: formatting OK"
