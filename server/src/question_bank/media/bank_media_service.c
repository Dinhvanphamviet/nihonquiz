/*
 * Tệp: bank_media_service.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Quyền admin và transaction đọc media ngân hàng; dùng lại helper đọc tệp assets.h.
 */
#include "bank_media_internal.h"

/**
 * @brief Mở giao dịch đọc hoặc ghi và xác minh phiên admin hiện tại trong database; giữ giao dịch mở khi
 *   thành công để bên gọi xử lý media.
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
    /* Bước 1: Kiểm tra services/context/thời gian, mở giao dịch ghi hoặc đọc theo cờ write. */
    if (!services || !services->db || !services->sessions || !context) return bank_error(error, APP_INVALID_STATE);
    if (now < 0 || now > NQ_MAX_SAFE_INTEGER) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = write ? database_begin_immediate(services->db) : database_begin_read(services->db);
    /* Nếu BEGIN thất bại thì chưa có giao dịch của thao tác này để hoàn tác. */
    if (code != APP_OK) return bank_error(error, code);
    /* Bước 2: Xác minh quyền admin trong giao dịch, dọn User; nếu cần thì đọc phiên đang gắn vào out. */
    User user = {0};
    code = require_admin_tx(services, context, now, &user, error);
    user_free(&user);
    if (code == APP_OK && out) code = repo_check_bound_session_tx(services->db, services->sessions, context->connection, now, out, error);
    /* Sai quyền hoặc phiên không còn gắn với kết nối thì trả khóa DB trước khi truy cập tệp. */
    /* Bước 3: Rollback khi xác thực/đọc phiên lỗi; khi thành công giữ giao dịch mở cho caller. */
    if (code != APP_OK) database_rollback(services->db);
    return bank_error(error, code);
}

/**
 * @brief Kết thúc giao dịch media: commit khi nghiệp vụ thành công, rollback khi có lỗi hoặc commit thất bại
 *   và trả mã kết quả cuối cùng.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode bank_media_end(sqlite3 *db, AppErrorCode code, AppError *error)
{
    /* Bước 1: Commit giao dịch nếu các thao tác trước đều thành công. */
    if (code == APP_OK) code = database_commit(db);
    /* Lỗi xử lý hoặc commit đều dẫn đến rollback, không để giao dịch treo qua request kế tiếp. */
    /* Bước 2: Rollback khi nghiệp vụ hoặc commit lỗi, cập nhật AppError và trả mã cuối cùng. */
    if (code != APP_OK) database_rollback(db);
    return bank_error(error, code);
}

/**
 * @brief Xác minh quyền admin, đọc một trang metadata media trong giao dịch riêng và chỉ trả kết quả sau khi
 *   commit thành công.
 *
 * @par Luồng Client → Server — listBankAssets() → sendBankRequest() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 * @par Luồng Client → Server — previewBankAsset() → previewAsset() → previewBankMedia() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 *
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
AppErrorCode service_bank_list_assets(ServiceContext *services, const RequestContext *context, const Pagination *page,
                             int64_t now, BankAssetPage *out, AppError *error)
{
    /* Bước 1: Kiểm tra out, mở giao dịch đọc và xác minh quyền admin qua bank_media_authorize. */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = bank_media_authorize(services, context, now, false, NULL, error);
    if (code != APP_OK) return code;
    /* Bước 2: Đọc trang metadata rồi kết thúc giao dịch; chỉ bàn giao result sau thành công, nếu lỗi dọn trang tạm. */
    BankAssetPage result = {0};
    code = repo_bank_list_assets_tx(services->db, page, &result, error);
    code = bank_media_end(services->db, code, error);
    /* Hủy danh sách metadata nếu đọc dở hoặc không kết thúc được giao dịch. */
    if (code == APP_OK) *out = result;
    else bank_asset_page_free(&result);
    return code;
}

/**
 * @brief Xác minh quyền admin, tìm tệp theo asset_id và đọc một đoạn media để xem trước; kiểm tra kích thước
 *   phản hồi trước khi trả kết quả.
 *
 * @par Luồng Client → Server — previewBankAsset() → previewAsset() → previewBankMedia() → BANK_GET_ASSET_CHUNK → handle_bank_get_asset_chunk() → service_bank_get_asset_chunk() → repo_bank_find_asset_tx() → asset_read_chunk()
 *
 * Repository đọc metadata từ SQLite. asset_read_chunk() đọc dữ liệu từ tệp.
 *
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
AppErrorCode service_bank_get_asset_chunk(ServiceContext *services, const RequestContext *context,
    const BankAssetChunkInput *input, int64_t now, BankAssetChunk *out, AppError *error)
{
    /* Bước 1: Kiểm tra out, xác minh admin, kiểm tra ID, offset, length và cấu hình media root. */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = bank_media_authorize(services, context, now, false, NULL, error);
    if (code != APP_OK) return code;
    AssetAccess access = {0}; BankAssetChunk result = {0};
    /* Chặn vùng đọc sai trước khi mở tệp để tránh đọc quá giới hạn một phần dữ liệu. */
    if (!input || !bank_media_text(input->asset_id) || input->offset < 0 || input->offset > NQ_MAX_SAFE_INTEGER
        || input->length < 1 || input->length > NQ_MAX_ASSET_CHUNK_BYTES) code = APP_INVALID_PAYLOAD;
    /* Thiếu cấu hình lưu trữ thì dừng trước khi tra và đọc tệp media. */
    if (code == APP_OK && !services->config) code = APP_INVALID_STATE;
    /* Bước 2: Tra metadata/quyền truy cập asset, đọc chunk từ tệp rồi kiểm tra kích thước response. */
    if (code == APP_OK) code = repo_bank_find_asset_tx(services->db, input->asset_id, &access, error);
    if (code == APP_OK) {
        const OwnedString *root = &services->config->media_root;
        code = asset_read_chunk((StringView){root->data, root->length}, &access, input->offset, input->length, &result, error);
    }
    if (code == APP_OK) code = bank_media_chunk_fits(&result);
    /* Bước 3: Dọn AssetAccess, kết thúc giao dịch; thành công bàn giao chunk, lỗi thì dọn chunk tạm. */
    asset_access_free(&access);
    code = bank_media_end(services->db, code, error);
    /* Nếu đọc đĩa hoặc kiểm tra phản hồi lỗi, trả lại vùng nhớ của phần dữ liệu tạm. */
    if (code == APP_OK) *out = result;
    else bank_asset_chunk_free(&result);
    return code;
}
