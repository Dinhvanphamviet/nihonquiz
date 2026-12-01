CC = gcc
CPPFLAGS += -Iinclude
CFLAGS ?= -std=c11 -Wall -Wextra -g
PKG_CONFIG ?= pkg-config
PACKAGES := sqlite3 jansson openssl libsodium
PACKAGE_REQUIREMENTS := 'sqlite3 >= 3.38' 'jansson >= 2.14' 'openssl >= 3.0' 'libsodium >= 1.0.18'
CPPFLAGS += $(shell $(PKG_CONFIG) --cflags $(PACKAGES) 2>/dev/null)
LDLIBS += $(shell $(PKG_CONFIG) --libs $(PACKAGES) 2>/dev/null)

BUILD_DIR := build
TARGET := $(BUILD_DIR)/nihonquiz-server
SOURCES := src/main.c src/router.c src/database/database.c
OBJECTS := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SOURCES))
DEPS := $(OBJECTS:.o=.d)

.PHONY: all run clean check-deps

all: check-deps $(TARGET)

check-deps:
	@$(PKG_CONFIG) --print-errors --exists $(PACKAGE_REQUIREMENTS)

$(TARGET): $(OBJECTS) | check-deps
	$(CC) $(LDFLAGS) $(OBJECTS) $(LDLIBS) -o $@

$(BUILD_DIR)/%.o: src/%.c | check-deps
	mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

run: $(TARGET)
	./$(TARGET)

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
