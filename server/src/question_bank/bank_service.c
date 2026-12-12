/* T09.2.2–T09.2.3 - Đinh Văn Phạm Việt: quyền admin và transaction đọc ngân hàng. */
#include "bank_internal.h"

/** Chỉ rollback transaction do dịch vụ này đã mở; không phá transaction caller. */
static AppErrorCode begin(ServiceContext *services, const RequestContext *context, int64_t now, bool write, AppError *error)
{
    if (!services || !services->db || !services->sessions || !context) return bank_error(error, APP_INVALID_STATE);
    if (now < 0 || now > NQ_MAX_SAFE_INTEGER) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = write ? database_begin_immediate(services->db) : database_begin_read(services->db);
    if (code != APP_OK) return bank_error(error, code);
    User user = {0};
    code = require_admin_tx(services, context, now, &user, error);
    user_free(&user);
    if (code != APP_OK) database_rollback(services->db);
    return bank_error(error, code);
}

/** COMMIT chỉ khi nghiệp vụ thành công; COMMIT lỗi vẫn phải dọn transaction. */
static AppErrorCode finish(sqlite3 *db, AppErrorCode code, AppError *error)
{
    if (code == APP_OK) code = database_commit(db);
    if (code != APP_OK) database_rollback(db);
    return bank_error(error, code);
}

AppErrorCode bank_list_topics(ServiceContext *services, const RequestContext *context, const Pagination *page,
                             int64_t now, TopicPage *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    TopicPage result = {0};
    code = bank_topics_page_tx(services->db, page, &result, error);
    if (code == APP_OK) code = bank_topics_payload_fits(&result);
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    else topic_page_free(&result);
    return code;
}

/**
 * Điều phối tạo/đổi tên; không giữ JSON hoặc thao tác socket trong service.
 * @param update Chọn UPDATE thay cho INSERT; ID không được tự thay đổi.
 * @return APP_OK sau COMMIT, lỗi trả kết quả rỗng và rollback.
 */
static AppErrorCode write_topic(ServiceContext *services, const RequestContext *context, bool update,
                               int64_t id, StringView name, int64_t now, Topic *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: mở transaction ghi và kiểm tra phiên/role hiện tại trong cùng transaction. */
    AppErrorCode code = begin(services, context, now, true, error);
    if (code != APP_OK) return code;
    Topic result = {0};
    /* Bước 2: repository bind tên/ID, giữ nguyên khóa và các tham chiếu khi đổi tên. */
    code = update ? bank_topic_update_tx(services->db, id, name, &result, error)
                  : bank_topic_insert_tx(services->db, name, &result, error);
    /* Bước 3: dự trù toàn bộ response trước COMMIT, gồm JSON escape và envelope tối đa. */
    if (code == APP_OK) code = bank_topic_fits(&result);
    code = finish(services->db, code, error);
    /* Bước 4: chỉ chuyển quyền sở hữu DTO khi commit thành công. */
    if (code == APP_OK) *out = result;
    else topic_free(&result);
    return code;
}

AppErrorCode bank_create_topic(ServiceContext *services, const RequestContext *context, StringView name,
                              int64_t now, Topic *out, AppError *error)
{ return write_topic(services, context, false, 0, name, now, out, error); }

AppErrorCode bank_update_topic(ServiceContext *services, const RequestContext *context, int64_t id,
                              StringView name, int64_t now, Topic *out, AppError *error)
{ return write_topic(services, context, true, id, name, now, out, error); }

AppErrorCode bank_get_type_catalog(ServiceContext *services, const RequestContext *context, int64_t now,
                                 BankTypeCatalog *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankTypeCatalog result = {0};
    code = bank_type_catalog_tx(services->db, &result, error);
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    else bank_type_catalog_free(&result);
    return code;
}

AppErrorCode bank_list_groups(ServiceContext *services, const RequestContext *context, const BankFilter *filter,
                             int64_t now, BankGroupPage *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: xác minh phiên/role trong snapshot; repository không tự mở transaction. */
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankGroupPage result = {0};
    code = bank_groups_page_tx(services->db, filter, &result, error);
    code = finish(services->db, code, error);
    /* Bước 2: chỉ bàn giao kết quả sau COMMIT, lỗi luôn dọn DTO đọc dở. */
    if (code == APP_OK) *out = result;
    else bank_group_page_free(&result);
    return code;
}

AppErrorCode bank_get_group(ServiceContext *services, const RequestContext *context, int64_t id,
                           int64_t now, BankGroupDetail *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankGroupDetail result = {0};
    code = bank_group_load_tx(services->db, id, &result, error);
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    else bank_group_detail_free(&result);
    return code;
}
