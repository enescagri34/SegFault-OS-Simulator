CC = gcc
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -Isrc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g -pthread
LDLIBS = -pthread

TARGET = simulator
CORE_SRC = src/buffer.c src/sync.c src/producer.c src/consumer.c \
           src/worker.c src/common/utils.c
TEAM_SRC = src/config.c src/metrics.c src/monitor.c src/logger.c src/deadlock.c

# Takım modülleri henüz boşsa bağımsız demo derlenir.
# MODE=full tam bağlantı testini zorlamak için kullanılır.
MODE ?= $(shell for f in $(TEAM_SRC); do test -s "$$f" || { echo core; exit; }; done; echo full)
BUILD_DIR = build/$(MODE)
SRC = src/main.c $(CORE_SRC)
ifeq ($(MODE),full)
SRC += $(TEAM_SRC)
CPPFLAGS += -DSEGFAULT_INTEGRATED
else ifneq ($(MODE),core)
$(error MODE must be core or full)
endif
OBJ = $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SRC))
DEP = $(OBJ:.o=.d)
TEST_FLAGS = -D_POSIX_C_SOURCE=200809L -Isrc $(CFLAGS)

.PHONY: all run clean rebuild test full check-integration experiments $(TARGET)
all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDLIBS)

$(BUILD_DIR)/%.o: src/%.c
	mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

run: all
	./$(TARGET) $(ARGS)

full:
	$(MAKE) MODE=full all

# Takım arayüzlerine karşı tam sürümün sözdizimi kontrolü.
check-integration:
	$(CC) -D_POSIX_C_SOURCE=200809L -DSEGFAULT_INTEGRATED -Isrc $(CFLAGS) -fsyntax-only src/main.c $(CORE_SRC)

test:
	mkdir -p build
	$(CC) $(TEST_FLAGS) tests/test_buffer.c $(CORE_SRC) -o build/test_buffer $(LDLIBS)
	$(CC) $(TEST_FLAGS) tests/test_workers.c $(CORE_SRC) -o build/test_workers $(LDLIBS)
	timeout 15s ./build/test_buffer
	timeout 15s ./build/test_workers
	$(CC) $(TEST_FLAGS) -DSEGFAULT_INTEGRATED tests/test_core_hooks.c $(CORE_SRC) -o build/test_core_hooks $(LDLIBS)
	timeout 15s ./build/test_core_hooks
	$(CC) $(TEST_FLAGS) -DSEGFAULT_INTEGRATED tests/test_team.c $(CORE_SRC) $(TEAM_SRC) -o build/test_team $(LDLIBS)
	timeout 15s ./build/test_team

experiments:
	bash scripts/run_experiments.sh

clean:
	rm -rf build $(TARGET)

rebuild:
	$(MAKE) clean
	$(MAKE) all

-include $(DEP)
