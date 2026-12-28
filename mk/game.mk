# ProGearSDK cartridge rules
#
# Builds a complete cartridge from C sources and assets. Include it after
# progear.mk or hal.mk, once the settings below are defined.
#
# Settings:
#   GAME_NAME     Base name of the output files (required)
#   GAME_SOURCES  C files (default: every .c file under src/)
#   GAME_CFLAGS   Extra compiler flags
#   ASSETS_YAML   Asset definitions (default assets.yaml, may be absent)
#   EXTRA_ASSETS  More asset YAML files, processed with ASSETS_YAML
#   SONG_YAML     Sequenced songs for the Z80 driver, in the order of `songs` in
#                 the asset file (default: none)
#   BUILD_DIR     Output directory (default build)
#   NEO_NGH       The game's number, 4 digits. Save data in arcade cabinets and on
#                 memory cards belongs to this number, so give each game its own
#   NEO_NAME, NEO_MANU, NEO_YEAR   Title, publisher and year
#   MAME, MAME_FLAGS   How `make mame` runs. With TV=1 it hides what a TV cuts off, and the
#                      menu (Tab, Video Options) has a view with the safe area
#   NEOGEO_BIOS_PATH   Where your neogeo.zip is (default bios/ in the SDK). If there is
#                      none, `make mame` takes the system ROM of the SDK, hal/bios
#
# Targets: all, assets, neo, romzip, mame, mame-files, sdk-bios, format, format-check, lint, clean

GAME_NAME ?= $(error GAME_NAME must be defined before including game.mk)
GAME_SOURCES ?= $(sort $(shell find src -name '*.c'))
BUILD_DIR ?= build
GEN_DIR ?= $(BUILD_DIR)/gen
OBJ_DIR = $(BUILD_DIR)/obj

ASSETS_YAML ?= assets.yaml
EXTRA_ASSETS ?=
SONG_YAML ?=

NEO_NAME ?= $(GAME_NAME)
NEO_MANU ?= Homebrew
NEO_YEAR ?= 2024
NEO_NGH ?= 9999

MAME ?= mame
MAME_FLAGS ?= -nofilter -effect scanlines -window -resolution 640x448 -skip_gameinfo
NEOGEO_BIOS_PATH ?= $(SDK_ROOT)/bios

PYTHON ?= python3
TOOLS_PATH ?= $(SDK_ROOT)/tools
NEO_CART = $(PYTHON) $(TOOLS_PATH)/neo_cart.py

CFLAGS = $(GAME_BASE_CFLAGS) -I$(GEN_DIR) -Isrc $(GAME_CFLAGS)

# === Output files ===
ROM_BASE = $(BUILD_DIR)/$(GAME_NAME)
ELF_FILE = $(ROM_BASE).elf
P_ROM = $(ROM_BASE)-p1.bin
M_ROM = $(ROM_BASE)-m1.bin
S_ROM = $(ROM_BASE)-s1.bin
C1_ROM = $(ROM_BASE)-c1.bin
C2_ROM = $(ROM_BASE)-c2.bin
V1_ROM = $(ROM_BASE)-v1.bin
ROMS = $(P_ROM) $(M_ROM) $(S_ROM) $(C1_ROM) $(C2_ROM) $(V1_ROM)
ROM_ARGS = --p1 $(P_ROM) --s1 $(S_ROM) --m1 $(M_ROM) --v1 $(V1_ROM) --c1 $(C1_ROM) --c2 $(C2_ROM)

GAME_OBJECTS = $(patsubst %.c,$(OBJ_DIR)/%.o,$(GAME_SOURCES))

# === Assets ===
# The pipeline runs when there is anything to process: the game's YAML files,
# or the engine's own UI art (SDK_ASSETS, set by progear.mk).
ASSET_YAMLS = $(or $(strip $(wildcard $(ASSETS_YAML)) $(EXTRA_ASSETS)),$(SDK_ASSETS))
ifneq ($(strip $(ASSET_YAMLS)),)
HAS_ASSETS = 1
GEN_ASSETS_H = $(GEN_DIR)/progear_assets.h
GEN_ASSETS_C = $(GEN_DIR)/progear_assets.c
GEN_C1 = $(GEN_DIR)/sprites-c1.bin
GEN_C2 = $(GEN_DIR)/sprites-c2.bin
GEN_S1 = $(GEN_DIR)/fix-s1.bin
GEN_V1 = $(GEN_DIR)/audio-v1.bin
GEN_M1_TABLES = $(GEN_DIR)/audio-tables.bin
GAME_OBJECTS += $(OBJ_DIR)/progear_assets.o
endif

ifneq ($(strip $(SONG_YAML)),)
GEN_SONG = $(GEN_DIR)/song.bin
endif

.DEFAULT_GOAL := all
.PHONY: all assets neo romzip mame mame-files clean format format-check lint check FORCE

all: $(ROMS)
	@echo "Built $(GAME_NAME): $(ROM_BASE)-*.bin"

$(BUILD_DIR) $(GEN_DIR) $(OBJ_DIR):
	@mkdir -p $@

# Remade on every run, but only a library whose contents changed causes a relink
$(GAME_LIBS) $(HAL_CRT0): $(GAME_LIB_TARGET)
	@:

ifdef HAS_ASSETS
assets: $(GEN_ASSETS_H)

$(GEN_ASSETS_H): $(ASSET_YAMLS) $(shell find assets -type f 2>/dev/null) $(SDK_ASSETS) \
                 $(TOOLS_PATH)/progear_assets.py | $(GEN_DIR)
	$(call say,ASSETS,$(ASSET_YAMLS))
	$(Q)$(PYTHON) $(TOOLS_PATH)/progear_assets.py \
		$(addprefix --sdk-assets ,$(filter-out $(ASSET_YAMLS),$(SDK_ASSETS))) \
		$(addprefix --extra-assets ,$(filter-out $(firstword $(ASSET_YAMLS)),$(ASSET_YAMLS))) \
		$(firstword $(ASSET_YAMLS)) -o $(GEN_DIR) \
		--c1 sprites-c1.bin --c2 sprites-c2.bin --s1 fix-s1.bin --v1 audio-v1.bin --m1-tables audio-tables.bin

$(GEN_ASSETS_C) $(GEN_C1) $(GEN_C2) $(GEN_S1) $(GEN_V1) $(GEN_M1_TABLES): $(GEN_ASSETS_H) ;
endif

# The song compiler appends its sound-effect IDs to the generated header, so
# everything that includes the header waits for it.
ifdef GEN_SONG
$(GEN_SONG): $(SONG_YAML) $(GEN_ASSETS_H) $(TOOLS_PATH)/ngsong.py | $(GEN_DIR)
	$(call say,SONG,$<)
	$(Q)$(PYTHON) $(TOOLS_PATH)/ngsong.py $(SONG_YAML) -o $@ --sfx-header $(GEN_ASSETS_H)
endif

# === Compile and link ===
$(OBJ_DIR)/flags: FORCE | $(OBJ_DIR)
	@echo '$(CC) $(CFLAGS) $(NEO_NGH)' | cmp -s - $@ || echo '$(CC) $(CFLAGS) $(NEO_NGH)' > $@

$(OBJ_DIR)/%.o: %.c $(OBJ_DIR)/flags | $(GEN_ASSETS_H) $(GEN_SONG)
	@mkdir -p $(@D)
	$(call say,CC,$<)
	$(Q)$(CC) $(CFLAGS) $(NG_DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/progear_assets.o: $(GEN_ASSETS_C) $(OBJ_DIR)/flags | $(GEN_SONG)
	$(call say,CC,$<)
	$(Q)$(CC) $(CFLAGS) $(NG_DEPFLAGS) -c $< -o $@

$(GAME_OBJECTS): | check-toolchain

-include $(GAME_OBJECTS:.o=.d)

$(ELF_FILE): $(GAME_OBJECTS) $(GAME_LIBS) $(HAL_CRT0) $(HAL_LINKER_SCRIPT)
	$(call say,LD,$@)
	$(Q)$(CC) $(CFLAGS) $(NG_LDFLAGS) -Wl,--defsym=ng_game_ngh=0x$(NEO_NGH) $(HAL_CRT0) $(GAME_OBJECTS) $(GAME_LIBS) -lgcc -o $@

# === ROM images ===
$(P_ROM): $(ELF_FILE) $(TOOLS_PATH)/neo_cart.py
	$(call say,ROM,$@)
	$(Q)$(OBJCOPY) -O binary -S --gap-fill 0xFF $< $(ROM_BASE).p68
	$(Q)$(NEO_CART) prom $(ROM_BASE).p68 --title "$(NEO_NAME)" -o $@

$(M_ROM): $(HAL_Z80_DRIVER) $(GEN_M1_TABLES) $(GEN_SONG) $(TOOLS_PATH)/neo_cart.py | $(BUILD_DIR)
	$(call say,Z80,$<)
	$(Q)$(Z80ASM) -o $(BUILD_DIR)/driver.rel $<
	$(Q)$(Z80LD) -n -i $(BUILD_DIR)/driver.ihx -b _CODE=0x0000 -b _DATA=0xF800 $(BUILD_DIR)/driver.rel
	$(Q)$(NEO_CART) mrom $(BUILD_DIR)/driver.ihx -o $@ \
		$(addprefix --tables ,$(GEN_M1_TABLES)) $(addprefix --song ,$(GEN_SONG))

$(S_ROM): $(HAL_SFIX) $(GEN_S1) $(TOOLS_PATH)/neo_cart.py | $(BUILD_DIR)
	$(call say,ROM,$@)
	$(Q)$(NEO_CART) srom $< $(addprefix --tiles ,$(GEN_S1)) -o $@

$(C1_ROM): $(GEN_C1) $(TOOLS_PATH)/neo_cart.py | $(BUILD_DIR)
	$(call say,ROM,$@)
	$(Q)$(NEO_CART) crom $(GEN_C1) -o $@

$(C2_ROM): $(GEN_C2) $(TOOLS_PATH)/neo_cart.py | $(BUILD_DIR)
	$(call say,ROM,$@)
	$(Q)$(NEO_CART) crom $(GEN_C2) -o $@

$(V1_ROM): $(GEN_V1) $(TOOLS_PATH)/neo_cart.py | $(BUILD_DIR)
	$(call say,ROM,$@)
	$(Q)$(NEO_CART) vrom $(GEN_V1) -o $@

# === Packages ===

# Single-file image for NeoSD and compatible flash cartridges
neo: all $(ROM_BASE).neo
$(ROM_BASE).neo: $(ROMS) $(TOOLS_PATH)/neo_rom.py
	$(PYTHON) $(TOOLS_PATH)/neo_rom.py -o $@ $(ROM_ARGS) --name "$(NEO_NAME)" \
		--manufacturer "$(NEO_MANU)" --year $(NEO_YEAR) --ngh $(NEO_NGH) -v

# Zip with cartridge-style file names, for external converters
romzip: all $(ROM_BASE).zip
$(ROM_BASE).zip: $(ROMS) $(TOOLS_PATH)/neo_cart.py
	$(call say,ROM,$@)
	$(Q)$(NEO_CART) zip $(ROM_ARGS) --ngh $(NEO_NGH) -o $@

# The official system ROM, if it is there. Asked by the shell, because the path can have
# spaces, and without the ~ that some shells leave in it
OWN_BIOS = $(patsubst ~/%,$(HOME)/%,$(NEOGEO_BIOS_PATH))
HAS_OWN_BIOS = $(shell cd "$(OWN_BIOS)" 2>/dev/null && ls -d neogeo.zip neogeo.7z neogeo 2>/dev/null)

# MAME loads the game as a software-list cartridge, which has no size limits
# beyond the hardware's own. The two system ROMs leave different things in the
# backup RAM, so that of the SDK gets files of its own.
MAME_DIR = $(BUILD_DIR)/mame
mame-files: $(MAME_DIR)/hash/neogeo.xml
mame: all mame-files sdk-bios
	@$(if $(HAS_OWN_BIOS),:,echo "No neogeo.zip in $(OWN_BIOS): this runs with the system ROM of the SDK." \
		&& echo "MAME says that its ROMs are incorrect. Press any key there.")
	$(MAME) neogeo $(GAME_NAME) -hashpath $(MAME_DIR)/hash \
		-rompath "$(MAME_DIR)/roms;$(if $(HAS_OWN_BIOS),$(OWN_BIOS),$(HAL_BIOS))" \
		$(if $(HAS_OWN_BIOS),,-nvram_directory $(MAME_DIR)/nvram) \
		$(if $(filter 1,$(NG_DEBUG)),-autoboot_delay 0 -autoboot_script $(TOOLS_PATH)/log.lua) \
		$(if $(filter 1,$(TV)),-artpath $(SDK_ROOT)/mk/tv -view TV) \
		$(MAME_FLAGS)
$(MAME_DIR)/hash/neogeo.xml: $(ROMS) $(TOOLS_PATH)/neo_cart.py
	$(call say,MAME,$@)
	$(Q)$(NEO_CART) mame $(ROM_ARGS) --name $(GAME_NAME) --title "$(NEO_NAME)" \
		--year $(NEO_YEAR) --manufacturer "$(NEO_MANU)" -o $(MAME_DIR)

clean:
	rm -rf $(BUILD_DIR)

# === Code quality ===
GAME_FORMAT_SOURCES = $(shell find src -name '*.c' -o -name '*.h')

format:
	@clang-format -i $(GAME_FORMAT_SOURCES)
	@echo "$(GAME_NAME): formatted"

format-check:
	@clang-format --dry-run --Werror $(GAME_FORMAT_SOURCES)
	@echo "$(GAME_NAME): formatting OK"

lint:
	@$(CPPCHECK) $(filter -I%,$(CFLAGS)) $(GAME_SOURCES)
	@echo "$(GAME_NAME): static analysis OK"

check: format-check lint
