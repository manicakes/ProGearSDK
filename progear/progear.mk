# ProGear include for games built on the engine
#
#   SDK_PATH = ../../progear
#   include $(SDK_PATH)/progear.mk    # toolchain, flags and library paths
#   ...game settings...
#   include $(SDK_ROOT)/mk/game.mk    # rules that build and run the cartridge
#
# See mk/game.mk for the settings. A game that prefers its own rules can stop
# after the first include and use the SDK_* variables.

ifndef SDK_PATH
$(error SDK_PATH must be defined before including progear.mk)
endif

SDK_ROOT = $(SDK_PATH)/..
CORE_PATH = $(SDK_ROOT)/core
HAL_PATH = $(SDK_ROOT)/hal

include $(SDK_PATH)/../mk/toolchain.mk
include $(SDK_PATH)/../mk/paths.mk

SDK_INCLUDE = $(SDK_PATH)/include
SDK_LIB = $(SDK_PATH)/build/libprogearsdk.a

SDK_CFLAGS = $(NG_CFLAGS) -I$(SDK_INCLUDE) -I$(CORE_INCLUDE) -I$(HAL_INCLUDE)
SDK_ASFLAGS = $(NG_ASFLAGS)
SDK_LDFLAGS = $(NG_LDFLAGS)
SDK_CRT0 = $(HAL_CRT0)
SDK_LINKER_SCRIPT = $(HAL_LINKER_SCRIPT)
SDK_SFIX = $(HAL_SFIX)
SDK_Z80_DRIVER = $(HAL_Z80_DRIVER)
# Link order matters: ProGear, then HAL, then Core
SDK_LIBS = $(SDK_LIB) $(HAL_LIB) $(CORE_LIB)

# Used by mk/game.mk. The engine's own UI art always goes through the asset
# pipeline, so a ProGear game has generated assets even without an assets.yaml.
SDK_ASSETS = $(SDK_PATH)/assets/assets.yaml
GAME_BASE_CFLAGS = $(SDK_CFLAGS)
GAME_LIBS = $(SDK_LIBS)
GAME_LIB_TARGET = progear

.PHONY: core hal progear
core:
	@$(MAKE) --no-print-directory -C $(CORE_PATH) all
hal: core
	@$(MAKE) --no-print-directory -C $(HAL_PATH) all
progear: hal
	@$(MAKE) --no-print-directory -C $(SDK_PATH) all
