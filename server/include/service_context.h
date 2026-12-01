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
};

struct RequestContext {
    ConnectionKey connection;
    bool hello_complete, has_session;
    int64_t session_id, user_id;
};

typedef struct Application Application;
AppErrorCode app_init(const ServerConfig *, Application **out, AppError *);
AppErrorCode app_run(Application *, AppError *);
void app_shutdown(Application **value);
#endif
