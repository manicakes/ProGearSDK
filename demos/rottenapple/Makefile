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
SONG_YAML = assets/avenue.yaml assets/landlord.yaml assets/buckets.yaml assets/downtown.yaml

PERF ?= 0
GAME_CFLAGS += -DPERF=$(PERF)

# Where it begins: street, or platform or ride, places of the next level that Lou can already
# visit. There the start button takes him from one to the other.
START ?= street
PLACE_street = PLACE_STREET
PLACE_platform = PLACE_PLATFORM
PLACE_ride = PLACE_RIDE
ifndef PLACE_$(START)
$(error START is street, platform or ride)
endif
GAME_CFLAGS += -DSTART=$(PLACE_$(START))

SDK_PATH = ../../progear
include $(SDK_PATH)/progear.mk
include $(SDK_ROOT)/mk/game.mk
