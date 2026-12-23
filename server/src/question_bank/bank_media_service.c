/*
 * Tệp: bank_media_service.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Quyền admin và transaction đọc media ngân hàng; dùng lại helper đọc tệp assets.h.
 */
#include "bank_media_internal.h"

/**
 * @brief Mở transaction riêng rồi xác minh lại role/phiên trong DB, không tin identity trong
 *   request.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] write Giá trị ghi do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận bản ghi phiên đang được lưu trong SQLite khi thao tác có
 *   kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode bank_media_authorize(ServiceContext *services, const RequestContext *context, int64_t now,
                                 bool write, SessionRecord *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra services/context/thời gian, mở giao dịch ghi hoặc đọc theo cờ write.
     * Bước 2: Xác minh quyền admin trong giao dịch, dọn User; nếu cần thì đọc phiên đang gắn vào out.
     * Bước 3: Rollback khi xác thực/đọc phiên lỗi; khi thành công giữ giao dịch mở cho caller.
     */
    if (!services || !services->db || !services->sessions || !context) return bank_error(error, APP_INVALID_STATE);
    if (now < 0 || now > NQ_MAX_SAFE_INTEGER) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = write ? database_begin_immediate(services->db) : database_begin_read(services->db);
    if (code != APP_OK) return bank_error(error, code);
    User user = {0};
    code = require_admin_tx(services, context, now, &user, error);
    user_free(&user);
    if (code == APP_OK && out) code = session_check_bound_tx(services->db, services->sessions, context->connection, now, out, error);
    if (code != APP_OK) database_rollback(services->db);
    return bank_error(error, code);
}

/**
 * @brief Giữ lỗi gốc, COMMIT lỗi phải rollback; không phát sự kiện hoặc thao tác socket.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode bank_media_end(sqlite3 *db, AppErrorCode code, AppError *error)
{
    /*
     * Bước 1: Commit giao dịch nếu các thao tác trước đều thành công.
     * Bước 2: Rollback khi nghiệp vụ hoặc commit lỗi, cập nhật AppError và trả mã cuối cùng.
     */
    if (code == APP_OK) code = database_commit(db);
    if (code != APP_OK) database_rollback(db);
    return bank_error(error, code);
}

/**
 * @brief Danh sách chỉ trả metadata công khai, không trả storage_key.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_list_assets(ServiceContext *services, const RequestContext *context, const Pagination *page,
                             int64_t now, BankAssetPage *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra out, mở giao dịch đọc và xác minh quyền admin qua bank_media_authorize.
     * Bước 2: Đọc trang metadata rồi kết thúc giao dịch; chỉ bàn giao result sau thành công, nếu lỗi
     * dọn trang tạm.
     */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = bank_media_authorize(services, context, now, false, NULL, error);
    if (code != APP_OK) return code;
    BankAssetPage result = {0};
    code = bank_assets_page_tx(services->db, page, &result, error);
    code = bank_media_end(services->db, code, error);
    if (code == APP_OK) *out = result;
    else bank_asset_page_free(&result);
    return code;
}

/**
 * @brief Preview admin không phụ thuộc đề/phần thi; helper assets.h đọc byte an toàn dưới
 *   media_root.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INVALID_STATE khi trạng thái hiện tại không cho phép; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode bank_get_asset_chunk(ServiceContext *services, const RequestContext *context,
    const BankAssetChunkInput *input, int64_t now, BankAssetChunk *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra out, xác minh admin, kiểm tra ID, offset, length và cấu hình media root.
     * Bước 2: Tra metadata/quyền truy cập asset, đọc chunk từ tệp rồi kiểm tra kích thước response.
     * Bước 3: Dọn AssetAccess, kết thúc giao dịch; thành công bàn giao chunk, lỗi thì dọn chunk tạm.
     */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = bank_media_authorize(services, context, now, false, NULL, error);
    if (code != APP_OK) return code;
    AssetAccess access = {0}; BankAssetChunk result = {0};
    if (!input || !bank_media_text(input->asset_id) || input->offset < 0 || input->offset > NQ_MAX_SAFE_INTEGER
        || input->length < 1 || input->length > NQ_MAX_ASSET_CHUNK_BYTES) code = APP_INVALID_PAYLOAD;
    if (code == APP_OK && !services->config) code = APP_INVALID_STATE;
    if (code == APP_OK) code = bank_asset_find_tx(services->db, input->asset_id, &access, error);
    if (code == APP_OK) {
        const OwnedString *root = &services->config->media_root;
        code = asset_read_chunk((StringView){root->data, root->length}, &access, input->offset, input->length, &result, error);
    }
    if (code == APP_OK) code = bank_media_chunk_fits(&result);
    asset_access_free(&access);
    code = bank_media_end(services->db, code, error);
    if (code == APP_OK) *out = result;
    else bank_asset_chunk_free(&result);
    return code;
}
