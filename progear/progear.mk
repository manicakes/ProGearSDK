# ProGearSDK Shared Makefile Include
#
# Include this file in your game's Makefile to use the SDK.
# Before including, define SDK_PATH to point to the progear directory.
#
# Example:
#   SDK_PATH = ../../progear
#   include $(SDK_PATH)/progear.mk

# Verify SDK_PATH is set
ifndef SDK_PATH
$(error SDK_PATH must be defined before including progear.mk)
endif

# === Toolchain ===
PREFIX ?= m68k-elf-
CC = $(PREFIX)gcc
AS = $(PREFIX)as
LD = $(PREFIX)ld
AR = $(PREFIX)ar
OBJCOPY = $(PREFIX)objcopy

# Z80 assembler (sdasz80 from SDCC)
Z80ASM = sdasz80

# === Core Paths ===
CORE_PATH = $(SDK_PATH)/../core
CORE_INCLUDE = $(CORE_PATH)/include
CORE_LIB = $(CORE_PATH)/build/libneogeo_core.a

# === HAL Paths ===
HAL_PATH = $(SDK_PATH)/../hal
HAL_INCLUDE = $(HAL_PATH)/include
HAL_LIB = $(HAL_PATH)/build/libneogeo.a
HAL_CRT0 = $(HAL_PATH)/build/crt0.o
HAL_LINKER_SCRIPT = $(HAL_PATH)/rom/link.ld
HAL_SFIX = $(HAL_PATH)/rom/sfix.bin
HAL_Z80_DRIVER = $(HAL_PATH)/z80/driver.s

# === SDK Paths ===
SDK_INCLUDE = $(SDK_PATH)/include
SDK_LIB = $(SDK_PATH)/build/libprogearsdk.a

# === Aliases for backward compatibility ===
SDK_CRT0 = $(HAL_CRT0)
SDK_LINKER_SCRIPT = $(HAL_LINKER_SCRIPT)
SDK_SFIX = $(HAL_SFIX)
SDK_Z80_DRIVER = $(HAL_Z80_DRIVER)

# === Common Compiler Flags ===
SDK_CFLAGS = -m68000 -O2 -fomit-frame-pointer -ffreestanding -ffunction-sections -fdata-sections
SDK_CFLAGS += -Wall -Wextra -Wshadow -Wdouble-promotion -Wformat=2 -Wundef
SDK_CFLAGS += -fno-common -Wconversion -Wno-sign-conversion
SDK_CFLAGS += -I$(SDK_INCLUDE) -I$(CORE_INCLUDE) -I$(HAL_INCLUDE)

SDK_ASFLAGS = -m68000

SDK_LDFLAGS = -T$(SDK_LINKER_SCRIPT) -nostdlib -Wl,--gc-sections

# === Libraries for linking (order matters: SDK first, then HAL, then Core) ===
SDK_LIBS = $(SDK_LIB) $(HAL_LIB) $(CORE_LIB)

# === Core Build Rule ===
.PHONY: core
core:
	@$(MAKE) -C $(CORE_PATH) all

# === HAL Build Rule ===
.PHONY: hal
hal: core
	@$(MAKE) -C $(HAL_PATH) all

# === ProGear Build Rule ===
# Call this target to ensure Core, HAL, and ProGear libraries are built
.PHONY: progear
progear: hal
	@$(MAKE) -C $(SDK_PATH) all
