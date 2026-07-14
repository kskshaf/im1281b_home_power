CC ?= cc
PKG_CONFIG ?= pkg-config

PROGRAM := im1281b_home
BUILD_DIR := build

SOURCES := im1281b_home_power.c config.c protocol.c monitor.c notifier.c file_output.c data.c exit.c log.c
RELEASE_OBJECTS := $(SOURCES:%.c=$(BUILD_DIR)/release/%.o)
DEBUG_OBJECTS := $(SOURCES:%.c=$(BUILD_DIR)/debug/%.o)
STATIC_OBJECTS := $(SOURCES:%.c=$(BUILD_DIR)/static/%.o)

RELEASE_BINARY := $(BUILD_DIR)/$(PROGRAM)
DEBUG_BINARY := $(BUILD_DIR)/$(PROGRAM)-debug
STATIC_BINARY := $(BUILD_DIR)/$(PROGRAM)-static
RECOVERY_TEST_BINARY := $(BUILD_DIR)/tests/im1281b_home-recovery
RECOVERY_TEST_DIR := /tmp/im1281b-recovery-test
FUZZ_PROTOCOL_BINARY := $(BUILD_DIR)/tests/fuzz_protocol
FUZZ_CASES ?= 100000

WARNINGS := -Wall -Wextra -Wpedantic
COMMON_CFLAGS := -std=gnu11 $(WARNINGS) -pthread
RELEASE_CFLAGS := -O3 -DNDEBUG
DEBUG_CFLAGS := -O0 -g3
SANITIZER_FLAGS := -O1 -g3 -fsanitize=address,undefined -fno-omit-frame-pointer
SANITIZER_LIBS := -lm -pthread -fsanitize=address,undefined
SANITIZER_OPTIONS ?= detect_leaks=1

SERIALPORT_CFLAGS := $(shell $(PKG_CONFIG) --cflags libserialport 2>/dev/null)
SERIALPORT_LIBS := $(shell $(PKG_CONFIG) --libs libserialport 2>/dev/null)
SERIALPORT_STATIC_LIBS := $(shell $(PKG_CONFIG) --static --libs libserialport 2>/dev/null)
SERIALPORT_LIBDIR := $(shell $(PKG_CONFIG) --variable=libdir libserialport 2>/dev/null)
COMMON_LIBS := -lm -pthread

# Configuration tests and future T02/T03 tests are linked independently from
# the daemon. Pure protocol/state-machine tests never link libserialport.
TEST_SOURCES := $(wildcard tests/test_config.c tests/test_protocol.c tests/test_monitor.c tests/test_notifier.c tests/test_file_output.c tests/test_exit.c)
TEST_BINARIES := $(patsubst tests/%.c,$(BUILD_DIR)/tests/%,$(TEST_SOURCES))

.DEFAULT_GOAL := build

.PHONY: all build release debug static test fuzz sanitize clean check-deps check-static

all: build

build release: $(RELEASE_BINARY)

debug: $(DEBUG_BINARY)

static: check-static
	@$(MAKE) --no-print-directory $(STATIC_BINARY)

check-deps:
	@command -v "$(PKG_CONFIG)" >/dev/null 2>&1 || { \
		echo "error: pkg-config is required to locate libserialport" >&2; \
		exit 1; \
	}
	@$(PKG_CONFIG) --exists libserialport || { \
		echo "error: libserialport was not found by pkg-config; install its development package" >&2; \
		exit 1; \
	}

check-static: check-deps
	@test -n "$(SERIALPORT_LIBDIR)" && test -f "$(SERIALPORT_LIBDIR)/libserialport.a" || { \
		echo "error: static libserialport archive not found; install libserialport.a or use the default dynamic build ('make')" >&2; \
		exit 1; \
	}
	@test -n "$(SERIALPORT_STATIC_LIBS)" || { \
		echo "error: pkg-config did not provide static link flags for libserialport" >&2; \
		exit 1; \
	}

$(RELEASE_BINARY): $(RELEASE_OBJECTS)
	$(CC) $(COMMON_CFLAGS) $(RELEASE_CFLAGS) $(RELEASE_OBJECTS) -o $@ $(SERIALPORT_LIBS) $(COMMON_LIBS)

$(DEBUG_BINARY): $(DEBUG_OBJECTS)
	$(CC) $(COMMON_CFLAGS) $(DEBUG_CFLAGS) $(DEBUG_OBJECTS) -o $@ $(SERIALPORT_LIBS) $(COMMON_LIBS)

$(STATIC_BINARY): $(STATIC_OBJECTS)
	$(CC) -static $(COMMON_CFLAGS) $(RELEASE_CFLAGS) $(STATIC_OBJECTS) -o $@ $(SERIALPORT_STATIC_LIBS) $(COMMON_LIBS)

$(BUILD_DIR)/release/%.o: %.c | check-deps
	@mkdir -p $(@D)
	$(CC) $(SERIALPORT_CFLAGS) $(COMMON_CFLAGS) $(RELEASE_CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/debug/%.o: %.c | check-deps
	@mkdir -p $(@D)
	$(CC) $(SERIALPORT_CFLAGS) $(COMMON_CFLAGS) $(DEBUG_CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/static/%.o: %.c | check-deps
	@mkdir -p $(@D)
	$(CC) $(SERIALPORT_CFLAGS) $(COMMON_CFLAGS) $(RELEASE_CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/tests/test_protocol: tests/test_protocol.c protocol.c
	@mkdir -p $(@D)
	$(CC) -I. -std=gnu11 $(WARNINGS) $(DEBUG_CFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/tests/test_monitor: tests/test_monitor.c monitor.c
	@mkdir -p $(@D)
	$(CC) -I. -std=gnu11 $(WARNINGS) $(DEBUG_CFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/tests/test_config: tests/test_config.c config.c
	@mkdir -p $(@D)
	$(CC) -I. -std=gnu11 $(WARNINGS) $(DEBUG_CFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/tests/test_notifier: tests/test_notifier.c notifier.c
	@mkdir -p $(@D)
	$(CC) -I. -std=gnu11 $(WARNINGS) $(DEBUG_CFLAGS) $^ -o $@ -pthread

$(BUILD_DIR)/tests/test_file_output: tests/test_file_output.c file_output.c monitor.c
	@mkdir -p $(@D)
	$(CC) -I. -std=gnu11 $(WARNINGS) $(DEBUG_CFLAGS) $^ -o $@ -pthread -lm

$(BUILD_DIR)/tests/test_exit: tests/test_exit.c exit.c log.c
	@mkdir -p $(@D)
	$(CC) -I. $(SERIALPORT_CFLAGS) -std=gnu11 $(WARNINGS) $(DEBUG_CFLAGS) $^ -o $@

$(RECOVERY_TEST_BINARY): $(SOURCES) tests/fake_serialport.c | check-deps
	@mkdir -p $(@D)
	$(CC) -I. $(SERIALPORT_CFLAGS) $(COMMON_CFLAGS) $(DEBUG_CFLAGS) \
		-DIM1281B_DATA_PATH=\"$(RECOVERY_TEST_DIR)/data\" \
		-DIM1281B_ALARM_DATA_PATH=\"$(RECOVERY_TEST_DIR)/alarm_data\" \
		$^ -o $@ $(COMMON_LIBS)

$(FUZZ_PROTOCOL_BINARY): tests/fuzz_protocol.c protocol.c
	@mkdir -p $(@D)
	$(CC) -I. -std=gnu11 $(WARNINGS) $(DEBUG_CFLAGS) $^ -o $@ -lm

test: $(TEST_BINARIES) $(RELEASE_BINARY) $(RECOVERY_TEST_BINARY)
ifeq ($(strip $(TEST_BINARIES)),)
	@echo "No protocol/state-machine tests are present yet; test entry point is ready."
else
	@set -e; for test_binary in $(TEST_BINARIES); do \
		echo "Running $$test_binary"; \
		"$$test_binary"; \
	done
endif
	@sh tests/test_cli.sh "$(RELEASE_BINARY)"
	@python3 tests/test_recovery.py "$(RECOVERY_TEST_BINARY)" "$(RECOVERY_TEST_DIR)"

fuzz: $(FUZZ_PROTOCOL_BINARY)
	@"$(FUZZ_PROTOCOL_BINARY)" "$(FUZZ_CASES)"

sanitize:
	@$(MAKE) --no-print-directory clean
	@ASAN_OPTIONS='$(SANITIZER_OPTIONS)' $(MAKE) --no-print-directory test \
		DEBUG_CFLAGS='$(SANITIZER_FLAGS)' COMMON_LIBS='$(SANITIZER_LIBS)'
	@ASAN_OPTIONS='$(SANITIZER_OPTIONS)' $(MAKE) --no-print-directory fuzz \
		DEBUG_CFLAGS='$(SANITIZER_FLAGS)'

clean:
	rm -rf "$(BUILD_DIR)"

-include $(RELEASE_OBJECTS:.o=.d)
-include $(DEBUG_OBJECTS:.o=.d)
-include $(STATIC_OBJECTS:.o=.d)
