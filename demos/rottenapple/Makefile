# Rotten Apple, a beat em up in the New York of the eighties
#
# Run `make mame` to build and play. mk/game.mk lists every setting and target.
#
# PERF=1 has the engine work one frame ahead, so that a frame that takes too long does not
# show: 60 frames per second all the time, but what the player does appears one frame (17 ms)
# later.

GAME_NAME = rottenapple
NEO_NAME = Rotten Apple
NEO_NGH = 1986

EXTRA_ASSETS = assets/palettes.yaml
SONG_YAML = assets/avenue.yaml assets/landlord.yaml

PERF ?= 0
GAME_CFLAGS += -DPERF=$(PERF)

SDK_PATH = ../../progear
include $(SDK_PATH)/progear.mk
include $(SDK_ROOT)/mk/game.mk
