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
           ../src/net/tls_transport.c ../src/net/event_bus.c \
           ../src/auth/password.c ../src/auth/auth_repository.c ../src/auth/session.c \
           ../src/auth/permissions.c ../src/auth/auth_service.c ../src/auth/auth_handler.c \
           ../src/questions/catalog_handler.c ../src/questions/question_repository.c \
           ../src/questions/exam_selection.c ../src/questions/exam_plan.c
HEADERS := $(wildcard ../include/*.h ../src/protocol/*.h ../src/net/*.h ../src/auth/*.h ../src/questions/*.h)
TARGET := ../build/interfaces-test
PROTOCOL_TARGET := ../build/protocol-test
AUTH_TARGET := ../build/auth-test

EXAM_PLAN_TARGET := ../build/exam-plan-test

.PHONY: test test-auth test-exam-plan sanitize
test: $(TARGET) $(PROTOCOL_TARGET) $(AUTH_TARGET) $(EXAM_PLAN_TARGET)
	./$(TARGET)
	./$(PROTOCOL_TARGET)
	./$(AUTH_TARGET)
	./$(EXAM_PLAN_TARGET)

test-exam-plan: $(EXAM_PLAN_TARGET)
	./$(EXAM_PLAN_TARGET)

$(EXAM_PLAN_TARGET): exam_plan_test.c $(COMMON_SOURCES) $(HEADERS) ../sql/schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) exam_plan_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

test-auth: $(AUTH_TARGET)
	./$(AUTH_TARGET)

$(AUTH_TARGET): auth_test.c $(COMMON_SOURCES) $(HEADERS) ../sql/schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) auth_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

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
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer auth_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(AUTH_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(AUTH_TARGET)-asan
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer exam_plan_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(EXAM_PLAN_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(EXAM_PLAN_TARGET)-asan
