/*
 * Tệp: service_context.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: Định nghĩa context dịch vụ, snapshot kết nối và API vòng đời ứng dụng.
 * Kết nối DB, cấu hình, logger và session registry cho các module sử dụng.
 */

#ifndef NIHONQUIZ_SERVICE_CONTEXT_H
#define NIHONQUIZ_SERVICE_CONTEXT_H
#include "config.h"
#include "logger.h"
#include "session.h"

struct ServiceContext {
    sqlite3 *db;
    const ServerConfig *config;
    Logger *logger;
    SessionRegistry *sessions;
    struct BankUploadRegistry *bank_uploads;
    bool exam_timer_observed;
    int64_t exam_timer_at;
};

struct RequestContext {
    ConnectionKey connection;
    bool hello_complete, has_session;
    int64_t session_id, user_id;
};

typedef struct Application Application;
/**
 * Sao chép cấu hình và mở logger, DB, TLS và listener khi có cặp file TLS.
 * @param config Cấu hình nguồn có thể giải phóng sau lời gọi.
 * @param out Ứng dụng sở hữu tài nguyên sau khi khởi tạo thành công.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK hoặc mã lỗi khởi tạo.
 */
AppErrorCode app_init(const ServerConfig *, Application **out, AppError *);
/**
 * Kiểm tra khởi động, chạy vòng I/O nếu có listener và dừng khi nhận SIGINT/SIGTERM.
 * @param app Ứng dụng đã khởi tạo.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK hoặc lỗi trạng thái/ghi log.
 */
AppErrorCode app_run(Application *, AppError *);
/** Giải phóng các tài nguyên đã mở. @param value Con trỏ ứng dụng hoặc NULL. */
void app_shutdown(Application **value);
#endif
