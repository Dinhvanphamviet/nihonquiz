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
SOURCES := src/main.c src/app.c src/config.c src/router.c \
           src/logger/logger.c src/common/clock.c src/database/database.c \
           src/common/errors.c src/common/models.c \
           src/protocol/message_types.c src/protocol/validation.c \
           src/protocol/codec.c src/protocol/message.c src/protocol/system_handler.c \
           src/net/server.c src/net/connection.c src/net/tls_transport.c src/net/event_bus.c \
           src/auth/password.c src/auth/auth_repository.c src/auth/session.c \
           src/auth/permissions.c src/auth/auth_service.c src/auth/auth_handler.c \
           src/questions/catalog_handler.c src/questions/question_repository.c \
           src/questions/exam_selection.c src/questions/exam_plan.c \
           src/question_bank/questions/bank_repository.c src/question_bank/questions/bank_service.c \
           src/question_bank/bank_validation.c src/question_bank/bank_handler_common.c src/question_bank/questions/bank_handler.c src/question_bank/media/bank_media_handler.c \
           src/question_bank/questions/bank_entry_validation.c src/question_bank/questions/bank_entry_write.c \
           src/question_bank/media/bank_media_repository.c src/question_bank/media/bank_media_service.c src/question_bank/media/bank_upload.c \
           src/exam/exam_repository.c src/exam/exam_questions.c src/exam/exam_service.c \
           src/exam/exam_timer.c src/exam/exam_handler.c src/exam/exam_creation.c \
           src/exam/answer_reader_repository.c src/exam/answer_reader_service.c src/exam/answer_reader_handler.c \
           src/history/history_repository.c src/history/history_service.c src/history/history_handler.c \
           src/assets/asset_repository.c src/assets/asset_service.c src/assets/asset_handler.c \
           src/practice/practice_repository.c src/practice/practice_service.c src/practice/practice_handler.c \
           src/rooms/room_repository.c src/rooms/room_service.c src/rooms/room_handler.c
OBJECTS := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SOURCES))
DEPS := $(OBJECTS:.o=.d)

.PHONY: all run clean check-deps test test-auth test-exam-plan test-bank-catalog test-bank-questions test-exam-runtime test-network test-tls-load test-login-ping-levels test-room-load sanitize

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

test:
	$(MAKE) -C tests test

test-auth:
	$(MAKE) -C tests test-auth

test-exam-plan:
	$(MAKE) -C tests test-exam-plan

test-bank-catalog:
	$(MAKE) -C tests test-bank-catalog

test-bank-questions:
	$(MAKE) -C tests test-bank-questions

.PHONY: test-bank-status sanitize-bank-status
.PHONY: test-bank-media sanitize-bank-media
test-bank-media:
	$(MAKE) -C tests test-bank-media

sanitize-bank-media:
	$(MAKE) -C tests sanitize-bank-media

.PHONY: test-answer-reader sanitize-answer-reader
test-answer-reader:
	$(MAKE) -C tests test-answer-reader

.PHONY: test-history sanitize-history
test-history:
	$(MAKE) -C tests test-history

sanitize-history:
	$(MAKE) -C tests sanitize-history

sanitize-answer-reader:
	$(MAKE) -C tests sanitize-answer-reader

test-bank-status:
	$(MAKE) -C tests test-bank-status

sanitize-bank-status:
	$(MAKE) -C tests sanitize-bank-status

.PHONY: test-bank-write sanitize-bank-write
test-bank-write:
	$(MAKE) -C tests test-bank-write

sanitize-bank-write:
	$(MAKE) -C tests sanitize-bank-write

test-exam-runtime:
	$(MAKE) -C tests test-exam-runtime

test-network: $(TARGET)
	python3 -B tests/network_test.py --server $(TARGET)

.PHONY: test-stream-demo
test-stream-demo: $(TARGET)
	python3 -B tests/stream_demo_test.py --server $(TARGET)

.PHONY: test-history-network
test-history-network: $(TARGET)
	python3 -B tests/history_network_test.py --server $(TARGET)

test-tls-load: $(TARGET)
	python3 -B tests/tls_load_test.py --server $(TARGET)

test-login-ping-levels: $(TARGET)
	python3 -B tests/login_ping_levels_test.py --server $(TARGET)

test-room-load: $(TARGET)
	python3 -B tests/room_load_test.py --server $(TARGET)

sanitize:
	$(MAKE) -C tests sanitize

-include $(DEPS)

.PHONY: test-bank-admin-network
test-bank-admin-network: $(TARGET)
	python3 -B tests/bank_admin_network_test.py --server $(TARGET)

.PHONY: test-practice sanitize-practice test-practice-network
test-practice:
	$(MAKE) -C tests test-practice

sanitize-practice:
	$(MAKE) -C tests sanitize-practice

test-practice-network: $(TARGET)
	python3 -B tests/practice_network_test.py --server $(TARGET)

.PHONY: test-business-load test-server-acceptance
test-business-load: $(TARGET)
	python3 -B tests/business_load_test.py --server $(TARGET)

test-server-acceptance: $(TARGET)
	python3 -B tests/server_acceptance_test.py --server $(TARGET)


.PHONY: test-exam-e2e
test-exam-e2e: $(TARGET)
	python3 -B tests/exam_e2e_test.py --server $(TARGET)


# Toàn bộ unit/integration, SQL, TLS E2E, đo tải và ASan/UBSan phía server.
.PHONY: test-server-all
test-server-all:
	$(MAKE) all test
	cd sql && python3 -B -m unittest discover
	$(MAKE) test-bank-admin-network test-practice-network test-history-network test-network test-server-acceptance test-exam-e2e
	$(MAKE) test-tls-load test-login-ping-levels test-room-load test-business-load
	$(MAKE) sanitize sanitize-practice
