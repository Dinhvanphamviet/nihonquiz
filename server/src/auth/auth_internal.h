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

/**
 * @brief Cập nhật thông tin lỗi và trả lại mã kết quả cho bên gọi.
 *
 * Gán lỗi tĩnh; không đưa thông tin SQLite hoặc dữ liệu xác thực vào lỗi.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static inline AppErrorCode auth_error(AppError *error, AppErrorCode code)
{
    /* Bước 1: Gán mã lỗi và thông báo tĩnh vào AppError qua app_error_set. Trả cùng mã code để caller tiếp tục điều phối luồng lỗi. */
    app_error_set(error, code); return code;
}
/**
 * @brief Kiểm tra thời gian có nằm trong phạm vi giá trị giao thức cho phép hay không.
 *
 * Kiểm tra miền thời gian an toàn của protocol.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static inline bool auth_time(int64_t now) {
    /* Bước 1: Kiểm tra thời gian now không âm. Yêu cầu now không vượt NQ_MAX_SAFE_INTEGER rồi trả kết quả kết hợp. */
    return now >= 0 && now <= NQ_MAX_SAFE_INTEGER;
}
/**
 * @brief Kiểm tra kết nối database có đang nằm trong transaction hay không.
 *
 * Kiểm tra bên gọi đã mở transaction cho helper _tx.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static inline bool auth_tx(sqlite3 *db) {
    /* Bước 1: Kiểm tra con trỏ DB tồn tại trước khi gọi SQLite. Trả true khi autocommit đang tắt, nghĩa là đã có giao dịch mở. */
    return db && !sqlite3_get_autocommit(db);
}
/**
 * @brief Kiểm tra chuỗi UTF-8 hợp lệ và không chứa byte NUL trong nội dung.
 *
 * Kiểm tra chuỗi mượn UTF-8 và cấm NUL ẩn.
 * @param[in] text Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static inline bool auth_text(StringView text)
{
    /* Loại chuỗi chứa NUL ở giữa để thao tác theo độ dài và thao tác trên chuỗi C đọc cùng nội dung. */
    /* Bước 1: Từ chối con trỏ NULL hoặc byte NUL nằm trong độ dài chuỗi. */
    if (!text.data || memchr(text.data, 0, text.length)) return false;
    /* Bước 2: Tạo thử JSON string để kiểm tra UTF-8, giảm tham chiếu khi hợp lệ và trả kết quả. */
    json_t *value = json_stringn(text.data, text.length);
    if (!value) return false;
    json_decref(value); return true;
}
/**
 * @brief Tạo bản sao độc lập của giá trị văn bản trong một cột SQLite.
 *
 * Sao chép cột SQLite thành chuỗi độc lập, thuộc bên gọi.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] index Giá trị <code>index</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static inline AppErrorCode auth_column(sqlite3_stmt *stmt, int index, OwnedString *out)
{
    /* Bước 1: Đọc con trỏ văn bản và số byte từ cột SQLite, từ chối cột không đọc được. */
    const unsigned char *text = sqlite3_column_text(stmt, index);
    int size = sqlite3_column_bytes(stmt, index);
    /* Cột bắt buộc không đọc được là lỗi dữ liệu, không thay bằng chuỗi rỗng rồi tiếp tục xác thực. */
    if (!text || size < 0) return APP_INTERNAL_ERROR;
    /* Bước 2: Cấp phát size+1 byte, sao chép văn bản, thêm NUL và ghi độ dài vào OwnedString của caller. */
    out->data = malloc((size_t)size + 1);
    if (!out->data) return APP_INTERNAL_ERROR;
    memcpy(out->data, text, (size_t)size); out->data[size] = 0; out->length = (size_t)size;
    return APP_OK;
}
/** Dự trữ một slot trước commit để bind sau commit không còn cấp phát. */
AppErrorCode session_reserve(SessionRegistry *registry, AppError *error);
#endif
