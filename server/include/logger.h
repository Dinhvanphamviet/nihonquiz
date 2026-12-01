/*
 * Tệp: logger.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: Kiểu ngữ cảnh log và API mở, ghi, đóng log hoạt động server.
 * Dùng chung cho các module; không ghi mật khẩu, token hoặc dữ liệu xác thực bí mật.
 */

#ifndef NIHONQUIZ_LOGGER_H
#define NIHONQUIZ_LOGGER_H
#include "config.h"

typedef struct Logger Logger;
typedef enum { LOG_DEBUG, LOG_INFO, LOG_WARN, LOG_ERROR } LogLevel;
typedef enum { LOG_REQUEST, LOG_CONNECTION, LOG_SESSION, LOG_DEADLINE, LOG_APPLICATION } LogKind;
typedef struct {
    int64_t timestamp; ConnectionKey connection;
    StringView request_id, action; NullableInt user_id, exam_id;
} LogContext;

AppErrorCode logger_open(const ServerConfig *, Logger **out, AppError *);
AppErrorCode logger_write(Logger *, LogLevel, LogKind, const LogContext *, StringView message);
AppErrorCode logger_request_result(Logger *, const LogContext *, AppErrorCode outcome);
void logger_close(Logger **value);
#endif
