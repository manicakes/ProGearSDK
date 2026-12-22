# ProGearSDK library rules
#
# Shared by core/Makefile, hal/Makefile and progear/Makefile. Before including,
# define:
#   LIBRARY    Output archive, for example build/libneogeo.a
#   LIB_NAME   Name used in messages
#   C_SOURCES  C files under src/
#   INCLUDES   -I flags
#   EXTRA_TARGETS  More files to build with the library (optional)

BUILD_DIR = build
SRC_DIR = src
INC_DIR = include

CFLAGS = $(NG_CFLAGS) $(INCLUDES)

H_SOURCES = $(wildcard $(INC_DIR)/*.h)
FORMAT_SOURCES = $(C_SOURCES) $(H_SOURCES) $(wildcard $(SRC_DIR)/*.h)
OBJECTS = $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(C_SOURCES))

.PHONY: lib clean format format-check lint check FORCE

lib: $(LIBRARY) $(EXTRA_TARGETS)
	@:

$(OBJECTS) $(EXTRA_TARGETS): | check-toolchain

$(BUILD_DIR):
	@mkdir -p $@

# Rebuild everything when the compiler or its flags change
$(BUILD_DIR)/flags: FORCE | $(BUILD_DIR)
	@echo '$(CC) $(CFLAGS)' | cmp -s - $@ || echo '$(CC) $(CFLAGS)' > $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c $(BUILD_DIR)/flags
	$(call say,CC,$<)
	$(Q)$(CC) $(CFLAGS) $(NG_DEPFLAGS) -c $< -o $@

$(LIBRARY): $(OBJECTS)
	$(call say,AR,$@)
	@rm -f $@
	$(Q)$(AR) rcs $@ $(OBJECTS)

-include $(OBJECTS:.o=.d)

clean:
	rm -rf $(BUILD_DIR)

# === Code quality ===

format:
	@clang-format -i $(FORMAT_SOURCES)
	@echo "$(LIB_NAME): formatted"

format-check:
	@clang-format --dry-run --Werror $(FORMAT_SOURCES)
	@echo "$(LIB_NAME): formatting OK"

lint:
	@$(CPPCHECK) $(INCLUDES) $(C_SOURCES)
	@echo "$(LIB_NAME): static analysis OK"

check: format-check lint
