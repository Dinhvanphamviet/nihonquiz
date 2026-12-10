/* T09.2.2 - Đinh Văn Phạm Việt: bốn adapter danh mục admin; Quân nối router sau. */
#include "bank_internal.h"
#include <string.h>

/** Kiểm tra envelope trước nghiệp vụ để request không hợp lệ không ghi DB. */
static AppErrorCode prepare(const ProtocolRequest *request, ProtocolAction action, int64_t now,
                           ProtocolResponse *out, EventBatch *events, AppError *error)
{
    if (!request || !out || !events || request->action != action || request->version != NQ_PROTOCOL_VERSION
        || strcmp(request->action_name, protocol_action_string(action)) || !json_is_object(request->payload))
        return bank_error(error, APP_INVALID_PAYLOAD);
    json_t *empty = json_object();
    if (!empty) return bank_error(error, APP_INTERNAL_ERROR);
    ProtocolResponse probe = {0};
    AppErrorCode code = protocol_build_success(request, empty, now, &probe, error);
    json_decref(empty);
    protocol_response_free(&probe);
    return code;
}

/** Chỉ xuất id/name, không mang dữ liệu nội bộ khác vào DTO chủ đề. */
static json_t *topic_json(const Topic *topic)
{
    return json_pack("{s:I,s:s%}", "id", (json_int_t)topic->id,
                     "name", topic->name.data, topic->name.length);
}

/** Đo toàn bộ response theo envelope thật; lỗi không để lại response thành công dở. */
static AppErrorCode respond(const ProtocolRequest *request, int64_t now, json_t *payload,
                           ProtocolResponse *out, AppError *error)
{
    if (!payload) return bank_error(error, APP_INTERNAL_ERROR);
    ProtocolResponse response = {0};
    AppErrorCode code = protocol_build_success(request, payload, now, &response, error);
    json_decref(payload);
    OwnedBytes encoded = {0};
    if (code == APP_OK) code = protocol_response_encode(&response, &encoded, error);
    owned_bytes_free(&encoded);
    if (code == APP_OK) *out = response;
    else protocol_response_free(&response);
    return code;
}

/** Đọc pagination, chỉ dùng mặc định khi key bị bỏ qua; không ép null/số thực. */
static AppErrorCode read_page(const json_t *payload, Pagination *out)
{
    const json_t *limit = json_object_get(payload, "limit"), *offset = json_object_get(payload, "offset");
    if ((limit && !json_is_integer(limit)) || (offset && !json_is_integer(offset))) return APP_INVALID_PAYLOAD;
    const PaginationInput input = {.has_limit = limit != NULL, .has_offset = offset != NULL,
        .limit = json_integer_value(limit), .offset = json_integer_value(offset)};
    return validate_pagination(&input, out);
}

/**
 * Trả trang chủ đề admin theo id giảm dần, không dùng catalog chọn đề của Quân.
 * @param services DB/registry mượn. @param context Kết nối đã HELLO.
 * @param request BANK_LIST_TOPICS với limit/offset tùy chọn. @param now Unix giây.
 * @param out Response độc lập. @param events Batch rỗng, không phát event danh mục.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi payload/quyền/DB/kích thước.
 */
AppErrorCode handle_bank_list_topics(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = prepare(request, ACTION_BANK_LIST_TOPICS, now, out, events, error);
    Pagination page = {0}; TopicPage result = {0};
    if (code == APP_OK) code = read_page(request->payload, &page);
    if (code == APP_OK) code = bank_list_topics(services, context, &page, now, &result, error);
    json_t *items = NULL;
    if (code == APP_OK) {
        items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
            json_t *item = topic_json(&result.items[i]);
            if (!item || json_array_append_new(items, item)) code = APP_INTERNAL_ERROR;
        }
    }
    if (code == APP_OK) code = respond(request, now, json_pack("{s:O,s:I,s:I,s:b}", "items", items,
        "limit", (json_int_t)page.limit, "offset", (json_int_t)page.offset, "has_more", (int)result.has_more), out, error);
    json_decref(items);
    topic_page_free(&result);
    return bank_error(error, code);
}

/** Tạo/đổi tên chỉ lấy name/topic_id, bỏ qua mọi trường role/user_id do client gửi. */
static AppErrorCode write_topic(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, ProtocolAction action, int64_t now, ProtocolResponse *out,
    EventBatch *events, AppError *error)
{
    AppErrorCode code = prepare(request, action, now, out, events, error);
    const json_t *name = request ? json_object_get(request->payload, "name") : NULL;
    const json_t *id = request ? json_object_get(request->payload, "topic_id") : NULL;
    if (code == APP_OK && (!json_is_string(name) || (action == ACTION_BANK_UPDATE_TOPIC
        && (!json_is_integer(id) || !bank_id(json_integer_value(id)))))) code = APP_INVALID_PAYLOAD;
    Topic result = {0};
    const StringView text = {json_string_value(name), json_string_length(name)};
    if (code == APP_OK) code = action == ACTION_BANK_CREATE_TOPIC
        ? bank_create_topic(services, context, text, now, &result, error)
        : bank_update_topic(services, context, json_integer_value(id), text, now, &result, error);
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o}", "topic", topic_json(&result)), out, error);
    topic_free(&result);
    return bank_error(error, code);
}

/**
 * Thêm chủ đề bằng quyền admin, trả id/name sau commit.
 * @param services DB/registry mượn. @param context Key phiên hiện hành.
 * @param request BANK_CREATE_TOPIC chứa name. @param now Unix giây.
 * @param out Response sở hữu payload. @param events Không thêm event.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi nhập/quyền/DB/frame.
 */
AppErrorCode handle_bank_create_topic(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{ return write_topic(services, context, request, ACTION_BANK_CREATE_TOPIC, now, out, events, error); }

/**
 * Đổi tên chủ đề, giữ nguyên ID và các tham chiếu hiện có.
 * @param services DB/registry mượn. @param context Phiên admin còn hạn.
 * @param request BANK_UPDATE_TOPIC chứa topic_id/name. @param now Unix giây.
 * @param out Response sở hữu payload. @param events Không thêm event.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc INVALID_PAYLOAD/quyền/DB/frame.
 */
AppErrorCode handle_bank_update_topic(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{ return write_topic(services, context, request, ACTION_BANK_UPDATE_TOPIC, now, out, events, error); }

/**
 * Trả toàn bộ dạng JLPT và cấp được dùng, không phụ thuộc kho câu hỏi hiện tại.
 * @param services DB/registry mượn. @param context Phiên admin hiện hành.
 * @param request BANK_GET_TYPE_CATALOG với object payload. @param now Unix giây.
 * @param out Response độc lập. @param events Không thêm event.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi quyền/DB/codec.
 */
AppErrorCode handle_bank_get_type_catalog(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = prepare(request, ACTION_BANK_GET_TYPE_CATALOG, now, out, events, error);
    /* Bước 1: service kiểm tra phiên/quyền và đọc catalog trong snapshot riêng. */
    BankTypeCatalog result = {0};
    if (code == APP_OK) code = bank_get_type_catalog(services, context, now, &result, error);
    json_t *items = NULL;
    if (code == APP_OK) {
        items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        /* Bước 2: đổi enum nội bộ thành mã wire, dựng levels cho từng dạng. */
        for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
            const BankType *type = &result.items[i];
            json_t *levels = json_array();
            if (!levels) { code = APP_INTERNAL_ERROR; break; }
            for (size_t j = 0; j < type->level_count; ++j) {
                if (json_array_append_new(levels, json_string(bank_levels[type->levels[j]]))) { code = APP_INTERNAL_ERROR; break; }
            }
            json_t *item = code == APP_OK ? json_pack("{s:s,s:s,s:I,s:I,s:s,s:O}",
                "code", question_type_string(type->code), "category", bank_categories[type->category],
                "position", (json_int_t)type->position, "option_count", (json_int_t)type->option_count,
                "selection_unit", bank_units[type->selection_unit], "levels", levels) : NULL;
            json_decref(levels);
            if (!item || json_array_append_new(items, item)) code = APP_INTERNAL_ERROR;
        }
    }
    /* Bước 3: response sao chép JSON; mọi nhánh đều giải phóng catalog và cây tạm. */
    if (code == APP_OK) code = respond(request, now, json_pack("{s:O}", "items", items), out, error);
    json_decref(items);
    bank_type_catalog_free(&result);
    return bank_error(error, code);
}
