# Host unit tests for ProGearSDK

HOST_CC ?= cc
HOST_CFLAGS = -Wall -Wextra -Werror -Wno-int-to-pointer-cast -std=c11 -I../core/include -I../hal/include -I../progear/include
BUILD_DIR = build

.PHONY: all test clean

all: test

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/test_hal: test_hal.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) $< -o $@

$(BUILD_DIR)/test_math: test_math.c ../core/src/ng_math.c ../progear/src/physics.c | $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -D__CPPCHECK__ test_math.c ../core/src/ng_math.c ../progear/src/physics.c -lm -o $@

test: $(BUILD_DIR)/test_hal $(BUILD_DIR)/test_math
	@echo "=== Running Host Unit Tests ==="
	@./$(BUILD_DIR)/test_hal
	@./$(BUILD_DIR)/test_math
	@python3 -m unittest discover -s . -p "test_*.py" -v

clean:
	rm -rf $(BUILD_DIR)
