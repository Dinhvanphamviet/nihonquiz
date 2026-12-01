/*
 * Tệp: errors.h
 * Người phụ trách: Đinh Văn Phạm Việt
 * Phối hợp/review: Nguyễn Minh Quân
 *
 * Tổng quan: Mã lỗi và cấu trúc lỗi dùng chung giữa các module server và giao thức.
 * Cung cấp helper chuyển mã nội bộ sang tên lỗi ổn định.
 */

#ifndef NIHONQUIZ_ERRORS_H
#define NIHONQUIZ_ERRORS_H

#include <stdint.h>

#define APP_ERROR_CODES(X) \
    X(UNSUPPORTED_VERSION) X(HANDSHAKE_REQUIRED) X(INVALID_STATE) \
    X(UNKNOWN_ACTION) X(INVALID_ENVELOPE) X(INVALID_PAYLOAD) \
    X(AUTH_REQUIRED) X(ALREADY_AUTHENTICATED) X(USERNAME_TAKEN) \
    X(INVALID_CREDENTIALS) X(INVALID_SESSION) X(FORBIDDEN) \
    X(ROOM_NOT_FOUND) X(ROOM_NOT_WAITING) X(ROOM_NOT_STARTED) \
    X(RESULTS_NOT_READY) X(EXAM_NOT_FOUND) X(EXAM_NOT_STARTED) \
    X(EXAM_EXPIRED) X(EXAM_CLOSED) X(ATTEMPT_SUBMITTED) \
    X(SECTION_NOT_ACTIVE) X(QUESTION_NOT_FOUND) X(INVALID_OPTION) \
    X(ANSWERS_CHANGED) X(ASSET_NOT_FOUND) X(INSUFFICIENT_QUESTIONS) \
    X(PAYLOAD_TOO_LARGE) X(SERVER_BUSY) X(INTERNAL_ERROR)

typedef enum {
    APP_OK = 0,
#define APP_ERROR_ENUM(name) APP_##name,
    APP_ERROR_CODES(APP_ERROR_ENUM)
#undef APP_ERROR_ENUM
} AppErrorCode;

typedef struct {
    AppErrorCode code;
    const char *message;
    int64_t answers_revision;
    int has_answers_revision;
} AppError;

const char *app_error_code_string(AppErrorCode code);
void app_error_set(AppError *error, AppErrorCode code);

#endif
