# NeoGeo HAL include for programs that use the hardware layer without ProGear
#
#   HAL_PATH = ../../hal
#   include $(HAL_PATH)/hal.mk        # toolchain, flags and library paths
#   ...game settings...
#   include $(SDK_ROOT)/mk/game.mk    # rules that build and run the cartridge
#
# See mk/game.mk for the settings. A program that prefers its own rules can stop
# after the first include and use the HAL_* variables.

ifndef HAL_PATH
$(error HAL_PATH must be defined before including hal.mk)
endif

SDK_ROOT = $(HAL_PATH)/..
CORE_PATH = $(SDK_ROOT)/core

include $(HAL_PATH)/../mk/toolchain.mk
include $(HAL_PATH)/../mk/paths.mk

HAL_CFLAGS = $(NG_CFLAGS) -I$(CORE_INCLUDE) -I$(HAL_INCLUDE)
HAL_ASFLAGS = $(NG_ASFLAGS)
HAL_LDFLAGS = $(NG_LDFLAGS)

# Used by mk/game.mk
GAME_BASE_CFLAGS = $(HAL_CFLAGS)
GAME_LIBS = $(HAL_LIB) $(CORE_LIB)
GAME_LIB_TARGET = hal

.PHONY: core hal
core:
	@$(MAKE) --no-print-directory -C $(CORE_PATH) all
hal: core
	@$(MAKE) --no-print-directory -C $(HAL_PATH) all
