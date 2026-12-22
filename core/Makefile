# NeoGeo Core Foundation Library
#
# Types, math and memory utilities with no hardware dependencies.
# Targets: all, clean, format, format-check, lint, check

LIB_NAME = Core
LIBRARY = build/libneogeo_core.a
INCLUDES = -Iinclude

C_SOURCES = src/ng_math.c \
            src/ng_arena.c \
            src/ng_string.c \
            src/ng_rand.c

.PHONY: all
all: lib

include ../mk/toolchain.mk
include ../mk/lib.mk
