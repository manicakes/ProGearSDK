# Core and HAL file locations, shared by hal.mk and progear.mk

CORE_INCLUDE = $(CORE_PATH)/include
CORE_LIB = $(CORE_PATH)/build/libneogeo_core.a

HAL_INCLUDE = $(HAL_PATH)/include
HAL_LIB = $(HAL_PATH)/build/libneogeo.a
HAL_CRT0 = $(HAL_PATH)/build/crt0.o
HAL_LINKER_SCRIPT = $(HAL_PATH)/rom/link.ld
HAL_SFIX = $(HAL_PATH)/rom/sfix.bin
HAL_Z80_DRIVER = $(HAL_PATH)/z80/driver.s

# A directory with a neogeo.zip that needs no official file. `sdk-bios` builds it
HAL_BIOS = $(HAL_PATH)/build/bios

.PHONY: sdk-bios
sdk-bios:
	+@$(MAKE) --no-print-directory -C $(HAL_PATH) bios

# P-ROM banks share one address window, so their sections overlap on purpose.
# link.ld checks each bank's size itself.
NG_LDFLAGS = -T$(HAL_LINKER_SCRIPT) -nostdlib -Wl,--gc-sections \
             -Wl,--no-check-sections -Wl,--build-id=none

# Debug builds get the crash screen (ng_crash.c)
ifeq ($(NG_DEBUG),1)
NG_LDFLAGS += -Wl,-u,ng_crash_2
endif
