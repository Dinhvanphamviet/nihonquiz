/**
 * @file asset_repository.c
 * @author Nguyễn Minh Quân
 * @brief Kiểm quyền media theo snapshot và đọc chunk tệp cho người thi.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Kiểm quyền media theo snapshot và đọc chunk tệp cho người thi.
 */

#include "../exam/exam_internal.h"
#include "assets.h"
#include "permissions.h"
#include <string.h>

/**
 * @brief Tra metadata media từ bản đề của đúng người làm và phạm vi phần thi.
 * @par Luồng gọi
 * service_asset_find_authorized_tx() / service_exam_get_asset() → repo_asset_find_for_section_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] exam Giá trị bài thi do bên gọi truyền vào.
 * @param[in] user_id ID tài khoản mà thao tác đang áp dụng.
 * @param[in] section Giá trị phần thi do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_ASSET_NOT_FOUND khi không tìm thấy tệp trong phạm vi truy cập; APP_INTERNAL_ERROR khi
 *   không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_asset_find_for_section_tx(ServiceContext *services, int64_t exam, int64_t user_id, int64_t section,
                                      StringView id, AssetAccess *out)
{
    if (!id.data || !id.length || id.length > NQ_MAX_FRAME_BYTES || !out) return APP_INVALID_PAYLOAD;
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(services->db,
        "SELECT json_extract(a.value,'$.kind'),json_extract(a.value,'$.storage_key'),"
        "json_extract(a.value,'$.media_type'),json_extract(a.value,'$.sha256'),json_extract(a.value,'$.byte_size') "
        "FROM attempt_questions g CROSS JOIN json_each(g.payload_json,'$.assets') a WHERE g.exam_id=?1 AND g.user_id=?4 "
        "AND (?2=0 OR g.section_position=?2) AND json_extract(a.value,'$.id')=?3 LIMIT 1", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, exam);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, section);
    /* Đưa cả địa chỉ và số byte nội dung vào SQLite; cờ cuối chỉ cho biết cách mã hóa chuỗi. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 3, id.data, id.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, user_id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AssetAccess result = {0};
    AppErrorCode code = rc == SQLITE_DONE ? APP_ASSET_NOT_FOUND : exam_sql(rc);
    if (rc == SQLITE_ROW) {
        const char *kind = (const char *)sqlite3_column_text(stmt, 0);
        const char *key = (const char *)sqlite3_column_text(stmt, 1);
        const char *mime = (const char *)sqlite3_column_text(stmt, 2);
        const char *sha256 = (const char *)sqlite3_column_text(stmt, 3);
        result.metadata.byte_size = sqlite3_column_int64(stmt, 4);
        code = APP_INTERNAL_ERROR;
        if (kind && (!strcmp(kind,"image") || !strcmp(kind,"audio")) && sha256 &&
            sqlite3_column_bytes(stmt, 3) == 64 && result.metadata.byte_size > 0 &&
            result.metadata.byte_size <= NQ_MAX_SAFE_INTEGER &&
            exam_copy(&result.metadata.id, id.data, id.length) &&
            exam_copy(&result.storage_key, key, (size_t)sqlite3_column_bytes(stmt, 1)) &&
            exam_copy(&result.metadata.media_type, mime, (size_t)sqlite3_column_bytes(stmt, 2))) {
            result.metadata.kind = !strcmp(kind,"audio") ? ASSET_AUDIO : ASSET_IMAGE;
            memcpy(result.metadata.sha256, sha256, 64);
            code = APP_OK;
        }
    }
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else asset_access_free(&result);
    return code;
}

/**
 * @brief Tìm tệp media <code>authorized</code>.
 * @par Luồng gọi
 * service_asset_find_authorized_tx() → service_exam_require_active_section_tx() → repo_asset_find_for_section_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 * Bước 2: Gọi service_exam_require_active_section_tx() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 3: Truy vấn/ghi dữ liệu qua repo_asset_find_for_section_tx() trong transaction hiện hành.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] exam Giá trị bài thi do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_asset_find_authorized_tx(ServiceContext *services, const RequestContext *context, int64_t exam,
                                      StringView id, int64_t now, AssetAccess *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    User user = {0};
    SectionWindow part = {0};
    AppErrorCode code = require_authenticated_tx(services, context, now, &user, NULL);
    if (code == APP_OK) code = service_exam_require_active_section_tx(services, user.id, exam, now, &part, NULL);
    if (code == APP_OK) code = repo_asset_find_for_section_tx(services, exam, user.id, part.section.position, id, out);
    user_free(&user);
    return exam_error(error, code);
}
