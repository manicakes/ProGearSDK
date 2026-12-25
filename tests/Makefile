# Host unit tests for ProGearSDK

all: test

HOST_CC ?= cc
HOST_CFLAGS = -Wall -Wextra -Werror -Wno-int-to-pointer-cast -std=c11 -I../core/include -I../hal/include -I../progear/include
BUILD_DIR = build

HEADERS := $(wildcard ../core/include/*.h ../hal/include/*.h ../progear/include/*.h ../progear/src/*.h)
SOURCES = $(wildcard *.c)
$(patsubst %.c,$(BUILD_DIR)/%,$(SOURCES)): $(HEADERS)

.PHONY: all test clean format format-check


$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/test_hal: test_hal.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) $< -o $@

$(BUILD_DIR)/test_math: test_math.c ../core/src/ng_arena.c ../core/src/ng_math.c ../progear/src/physics.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -D__CPPCHECK__ test_math.c ../core/src/ng_arena.c ../core/src/ng_math.c ../progear/src/physics.c -lm -o $@

$(BUILD_DIR)/test_terrain: test_terrain.c ../core/src/ng_arena.c ../core/src/ng_math.c ../progear/src/tilemap.c ../progear/src/physics.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -D__CPPCHECK__ test_terrain.c ../core/src/ng_arena.c ../core/src/ng_math.c ../progear/src/tilemap.c ../progear/src/physics.c -o $@

$(BUILD_DIR)/test_phase3: test_phase3.c ../core/src/ng_rand.c ../hal/src/ng_input.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -D__CPPCHECK__ test_phase3.c ../core/src/ng_rand.c ../hal/src/ng_input.c -o $@

$(BUILD_DIR)/test_phase4: test_phase4.c ../core/src/ng_math.c ../hal/src/ng_copper.c ../progear/src/dynlight.c ../progear/src/rig.c ../progear/src/scaler3d.c ../progear/src/flipbook.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -D__CPPCHECK__ test_phase4.c ../core/src/ng_math.c ../hal/src/ng_copper.c ../progear/src/dynlight.c ../progear/src/rig.c ../progear/src/scaler3d.c ../progear/src/flipbook.c -o $@

$(BUILD_DIR)/test_slots: test_slots.c ../progear/src/graphic_slots.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -I../progear/src test_slots.c ../progear/src/graphic_slots.c -o $@

$(BUILD_DIR)/test_lit: test_lit.c ../progear/src/lit.c ../progear/src/dynlight.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -Wno-pointer-to-int-cast -D__CPPCHECK__ test_lit.c ../progear/src/lit.c ../progear/src/dynlight.c -o $@

test: $(BUILD_DIR)/test_hal $(BUILD_DIR)/test_math $(BUILD_DIR)/test_terrain $(BUILD_DIR)/test_phase3 $(BUILD_DIR)/test_phase4 $(BUILD_DIR)/test_slots $(BUILD_DIR)/test_lit
	@echo "=== Running Host Unit Tests ==="
	@./$(BUILD_DIR)/test_hal
	@./$(BUILD_DIR)/test_math
	@./$(BUILD_DIR)/test_terrain
	@./$(BUILD_DIR)/test_phase3
	@./$(BUILD_DIR)/test_phase4
	@./$(BUILD_DIR)/test_slots
	@./$(BUILD_DIR)/test_lit
	@python3 -m unittest discover -s . -p "test_*.py" -v

clean:
	rm -rf $(BUILD_DIR)

format:
	@clang-format -i $(SOURCES)
	@echo "Host tests: formatted"

format-check:
	@clang-format --dry-run --Werror $(SOURCES)
	@echo "Host tests: formatting OK"
