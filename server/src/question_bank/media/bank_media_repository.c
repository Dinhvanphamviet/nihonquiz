/*
 * Tệp: bank_media_repository.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Đọc và đăng ký phiên bản media ngân hàng trên schema 8, dùng transaction caller.
 */
#include "bank_media_internal.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief Kiểm tra chuỗi dùng trong dữ liệu media có nội dung, không vượt giới hạn frame, hợp lệ UTF-8 và
 *   không chứa NUL.
 * @param[in] text Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
bool bank_media_text(StringView text)
{
    /* Bước 1: Yêu cầu chuỗi có dữ liệu, không rỗng và không quá giới hạn frame. Kiểm tra UTF-8/NUL qua bank_text_valid rồi trả kết quả kết hợp. */
    return text.data && text.length && text.length <= NQ_MAX_FRAME_BYTES && bank_text_valid(text);
}

/**
 * @brief Sao chép một chuỗi mượn sang OwnedString có vùng nhớ riêng để kết quả còn dùng được sau khi dữ liệu
 *   nguồn hết hiệu lực.
 * @param[in] text Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_media_copy(StringView text, OwnedString *out)
{
    /* Bước 1: Kiểm tra data và giới hạn byte, cấp phát length+1 byte cho bản sao. */
    if (!text.data || text.length > NQ_MAX_FRAME_BYTES) return APP_INTERNAL_ERROR;
    char *copy = malloc(text.length + 1);
    if (!copy) return APP_INTERNAL_ERROR;
    /* Bước 2: Sao chép đúng length byte, thêm NUL và bàn giao OwnedString; lỗi cấp phát trả lỗi nội bộ. */
    memcpy(copy, text.data, text.length); copy[text.length] = 0;
    *out = (OwnedString){copy, text.length};
    return APP_OK;
}

/**
 * @brief Chuyển metadata của một asset thành JSON công khai để kiểm tra kích thước phản hồi, không đưa
 *   storage_key vào JSON.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *metadata_json(const AssetMetadata *value)
{
    /* Bước 1: Lấy ID/MIME theo độ dài và chuyển kind sang chuỗi image/audio. Dựng JSON metadata cùng sha256 và byte_size, trả đối tượng mới hoặc NULL. */
    return json_pack("{s:s%,s:s,s:s%,s:s,s:I}", "id", value->id.data, value->id.length,
        "kind", value->kind == ASSET_IMAGE ? "image" : "audio",
        "media_type", value->media_type.data, value->media_type.length,
        "sha256", value->sha256, "byte_size", (json_int_t)value->byte_size);
}

/**
 * @brief Dựng phản hồi JSON với request_id và thời gian dài tối đa để kiểm tra payload có vừa giới hạn frame
 *   của action hay không.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[in] action Chuỗi hoặc dãy byte lệnh do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
static AppErrorCode payload_fits(json_t *payload, const char *action)
{
    /* Bước 1: Yêu cầu payload tồn tại và dựng envelope mẫu với request ID dài tối đa, thời gian lớn nhất. */
    if (!payload) return APP_INTERNAL_ERROR;
    char request_id[NQ_MAX_REQUEST_ID_BYTES + 1];
    memset(request_id, 'x', sizeof request_id - 1); request_id[sizeof request_id - 1] = 0;
    json_t *envelope = json_pack("{s:i,s:s,s:s,s:s,s:b,s:I,s:O}", "version", 1, "type", "response",
        "request_id", request_id, "action", action, "ok", 1,
        "server_time", (json_int_t)NQ_MAX_SAFE_INTEGER, "payload", payload);
    if (!envelope) return APP_INTERNAL_ERROR;
    /* Bước 2: Đo số byte JSON compact rồi dọn envelope; phân biệt lỗi serialize với vượt NQ_MAX_FRAME_BYTES. */
    size_t bytes = json_dumpb(envelope, NULL, 0, JSON_COMPACT);
    json_decref(envelope);
    /* Không đo được JSON là lỗi nội bộ. Đo được nhưng vượt giới hạn thì báo lỗi kích thước để xử lý phân trang. */
    return !bytes ? APP_INTERNAL_ERROR : bytes > NQ_MAX_FRAME_BYTES ? APP_PAYLOAD_TOO_LARGE : APP_OK;
}

/**
 * @brief Kiểm tra đoạn media đã mã hóa base64 và thông tin đi kèm có vừa một phản hồi BANK_GET_ASSET_CHUNK
 *   hay không.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode bank_media_chunk_fits(const BankAssetChunk *value)
{
    /* Bước 1: Dựng payload chunk có asset_id, offset, byte_size, Base64 và eof. */
    json_t *payload = json_pack("{s:s%,s:I,s:I,s:s%,s:b}", "asset_id", value->asset_id.data, value->asset_id.length,
        "offset", (json_int_t)value->offset, "byte_size", (json_int_t)value->byte_size,
        "data_base64", value->data_base64.data, value->data_base64.length, "eof", value->eof);
    /* Bước 2: Kiểm tra payload trong envelope BANK_GET_ASSET_CHUNK bằng payload_fits, dọn JSON tạm và trả mã. */
    AppErrorCode code = payload_fits(payload, "BANK_GET_ASSET_CHUNK");
    json_decref(payload); return code;
}

/**
 * @brief Kiểm tra metadata media mới có thể trả được trong phản hồi hoàn tất upload và trong trang danh sách
 *   chứa một asset.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_media_metadata_fits(const AssetMetadata *value)
{
    /* Bước 1: Dựng metadata và hai dạng payload: upload hoàn tất, trang asset chứa một item. */
    json_t *item = metadata_json(value);
    if (!item) return APP_INTERNAL_ERROR;
    json_t *finish = json_pack("{s:O}", "asset", item);
    json_t *page = json_pack("{s:[O],s:i,s:I,s:b}", "items", item, "limit", 1,
        "offset", (json_int_t)NQ_MAX_SAFE_INTEGER, "has_more", 0);
    /* Bước 2: Lần lượt kiểm tra hai envelope tương ứng, dừng kiểm tra sau lỗi đầu tiên. */
    AppErrorCode code = payload_fits(finish, "BANK_UPLOAD_FINISH");
    if (code == APP_OK) code = payload_fits(page, "BANK_LIST_ASSETS");
    /* Bước 3: Giảm tham chiếu toàn bộ JSON tạm rồi trả mã kiểm tra. */
    json_decref(item); json_decref(finish); json_decref(page);
    return code;
}

/**
 * @brief Đọc và sao chép cột text SQLite thành chuỗi độc lập, đồng thời kiểm tra UTF-8, NUL, độ rỗng và giới
 *   hạn kích thước.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
static AppErrorCode text_column(sqlite3_stmt *stmt, int column, OwnedString *out)
{
    /* Bước 1: Đọc con trỏ và số byte của cột SQLite thành StringView. */
    const char *text = (const char *)sqlite3_column_text(stmt, column);
    StringView view = {text, (size_t)sqlite3_column_bytes(stmt, column)};
    /* Phân biệt chuỗi vượt giới hạn với cột văn bản bị hỏng trước khi cấp phát bản sao. */
    /* Bước 2: Kiểm tra nội dung/kích thước rồi tạo bản sao độc lập; dữ liệu quá lớn được trả mã riêng. */
    if (!bank_media_text(view)) return view.length > NQ_MAX_FRAME_BYTES ? APP_PAYLOAD_TOO_LARGE : APP_INTERNAL_ERROR;
    return bank_media_copy(view, out);
}

/**
 * @brief Kiểm tra metadata asset gồm ID, loại, MIME, kích thước và mã SHA-256 dạng hex trước khi lưu hoặc sau
 *   khi đọc database.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
static bool valid_metadata(const AssetMetadata *value)
{
    /* Bước 1: Kiểm tra metadata tồn tại, ID/MIME hợp lệ, kind hợp lệ, byte_size dương trong miền an toàn và hash kết thúc ở byte 64. */
    if (!value || !bank_media_text((StringView){value->id.data, value->id.length})
        || !bank_media_text((StringView){value->media_type.data, value->media_type.length})
        || (value->kind != ASSET_IMAGE && value->kind != ASSET_AUDIO)
        || value->byte_size < 1 || value->byte_size > NQ_MAX_SAFE_INTEGER || value->sha256[64]) return false;
    /* Bước 2: Kiểm tra 64 ký tự hash đều là hex thường và MIME bắt đầu bằng image/ hoặc audio/ đúng kind. */
    for (size_t i = 0; i < 64; ++i)
        /* Chuỗi băm sai bảng ký tự sẽ không đối chiếu được với SHA-256 của client. */
        if (!((value->sha256[i] >= '0' && value->sha256[i] <= '9')
            || (value->sha256[i] >= 'a' && value->sha256[i] <= 'f'))) return false;
    const char *prefix = value->kind == ASSET_IMAGE ? "image/" : "audio/";
    return value->media_type.length > 6 && !memcmp(value->media_type.data, prefix, 6);
}

/**
 * @brief Chuyển các cột ID, loại, MIME, mã băm và kích thước của dòng SQLite thành AssetMetadata độc lập đã
 *   được kiểm tra hợp lệ.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_metadata(sqlite3_stmt *stmt, AssetMetadata *out)
{
    /* Bước 1: Đọc kind/hash từ dòng SQLite và từ chối loại lạ hoặc hash không đủ 64 byte. */
    AssetMetadata result = {0};
    const char *kind = (const char *)sqlite3_column_text(stmt, 1);
    const char *hash = (const char *)sqlite3_column_text(stmt, 3);
    /* Không suy đoán kiểu của tệp nếu giá trị trong kho không thuộc hai loại được hỗ trợ. */
    if (!kind || (strcmp(kind, "image") && strcmp(kind, "audio")) || !hash || sqlite3_column_bytes(stmt, 3) != 64)
        return APP_INTERNAL_ERROR;
    result.kind = !strcmp(kind, "image") ? ASSET_IMAGE : ASSET_AUDIO;
    /* Bước 2: Đọc kích thước, sao chép ID/MIME, kiểm tra toàn bộ metadata qua valid_metadata. */
    result.byte_size = sqlite3_column_int64(stmt, 4);
    memcpy(result.sha256, hash, 64);
    AppErrorCode code = text_column(stmt, 0, &result.id);
    if (code == APP_OK) code = text_column(stmt, 2, &result.media_type);
    if (code == APP_OK && !valid_metadata(&result)) code = APP_INTERNAL_ERROR;
    /* Nếu có trường hỏng, dọn các chuỗi đã sao chép trước đó và bỏ bản metadata này. */
    /* Bước 3: Chỉ bàn giao result khi hợp lệ; nếu lỗi thì dọn AssetMetadata đã tạo một phần. */
    if (code == APP_OK) *out = result;
    else asset_metadata_free(&result);
    return code;
}

/**
 * @brief Đọc danh sách metadata media theo ID tăng dần trong giao dịch hiện tại; phân trang và rút ngắn trang
 *   nếu phản hồi vượt giới hạn frame.
 *
 * @par Luồng Client → Server — listBankAssets() → sendBankRequest() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 * @par Luồng Client → Server — previewBankAsset() → previewAsset() → previewBankMedia() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_bank_list_assets_tx(sqlite3 *db, const Pagination *page, BankAssetPage *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || !bank_page_valid(page)) return bank_error(error, APP_INVALID_PAYLOAD);
    BankAssetPage result = {.page = *page, .items = calloc((size_t)page->limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(db, "SELECT id,kind,media_type,sha256,byte_size FROM assets "
        "ORDER BY id LIMIT ?1 OFFSET ?2", -1, &stmt, NULL) : SQLITE_NOMEM;
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, page->limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, page->offset);
    AppErrorCode code = rc == SQLITE_OK ? APP_OK : database_sqlite_error_code(rc);
    json_t *items = json_array();
    if (!items) code = APP_INTERNAL_ERROR;
    /* Bước 1: dòng limit+1 chỉ đánh dấu trang sau; các dòng khác được đo cùng envelope. */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (result.count == (size_t)page->limit) { result.has_more = true; break; }
        AssetMetadata item = {0};
        code = read_metadata(stmt, &item);
        if (code == APP_OK && json_array_append_new(items, metadata_json(&item))) code = APP_INTERNAL_ERROR;
        json_t *payload = code == APP_OK ? json_pack("{s:O,s:I,s:I,s:b}", "items", items,
            "limit", (json_int_t)page->limit, "offset", (json_int_t)page->offset, "has_more", 0) : NULL;
        if (code == APP_OK) code = payload_fits(payload, "BANK_LIST_ASSETS");
        json_decref(payload);
        /* Nếu trang đã có dữ liệu, để mục quá lớn sang trang sau. Nếu ngay mục đầu không vừa thì giữ lỗi. */
        if (code == APP_PAYLOAD_TOO_LARGE && result.count) {
            asset_metadata_free(&item); result.has_more = true; code = APP_OK; break;
        }
        if (code == APP_OK) result.items[result.count++] = item;
        else asset_metadata_free(&item);
    }
    if (code == APP_OK && rc != SQLITE_DONE && rc != SQLITE_ROW) code = database_sqlite_error_code(rc);
    /* Bước 2: chỉ chuyển DTO hoàn chỉnh, mọi statement/JSON tạm đều được dọn. */
    sqlite3_finalize(stmt); json_decref(items);
    if (code == APP_OK) *out = result;
    else bank_asset_page_free(&result);
    return bank_error(error, code);
}

/**
 * @brief Tìm asset theo ID và đọc metadata cùng storage_key để tầng service có thể truy cập đúng tệp media
 *   trên server.
 *
 * @par Luồng Client → Server — previewBankAsset() → previewAsset() → previewBankMedia() → BANK_GET_ASSET_CHUNK → handle_bank_get_asset_chunk() → service_bank_get_asset_chunk() → repo_bank_find_asset_tx() → asset_read_chunk()
 *
 * BANK_UPLOAD_FINISH cũng đọc lại metadata sau khi chèn bản ghi.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_ASSET_NOT_FOUND khi không
 *   tìm thấy tệp trong phạm vi truy cập; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_bank_find_asset_tx(sqlite3 *db, StringView id, AssetAccess *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || !bank_media_text(id)) return bank_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT id,kind,media_type,sha256,byte_size,storage_key FROM assets WHERE id=?1", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. Đưa cả địa chỉ và
     * số byte nội dung vào SQLite; cờ cuối chỉ cho biết cách mã hóa chuỗi.
     */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 1, id.data, id.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AssetAccess result = {0};
    AppErrorCode code = rc == SQLITE_ROW ? read_metadata(stmt, &result.metadata)
        : rc == SQLITE_DONE ? APP_ASSET_NOT_FOUND : database_sqlite_error_code(rc);
    if (code == APP_OK) code = text_column(stmt, 5, &result.storage_key);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    /* Dọn cả khóa lưu trữ khi không đọc hoàn chỉnh được thông tin truy cập tệp. */
    if (code == APP_OK) *out = result;
    else asset_access_free(&result);
    return bank_error(error, code);
}

/**
 * @brief Thêm một phiên bản media mới vào database, từ chối ID hoặc storage_key trùng và trả metadata đọc
 *   lại; bên gọi quyết định commit/rollback.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_FINISH → handle_bank_upload_finish() → upload_handler() → service_bank_upload_finish() → inspect_file() → publish_file() → repo_bank_insert_asset_tx() → repo_bank_find_asset_tx()
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode repo_bank_insert_asset_tx(sqlite3 *db, const AssetAccess *value, AssetMetadata *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || !value || !valid_metadata(&value->metadata)
        || !bank_media_text((StringView){value->storage_key.data, value->storage_key.length}))
        return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = bank_media_metadata_fits(&value->metadata);
    /* Không tạo bản ghi nếu metadata không thể gửi lại qua một frame hợp lệ. */
    if (code != APP_OK) return bank_error(error, code);
    /* Bước 1: tách lỗi trùng phiên bản dự kiến khỏi lỗi trigger/SQL bất thường. */
    const AssetMetadata *m = &value->metadata;
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT 1 FROM assets WHERE id=?1 OR storage_key=?2 LIMIT 1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 1, m->id.data, m->id.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 2, value->storage_key.data, value->storage_key.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* ID hoặc khóa lưu trữ trùng thì dừng trước INSERT để không ghi đè phiên bản cũ. */
    code = rc == SQLITE_ROW ? APP_INVALID_PAYLOAD : rc == SQLITE_DONE ? APP_OK : database_sqlite_error_code(rc);
    sqlite3_finalize(stmt); stmt = NULL;
    if (code != APP_OK) return bank_error(error, code);
    /* Bước 2: INSERT trong transaction caller, mọi khóa/metadata đều được bind riêng. */
    rc = sqlite3_prepare_v2(db, "INSERT INTO assets(id,kind,storage_key,media_type,sha256,byte_size) VALUES(?1,?2,?3,?4,?5,?6)", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 1, m->id.data, m->id.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 2, m->kind == ASSET_IMAGE ? "image" : "audio", -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 3, value->storage_key.data, value->storage_key.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 4, m->media_type.data, m->media_type.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 5, m->sha256, 64, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 6, m->byte_size);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    int extended = sqlite3_extended_errcode(db);
    code = rc == SQLITE_DONE ? APP_OK : (rc & 0xff) == SQLITE_CONSTRAINT
        && (extended == SQLITE_CONSTRAINT_UNIQUE || extended == SQLITE_CONSTRAINT_CHECK || extended == SQLITE_CONSTRAINT_NOTNULL)
        ? APP_INVALID_PAYLOAD : database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    AssetAccess result = {0};
    /* Bước 3: chỉ bàn giao bản sao sở hữu, caller vẫn phải commit hoặc rollback toàn thao tác. */
    if (code == APP_OK) code = repo_bank_find_asset_tx(db, (StringView){m->id.data, m->id.length}, &result, error);
    if (code == APP_OK) { *out = result.metadata; result.metadata = (AssetMetadata){0}; }
    asset_access_free(&result);
    return bank_error(error, code);
}
