# ProGearSDK Library Makefile
#
# Builds the SDK as a static library and provides code quality targets.
# Note: Requires libneogeo_core.a (Core) and libneogeo.a (HAL) to be built first.
#
# Targets:
#   all          - Build libprogearsdk.a
#   clean        - Remove build artifacts
#   docs         - Generate API documentation with Doxygen
#   format       - Auto-format all SDK source files
#   format-check - Check formatting (fails if changes needed)
#   lint         - Run static analysis with cppcheck
#   check        - Run all checks (format-check + lint)

# === Toolchain ===
# Can be overridden via environment or config.mk
PREFIX ?= m68k-elf-
CC = $(PREFIX)gcc
AR = $(PREFIX)ar

# === Paths ===
BUILD_DIR = build
SRC_DIR = src
INC_DIR = include
CORE_INC_DIR = ../core/include
HAL_INC_DIR = ../hal/include

# === Output ===
LIBRARY = $(BUILD_DIR)/libprogearsdk.a

# === Compiler Flags ===
CFLAGS = -m68000 -O2 -fomit-frame-pointer -ffreestanding -ffunction-sections -fdata-sections
CFLAGS += -Wall -Wextra -Wshadow -Wdouble-promotion -Wformat=2 -Wundef
CFLAGS += -fno-common -Wconversion -Wno-sign-conversion
CFLAGS += -I$(INC_DIR) -I$(CORE_INC_DIR) -I$(HAL_INC_DIR)

# === Source Files ===
# SDK-level sources only (HAL is in separate library)
C_SOURCES = $(SRC_DIR)/lighting.c \
            $(SRC_DIR)/scene.c \
            $(SRC_DIR)/graphic.c \
            $(SRC_DIR)/actor.c \
            $(SRC_DIR)/parallax.c \
            $(SRC_DIR)/physics.c \
            $(SRC_DIR)/camera.c \
            $(SRC_DIR)/spring.c \
            $(SRC_DIR)/ui.c \
            $(SRC_DIR)/engine.c \
            $(SRC_DIR)/tilemap.c \
            $(SRC_DIR)/screen.c \
            $(SRC_DIR)/hitbox.c \
            $(SRC_DIR)/debug.c \
            $(SRC_DIR)/pool.c \
            $(SRC_DIR)/dynlight.c \
            $(SRC_DIR)/rig.c \
            $(SRC_DIR)/scaler3d.c \
            $(SRC_DIR)/flipbook.c

H_SOURCES = $(wildcard $(INC_DIR)/*.h)

# Object files
C_OBJECTS = $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(C_SOURCES))
OBJECTS = $(C_OBJECTS)

# === Build Rules ===
.PHONY: all clean docs format format-check lint check

all: $(LIBRARY)
	@echo "SDK build complete: $(LIBRARY)"

# Create build directory
$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

# Build static library
$(LIBRARY): $(OBJECTS)
	$(AR) rcs $@ $(OBJECTS)

# Compile C files
$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Header dependencies (simplified - rebuild all if any header changes)
$(C_OBJECTS): $(H_SOURCES)

clean:
	rm -rf $(BUILD_DIR)

# === Documentation ===

# Generate API documentation (use root-level Makefile)
docs:
	@echo "Run 'make docs' from the project root to generate documentation."
	@echo "Documentation covers both HAL and SDK."

# === Code Quality Targets ===

# Auto-format all source files
format:
	@echo "Formatting SDK source files..."
	@clang-format -i $(C_SOURCES) $(H_SOURCES)
	@echo "Done."

# Check formatting without modifying (fails if formatting needed)
format-check:
	@echo "Checking SDK code formatting..."
	@clang-format --dry-run --Werror $(C_SOURCES) $(H_SOURCES)
	@echo "Formatting OK."

# Static analysis with cppcheck
# Note: __CPPCHECK__ is defined to enable compatible fallbacks for GCC-specific
# syntax (inline assembly, register variables) that cppcheck cannot parse.
lint:
	@echo "Running static analysis on SDK..."
	@cppcheck --enable=warning,performance,portability \
		--suppress=missingIncludeSystem \
		--suppress=unusedFunction \
		--error-exitcode=1 \
		--inline-suppr \
		-D__CPPCHECK__ \
		-I$(INC_DIR) -I$(CORE_INC_DIR) -I$(HAL_INC_DIR) \
		$(C_SOURCES)
	@echo "Static analysis OK."

# Run all checks
check: format-check lint
	@echo "All SDK checks passed."
