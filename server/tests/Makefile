# Kiểm tra API T01, vòng đời T02 và codec T03.
CC = gcc
PACKAGES := sqlite3 jansson openssl libsodium
CPPFLAGS += -I../include $(shell pkg-config --cflags $(PACKAGES))
CFLAGS := -std=c11 -Wall -Wextra -Werror -pedantic -g
LDLIBS += $(shell pkg-config --libs $(PACKAGES))
COMMON_SOURCES := ../src/common/errors.c ../src/common/models.c \
           ../src/protocol/message_types.c ../src/protocol/validation.c \
           ../src/protocol/codec.c ../src/protocol/message.c \
           ../src/database/database.c ../src/config.c \
           ../src/common/clock.c ../src/logger/logger.c ../src/app.c ../src/router.c \
           ../src/protocol/system_handler.c ../src/net/server.c ../src/net/connection.c \
           ../src/net/tls_transport.c ../src/net/event_bus.c
HEADERS := $(wildcard ../include/*.h ../src/protocol/*.h ../src/net/*.h)
TARGET := ../build/interfaces-test
PROTOCOL_TARGET := ../build/protocol-test

.PHONY: test sanitize
test: $(TARGET) $(PROTOCOL_TARGET)
	./$(TARGET)
	./$(PROTOCOL_TARGET)

$(TARGET): interfaces_test.c $(COMMON_SOURCES) $(HEADERS)
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) interfaces_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

$(PROTOCOL_TARGET): protocol_test.c $(COMMON_SOURCES) $(HEADERS)
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) protocol_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

sanitize:
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer interfaces_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(TARGET)-asan
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer protocol_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(PROTOCOL_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(PROTOCOL_TARGET)-asan
