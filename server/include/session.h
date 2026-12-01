/*
 * Tệp: session.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: Kiểu dữ liệu và API tạo, tra cứu, thu hồi, gắn và khôi phục phiên bằng token.
 * Quản lý liên kết theo ID và generation; tầng net của Quân chịu trách nhiệm đóng socket.
 */

#ifndef NIHONQUIZ_SESSION_H
#define NIHONQUIZ_SESSION_H
#include <sqlite3.h>
#include "events.h"
#define NQ_SESSION_TTL_SECONDS INT64_C(86400)
#define NQ_SESSION_RANDOM_BYTES 32u
#define NQ_SESSION_HASH_BYTES 32u

typedef struct SessionRegistry SessionRegistry;
typedef struct { int64_t id, user_id, created_at, expires_at; } SessionRecord;
typedef struct { bool had_previous; ConnectionKey previous; } SessionBindingChange;

AppErrorCode session_registry_create(SessionRegistry **out, AppError *);
void session_registry_destroy(SessionRegistry **registry);

AppErrorCode session_create_tx(sqlite3 *db, int64_t user_id, int64_t now,
                               SessionRecord *out_record, SessionCredentials *out_credentials, AppError *);

AppErrorCode session_lookup_valid_tx(sqlite3 *db, StringView token, int64_t now,
                                     SessionRecord *out, AppError *);

AppErrorCode session_revoke_tx(sqlite3 *db, int64_t session_id, int64_t now, AppError *);

AppErrorCode session_bind_connection(SessionRegistry *, const SessionRecord *, ConnectionKey,
                                     SessionBindingChange *out, AppError *);
void session_detach_connection(SessionRegistry *, ConnectionKey);

AppErrorCode session_binding_lookup(const SessionRegistry *, ConnectionKey,
                                     bool *found, SessionRecord *out, AppError *);

AppErrorCode session_check_bound_tx(sqlite3 *, const SessionRegistry *, ConnectionKey,
                                    int64_t now, SessionRecord *out, AppError *);

AppErrorCode session_sweep_expired(ServiceContext *, int64_t now, EventBatch *out, AppError *);
void session_credentials_clear(SessionCredentials *value);
#endif
