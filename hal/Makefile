# NeoGeo HAL (Hardware Abstraction Layer)
#
# Builds libneogeo.a and the startup object crt0.o. Depends on Core headers.
# Targets: all, bios, clean, format, format-check, lint, check

LIB_NAME = HAL
LIBRARY = build/libneogeo.a
INCLUDES = -Iinclude -I../core/include

# crt0.o is linked directly by games so that the vector table comes first
CRT0 = build/crt0.o
EXTRA_TARGETS = $(CRT0)

C_SOURCES = src/ng_color.c \
            src/ng_palette.c \
            src/ng_sprite.c \
            src/ng_vramq.c \
            src/ng_fix.c \
            src/ng_input.c \
            src/ng_audio.c \
            src/ng_interrupt.c \
            src/ng_system.c \
            src/ng_arcade.c \
            src/ng_save.c \
            src/ng_sram.c \
            src/ng_memcard.c \
            src/ng_bios.c \
            src/ng_bank.c \
            src/ng_copper.c \
            src/ng_log.c \
            src/ng_crash.c

.PHONY: all
all: lib

include ../mk/toolchain.mk
include ../mk/lib.mk

$(CRT0): startup/crt0.s | $(BUILD_DIR)
	$(call say,AS,$<)
	$(Q)$(AS) $(NG_ASFLAGS) $< -o $@

# The system ROM of the SDK, for MAME
PYTHON ?= python3
BIOS = build/bios/neogeo.zip

.PHONY: bios
bios: $(BIOS)
	@:

$(BIOS): bios/bios.s bios/mkbios.py | check-toolchain
	@mkdir -p $(@D)
	$(call say,BIOS,$@)
	$(Q)$(AS) $(NG_ASFLAGS) $< -o $(@D)/bios.o
	$(Q)$(OBJCOPY) -O binary -j .text $(@D)/bios.o $(@D)/bios.bin
	$(Q)$(PYTHON) bios/mkbios.py $(@D)/bios.bin $@
