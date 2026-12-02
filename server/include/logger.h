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

/**
 * Mở log JSON theo dòng, mặc định dùng stderr.
 * @param config Cấu hình đường dẫn log.
 * @param out Logger dùng đến khi gọi logger_close.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK hoặc APP_INTERNAL_ERROR khi mở log thất bại.
 */
AppErrorCode logger_open(const ServerConfig *, Logger **out, AppError *);
/**
 * Ghi và flush một bản ghi log. Chỉ truyền thông báo do server định nghĩa.
 * @param logger Logger đang mở.
 * @param level Mức log.
 * @param kind Nhóm sự kiện.
 * @param context Metadata đã xác thực hoặc NULL. Dùng 0 để lấy thời gian hiện tại.
 * @param message Thông báo UTF-8 tối đa 512 byte. Không đưa payload, lỗi thô hay credential.
 * @return APP_OK, APP_INVALID_PAYLOAD khi tham số sai, hoặc APP_INTERNAL_ERROR khi ghi thất bại.
 */
AppErrorCode logger_write(Logger *, LogLevel, LogKind, const LogContext *, StringView message);
/**
 * Ghi kết quả bằng mã lỗi ổn định.
 * @param logger Logger đang mở.
 * @param context Metadata của request hoặc NULL.
 * @param outcome Mã kết quả nội bộ.
 * @return Kết quả ghi log từ logger_write.
 */
AppErrorCode logger_request_result(Logger *, const LogContext *, AppErrorCode outcome);
/** Đóng log và đặt con trỏ về NULL. @param value Con trỏ logger hoặc NULL. */
void logger_close(Logger **value);
#endif
