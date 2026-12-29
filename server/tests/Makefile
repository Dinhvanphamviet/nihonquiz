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
           ../src/questions/exam_selection.c ../src/questions/exam_plan.c \
           ../src/question_bank/questions/bank_repository.c ../src/question_bank/questions/bank_service.c \
           ../src/question_bank/bank_validation.c ../src/question_bank/bank_handler_common.c ../src/question_bank/questions/bank_handler.c ../src/question_bank/media/bank_media_handler.c \
           ../src/question_bank/questions/bank_entry_validation.c ../src/question_bank/questions/bank_entry_write.c \
           ../src/question_bank/media/bank_media_repository.c ../src/question_bank/media/bank_media_service.c ../src/question_bank/media/bank_upload.c \
           ../src/exam/exam_repository.c ../src/exam/exam_questions.c ../src/exam/exam_service.c \
           ../src/exam/exam_timer.c ../src/exam/exam_handler.c ../src/exam/exam_creation.c \
           ../src/exam/answer_reader_repository.c ../src/exam/answer_reader_service.c ../src/exam/answer_reader_handler.c \
           ../src/history/history_repository.c ../src/history/history_service.c ../src/history/history_handler.c \
           ../src/assets/asset_repository.c ../src/assets/asset_service.c ../src/assets/asset_handler.c \
           ../src/practice/practice_repository.c ../src/practice/practice_service.c ../src/practice/practice_handler.c \
           ../src/rooms/room_repository.c ../src/rooms/room_service.c ../src/rooms/room_handler.c
HEADERS := $(wildcard ../include/*.h ../src/protocol/*.h ../src/net/*.h ../src/auth/*.h ../src/questions/*.h ../src/question_bank/*.h ../src/question_bank/questions/*.h ../src/question_bank/media/*.h ../src/exam/*.h ../src/rooms/*.h ../src/history/*.h ../src/practice/*.h)
UPLOAD_LIFECYCLE_WRAPS := -Wl,--wrap=bank_upload_registry_create -Wl,--wrap=bank_upload_registry_destroy -Wl,--wrap=bank_upload_expire
TARGET := ../build/interfaces-test
PROTOCOL_TARGET := ../build/protocol-test
AUTH_TARGET := ../build/auth-test

EXAM_PLAN_TARGET := ../build/exam-plan-test
BANK_CATALOG_TARGET := ../build/bank-catalog-test
BANK_QUESTIONS_TARGET := ../build/bank-questions-test
BANK_WRITE_TARGET := ../build/bank-write-test
BANK_STATUS_TARGET := ../build/bank-status-test
BANK_MEDIA_TARGET := ../build/bank-media-test
BANK_MEDIA_WRAPS := -Wl,--wrap=pwrite64 -Wl,--wrap=pread64 -Wl,--wrap=fsync -Wl,--wrap=linkat -Wl,--wrap=unlinkat
EXAM_RUNTIME_TARGET := ../build/exam-runtime-test
ANSWER_READER_TARGET := ../build/answer-reader-test
PRACTICE_TARGET := ../build/practice-test
PRACTICE_WRAPS := -Wl,--wrap=repo_exam_plan_store_tx -Wl,--wrap=service_exam_start_tx -Wl,--wrap=service_exam_get_state_tx -Wl,--wrap=exam_started_response_fits -Wl,--wrap=database_commit
HISTORY_TARGET := ../build/history-test

# Dùng cùng DDL với init_db.py, không dựng view nhóm giả cho test C.
../build/test-schema.sql: ../sql/schema.sql ../sql/bank.sql
	mkdir -p ../build
	python3 -B -c "from pathlib import Path; print(Path('../sql/schema.sql').read_text().replace('-- @bank.sql',Path('../sql/bank.sql').read_text()))" > $@

.PHONY: test test-auth test-exam-plan test-bank-catalog test-bank-questions test-exam-runtime sanitize
test: $(TARGET) $(PROTOCOL_TARGET) $(AUTH_TARGET) $(EXAM_PLAN_TARGET) $(BANK_CATALOG_TARGET) $(BANK_QUESTIONS_TARGET) $(EXAM_RUNTIME_TARGET) $(BANK_WRITE_TARGET) $(BANK_STATUS_TARGET) $(BANK_MEDIA_TARGET) $(ANSWER_READER_TARGET) $(HISTORY_TARGET) $(PRACTICE_TARGET)
	./$(TARGET)
	./$(PROTOCOL_TARGET)
	./$(AUTH_TARGET)
	./$(EXAM_PLAN_TARGET)
	./$(BANK_CATALOG_TARGET)
	./$(BANK_QUESTIONS_TARGET)
	./$(EXAM_RUNTIME_TARGET)
	./$(BANK_WRITE_TARGET)
	./$(BANK_STATUS_TARGET)
	./$(BANK_MEDIA_TARGET)
	./$(ANSWER_READER_TARGET)
	./$(HISTORY_TARGET)
	./$(PRACTICE_TARGET)

.PHONY: test-bank-media sanitize-bank-media
test-bank-media: $(BANK_MEDIA_TARGET)
	./$(BANK_MEDIA_TARGET)

$(BANK_MEDIA_TARGET): bank_media_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) bank_media_test.c $(COMMON_SOURCES) $(LDLIBS) $(BANK_MEDIA_WRAPS) -o $@

sanitize-bank-media:
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer bank_media_test.c $(COMMON_SOURCES) $(LDLIBS) $(BANK_MEDIA_WRAPS) -o $(BANK_MEDIA_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(BANK_MEDIA_TARGET)-asan

.PHONY: test-history sanitize-history
test-history: $(HISTORY_TARGET)
	./$(HISTORY_TARGET)

$(HISTORY_TARGET): history_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) history_test.c $(COMMON_SOURCES) $(LDLIBS) -Wl,--wrap=calloc -o $@

sanitize-history:
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer history_test.c $(COMMON_SOURCES) $(LDLIBS) -Wl,--wrap=calloc -o $(HISTORY_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(HISTORY_TARGET)-asan

.PHONY: test-answer-reader sanitize-answer-reader
test-answer-reader: $(ANSWER_READER_TARGET)
	./$(ANSWER_READER_TARGET)

$(ANSWER_READER_TARGET): answer_reader_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) answer_reader_test.c $(COMMON_SOURCES) $(LDLIBS) -Wl,--wrap=calloc -o $@

sanitize-answer-reader:
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer answer_reader_test.c $(COMMON_SOURCES) $(LDLIBS) -Wl,--wrap=calloc -o $(ANSWER_READER_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(ANSWER_READER_TARGET)-asan

.PHONY: test-bank-status sanitize-bank-status
test-bank-status: $(BANK_STATUS_TARGET)
	./$(BANK_STATUS_TARGET)

$(BANK_STATUS_TARGET): bank_status_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) bank_status_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

sanitize-bank-status:
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer bank_status_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(BANK_STATUS_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(BANK_STATUS_TARGET)-asan

.PHONY: test-bank-write sanitize-bank-write
test-bank-write: $(BANK_WRITE_TARGET)
	./$(BANK_WRITE_TARGET)

$(BANK_WRITE_TARGET): bank_write_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) bank_write_test.c $(COMMON_SOURCES) $(LDLIBS) -Wl,--wrap=calloc -o $@

sanitize-bank-write:
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer bank_write_test.c $(COMMON_SOURCES) $(LDLIBS) -Wl,--wrap=calloc -o $(BANK_WRITE_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(BANK_WRITE_TARGET)-asan

test-bank-questions: $(BANK_QUESTIONS_TARGET)
	./$(BANK_QUESTIONS_TARGET)

$(BANK_QUESTIONS_TARGET): bank_questions_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) bank_questions_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

test-exam-runtime: $(EXAM_RUNTIME_TARGET)
	./$(EXAM_RUNTIME_TARGET)

$(EXAM_RUNTIME_TARGET): exam_runtime_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) exam_runtime_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

test-bank-catalog: $(BANK_CATALOG_TARGET)
	./$(BANK_CATALOG_TARGET)

$(BANK_CATALOG_TARGET): bank_catalog_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) bank_catalog_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

test-exam-plan: $(EXAM_PLAN_TARGET)
	./$(EXAM_PLAN_TARGET)

$(EXAM_PLAN_TARGET): exam_plan_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) exam_plan_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

test-auth: $(AUTH_TARGET)
	./$(AUTH_TARGET)

$(AUTH_TARGET): auth_test.c registration_password_cases.json $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) auth_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

$(TARGET): interfaces_test.c $(COMMON_SOURCES) $(HEADERS)
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) interfaces_test.c $(COMMON_SOURCES) $(LDLIBS) $(UPLOAD_LIFECYCLE_WRAPS) -o $@

$(PROTOCOL_TARGET): protocol_test.c $(COMMON_SOURCES) $(HEADERS)
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) protocol_test.c $(COMMON_SOURCES) $(LDLIBS) -o $@

sanitize:
	$(MAKE) sanitize-bank-media
	$(MAKE) sanitize-history
	$(MAKE) sanitize-answer-reader
	$(MAKE) sanitize-bank-status
	$(MAKE) sanitize-bank-write
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer interfaces_test.c $(COMMON_SOURCES) $(LDLIBS) $(UPLOAD_LIFECYCLE_WRAPS) -o $(TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(TARGET)-asan
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer protocol_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(PROTOCOL_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(PROTOCOL_TARGET)-asan
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer auth_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(AUTH_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(AUTH_TARGET)-asan
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer exam_plan_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(EXAM_PLAN_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(EXAM_PLAN_TARGET)-asan
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer bank_catalog_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(BANK_CATALOG_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(BANK_CATALOG_TARGET)-asan
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer bank_questions_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(BANK_QUESTIONS_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(BANK_QUESTIONS_TARGET)-asan
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer exam_runtime_test.c $(COMMON_SOURCES) $(LDLIBS) -o $(EXAM_RUNTIME_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(EXAM_RUNTIME_TARGET)-asan

.PHONY: test-practice sanitize-practice
test-practice: $(PRACTICE_TARGET)
	./$(PRACTICE_TARGET)

$(PRACTICE_TARGET): practice_test.c $(COMMON_SOURCES) $(HEADERS) ../build/test-schema.sql ../sql/demo.sql
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) practice_test.c $(COMMON_SOURCES) $(LDLIBS) $(PRACTICE_WRAPS) -o $@

sanitize-practice:
	mkdir -p ../build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer practice_test.c $(COMMON_SOURCES) $(LDLIBS) $(PRACTICE_WRAPS) -o $(PRACTICE_TARGET)-asan
	ASAN_OPTIONS=detect_leaks=1 ./$(PRACTICE_TARGET)-asan
