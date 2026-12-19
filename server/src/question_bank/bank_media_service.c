/*
 * Tệp: bank_media_service.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Quyền admin và transaction đọc media ngân hàng; dùng lại helper đọc tệp assets.h.
 */
#include "bank_media_internal.h"

/** Mở transaction riêng rồi xác minh lại role/phiên trong DB, không tin identity trong request. */
AppErrorCode bank_media_authorize(ServiceContext *services, const RequestContext *context, int64_t now,
                                 bool write, SessionRecord *out, AppError *error)
{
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

/** Giữ lỗi gốc, COMMIT lỗi phải rollback; không phát sự kiện hoặc thao tác socket. */
AppErrorCode bank_media_end(sqlite3 *db, AppErrorCode code, AppError *error)
{
    if (code == APP_OK) code = database_commit(db);
    if (code != APP_OK) database_rollback(db);
    return bank_error(error, code);
}

/** Danh sách chỉ trả metadata công khai, không trả storage_key. */
AppErrorCode bank_list_assets(ServiceContext *services, const RequestContext *context, const Pagination *page,
                             int64_t now, BankAssetPage *out, AppError *error)
{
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

/** Preview admin không phụ thuộc đề/phần thi; helper assets.h đọc byte an toàn dưới media_root. */
AppErrorCode bank_get_asset_chunk(ServiceContext *services, const RequestContext *context,
    const BankAssetChunkInput *input, int64_t now, BankAssetChunk *out, AppError *error)
{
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
