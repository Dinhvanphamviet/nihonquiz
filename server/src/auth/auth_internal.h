/* Tiện ích nội bộ T07 của Đinh Văn Phạm Việt; không phải API tầng net. */
#ifndef NIHONQUIZ_AUTH_INTERNAL_H
#define NIHONQUIZ_AUTH_INTERNAL_H
#include "auth.h"
#include "database.h"
#include "password.h"
#include "permissions.h"
#include "protocol.h"
#include "service_context.h"
#include "users.h"
#include <jansson.h>
#include <stdlib.h>
#include <string.h>

/** Gán lỗi tĩnh; không đưa thông tin SQLite hoặc dữ liệu xác thực vào lỗi. */
static inline AppErrorCode auth_error(AppError *error, AppErrorCode code)
{ app_error_set(error, code); return code; }
/** Kiểm tra miền thời gian an toàn của protocol. */
static inline bool auth_time(int64_t now) { return now >= 0 && now <= NQ_MAX_SAFE_INTEGER; }
/** Kiểm tra caller đã mở transaction cho helper _tx. */
static inline bool auth_tx(sqlite3 *db) { return db && !sqlite3_get_autocommit(db); }
/** Kiểm tra chuỗi mượn UTF-8 và cấm NUL ẩn. */
static inline bool auth_text(StringView text)
{
    if (!text.data || memchr(text.data, 0, text.length)) return false;
    json_t *value = json_stringn(text.data, text.length);
    if (!value) return false;
    json_decref(value); return true;
}
/** Sao chép cột SQLite thành chuỗi độc lập, thuộc caller. */
static inline AppErrorCode auth_column(sqlite3_stmt *stmt, int index, OwnedString *out)
{
    const unsigned char *text = sqlite3_column_text(stmt, index);
    int size = sqlite3_column_bytes(stmt, index);
    if (!text || size < 0) return APP_INTERNAL_ERROR;
    out->data = malloc((size_t)size + 1);
    if (!out->data) return APP_INTERNAL_ERROR;
    memcpy(out->data, text, (size_t)size); out->data[size] = 0; out->length = (size_t)size;
    return APP_OK;
}
/** Dự trữ một slot trước commit để bind sau commit không còn cấp phát. */
AppErrorCode session_reserve(SessionRegistry *registry, AppError *error);
#endif
