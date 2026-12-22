# ProGearSDK toolchain and compiler flags
#
# The single definition of how 68000 code is compiled. Included by the library
# Makefiles (core, hal, progear) and by every game through hal.mk or progear.mk.
#
# Settings you can override on the command line or in the environment:
#   PREFIX    Toolchain prefix (default m68k-elf-)
#   NG_DEBUG  1 enables NG_ASSERT, NG_LOG and overflow reports (default 0)
#   NG_OPT    Optimization flags (default -O2)
#   V         1 prints full commands (default 0)

PREFIX ?= m68k-elf-
CC = $(PREFIX)gcc
AS = $(PREFIX)as
LD = $(PREFIX)ld
AR = $(PREFIX)ar
NM = $(PREFIX)nm
OBJCOPY = $(PREFIX)objcopy

# Z80 assembler and linker (from SDCC)
Z80ASM = sdasz80
Z80LD = sdld
Z80OBJCOPY = sdobjcopy

V ?= 0
ifeq ($(V),0)
Q = @
endif

# $(call say,CC,file) labels a quiet command
say = @echo "  $(1)$(if $(2),	$(2))"

NG_DEBUG ?= 0
NG_OPT ?= -O2

# GCC 14 to 16 can drop the offset of a store that copies from memory to memory
# (fold-mem-offsets pass), which may overwrite the caller's return address. Older
# compilers do not have the pass or the option.
NG_CFLAGS_FIXES := $(shell $(CC) -fno-fold-mem-offsets -E -x c /dev/null >/dev/null 2>&1 \
                     && echo -fno-fold-mem-offsets)

NG_CFLAGS = -m68000 $(NG_OPT) -fomit-frame-pointer -ffreestanding -ffunction-sections -fdata-sections
NG_CFLAGS += -Wall -Wextra -Wshadow -Wdouble-promotion -Wformat=2 -Wundef
NG_CFLAGS += -fno-common -Wconversion -Wno-sign-conversion
NG_CFLAGS += -DNG_DEBUG=$(NG_DEBUG) $(NG_CFLAGS_FIXES)

# Emit a .d file next to each object so that editing a header rebuilds its users
NG_DEPFLAGS = -MMD -MP

NG_ASFLAGS = -m68000

# Static analysis. __CPPCHECK__ selects the C fallbacks for GCC inline assembly,
# which cppcheck cannot parse. Fixed-point code relies on GCC's arithmetic right
# shift of negative values, so that warning is off.
CPPCHECK = cppcheck --quiet -j 4 --enable=warning,performance,portability \
           --suppress=missingInclude --suppress=missingIncludeSystem \
           --suppress=unusedFunction --suppress=shiftNegativeLHS \
           --error-exitcode=1 --inline-suppr -D__CPPCHECK__ -DNG_DEBUG=0

# A Linux-targeted GCC (m68k-linux-gnu-gcc) builds with STRICT_ALIGNMENT off, so
# it writes words and longs to odd addresses. That is an address error on a
# 68000, and no option turns it off. Refuse it rather than ship a crashing ROM.
.PHONY: check-toolchain
check-toolchain:
	@command -v $(CC) >/dev/null 2>&1 || { \
		echo "Error: $(CC) not found. Install m68k-elf-gcc or set PREFIX." >&2; exit 1; }
	@case "$$($(CC) -dumpmachine)" in *linux*) \
		echo "Error: $(CC) targets Linux and emits misaligned accesses that crash a 68000." >&2; \
		echo "       Use a bare-metal toolchain such as m68k-elf-gcc." >&2; exit 1;; esac
