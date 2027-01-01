# ProGear game engine library
#
# Builds libprogearsdk.a. Depends on Core and HAL headers.
# Targets: all, clean, format, format-check, lint, check

LIB_NAME = ProGear
LIBRARY = build/libprogearsdk.a
INCLUDES = -Iinclude -I../core/include -I../hal/include

C_SOURCES = src/lighting.c \
            src/scene.c \
            src/graphic.c \
            src/graphic_tiles.c \
            src/graphic_lines.c \
            src/graphic_slots.c \
            src/sprite_batch.c \
            src/actor.c \
            src/parallax.c \
            src/physics.c \
            src/camera.c \
            src/spring.c \
            src/ui.c \
            src/engine.c \
            src/tilemap.c \
            src/screen.c \
            src/level.c \
            src/hitbox.c \
            src/debug.c \
            src/pool.c \
            src/raster.c \
            src/hud.c \
            src/transition.c \
            src/sprite_text.c \
            src/flapboard.c \
            src/dynlight.c \
            src/lit.c \
            src/rig.c \
            src/scaler3d.c \
            src/flipbook.c

.PHONY: all
all: lib

include ../mk/toolchain.mk
include ../mk/lib.mk
