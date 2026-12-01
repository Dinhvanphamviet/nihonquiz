# Kiểm tra API T01; chưa liên kết phần triển khai handler nghiệp vụ/socket.
CC = gcc
PACKAGES := sqlite3 jansson libsodium
CPPFLAGS += -I../include $(shell pkg-config --cflags $(PACKAGES))
CFLAGS := -std=c11 -Wall -Wextra -Werror -pedantic -g
LDLIBS += $(shell pkg-config --libs $(PACKAGES))
SOURCES := interfaces_test.c ../src/common/errors.c ../src/common/models.c \
           ../src/protocol/message_types.c ../src/protocol/validation.c \
           ../src/database/database.c
HEADERS := $(wildcard ../include/*.h)
TARGET := ../build/interfaces-test

.PHONY: test sanitize
test: $(TARGET)
	./$(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOURCES) $(LDLIBS) -o $@

sanitize:
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer $(SOURCES) $(LDLIBS) -o $(TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(TARGET)-asan
