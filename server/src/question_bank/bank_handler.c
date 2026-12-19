/* T09.2.2–T09.2.4 - Đinh Văn Phạm Việt: adapter danh mục/đọc nhóm và serializer admin dùng chung. */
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

/** Nullable số/chuỗi giữ đúng nullability của DTO, không ép kiểu dữ liệu. */
static json_t *nullable_number(NullableInt value)
{ return value.has_value ? json_integer(value.value) : json_null(); }

/** Chuỗi rỗng khác SQL NULL; json_stringn cũng xác minh UTF-8 từ DB. */
static json_t *nullable_text(const OwnedString *text)
{ return text->data ? json_stringn(text->data, text->length) : json_null(); }

/** Chỉ parse JSON document đã được repository sao chép độc lập khỏi statement. */
static json_t *document_json(const ContentDocument *document)
{ return json_loadb(document->json.data, document->json.length, JSON_REJECT_DUPLICATES, NULL); }

/** Dựng summary admin; readiness không có dòng tương ứng phải trả null. */
static json_t *group_summary_json(const BankGroupSummary *group)
{
    return json_pack("{s:I,s:I,s:o,s:b,s:b,s:b,s:o}", "id", (json_int_t)group->id,
        "question_count", (json_int_t)group->question_count, "difficulty", nullable_number(group->difficulty),
        "is_active", (int)group->is_active, "is_referenced", (int)group->is_referenced,
        "eligible_now", (int)group->readiness.eligible_now, "jlpt_options_valid",
        group->readiness.jlpt_options_valid.has_value ? json_boolean(group->readiness.jlpt_options_valid.value) : json_null());
}

/** Lấy filter từ payload đã qua validator runtime chung; omit và null không bị gộp. */
static AppErrorCode read_filter(const json_t *payload, BankFilter *out)
{
    AppErrorCode code = read_page(payload, &out->page);
    const json_t *value = json_object_get(payload, "is_active");
    if (value && !json_is_boolean(value)) return APP_INVALID_PAYLOAD;
    out->is_active = (NullableBool){value != NULL, json_is_true(value)};
    value = json_object_get(payload, "topic_id");
    if (value && !json_is_integer(value)) return APP_INVALID_PAYLOAD;
    out->topic_id = (NullableInt){value != NULL, json_integer_value(value)};
    value = json_object_get(payload, "question_difficulty");
    if (value && !json_is_integer(value)) return APP_INVALID_PAYLOAD;
    out->question_difficulty = (NullableInt){value != NULL, json_integer_value(value)};
    value = json_object_get(payload, "group_difficulty");
    if (value && !json_is_null(value) && !json_is_integer(value)) return APP_INVALID_PAYLOAD;
    out->has_group_difficulty = value != NULL;
    out->group_difficulty = (NullableInt){value && !json_is_null(value), json_integer_value(value)};
    value = json_object_get(payload, "jlpt_level");
    if (value && !json_is_null(value) && !json_is_string(value)) return APP_INVALID_PAYLOAD;
    out->has_jlpt_level = value != NULL;
    if (json_is_string(value)) for (JlptLevel level = LEVEL_N1; level <= LEVEL_N5; ++level)
        if (!strcmp(json_string_value(value), bank_levels[level])) out->jlpt_level = level;
    if (json_is_string(value) && (!out->jlpt_level || strlen(json_string_value(value)) != json_string_length(value))) return APP_INVALID_PAYLOAD;
    value = json_object_get(payload, "question_type");
    if (value && !json_is_null(value) && !json_is_string(value)) return APP_INVALID_PAYLOAD;
    out->has_question_type = value != NULL;
    if (json_is_string(value)) for (QuestionType type = QUESTION_KANJI_READING; type <= QUESTION_LISTENING_INTEGRATED; ++type)
        if (!strcmp(json_string_value(value), question_type_string(type))) out->question_type = type;
    if (json_is_string(value) && (!out->question_type || strlen(json_string_value(value)) != json_string_length(value))) return APP_INVALID_PAYLOAD;
    return code == APP_OK ? bank_filter_validate(out) : code;
}

/**
 * Xử lý BANK_LIST_GROUPS, gồm nhóm tắt/rỗng và filter cấp câu cùng một EXISTS.
 * @param services DB/registry mượn. @param context Phiên admin được service xác minh lại.
 * @param request Payload filter V1. @param now Unix giây.
 * @param out Response độc lập, đo đúng envelope thực tế. @param events Giữ rỗng.
 * @param error Lỗi tĩnh, không chứa SQL. @return APP_OK hoặc lỗi nhập/quyền/DB/frame.
 */
AppErrorCode handle_bank_list_groups(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = prepare(request, ACTION_BANK_LIST_GROUPS, now, out, events, error);
    /* Bước 1: kiểm tra kiểu cả khi caller gọi handler trực tiếp, trước khi ánh xạ enum. */
    BankFilter filter = {0}; BankGroupPage result = {0};
    if (code == APP_OK) code = read_filter(request->payload, &filter);
    if (code == APP_OK) code = bank_list_groups(services, context, &filter, now, &result, error);
    json_t *items = code == APP_OK ? json_array() : NULL;
    if (code == APP_OK && !items) code = APP_INTERNAL_ERROR;
    /* Bước 2: dựng wire DTO, không trả raw struct hoặc nội dung/đáp án trong trang summary. */
    for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
        json_t *item = group_summary_json(&result.items[i]);
        if (!item || json_array_append_new(items, item)) code = APP_INTERNAL_ERROR;
    }
    if (code == APP_OK) code = respond(request, now, json_pack("{s:O,s:I,s:I,s:b}", "items", items,
        "limit", (json_int_t)result.page.limit, "offset", (json_int_t)result.page.offset,
        "has_more", (int)result.has_more), out, error);
    json_decref(items); bank_group_page_free(&result);
    return bank_error(error, code);
}

/** Dựng danh sách lựa chọn; number_only luôn có content=null. */
static json_t *options_json(const BankQuestion *question)
{
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < question->option_count; ++i) {
        const QuestionOption *option = &question->options[i];
        json_t *item = json_pack("{s:I,s:s,s:o}", "position", (json_int_t)option->position,
            "presentation", option->presentation == OPTION_CONTENT ? "content" : "number_only",
            "content", option->presentation == OPTION_CONTENT ? document_json(&option->content) : json_null());
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/** Dựng câu admin, gồm topic/difficulty/active và đáp án đúng, không dùng DTO bài thi. */
static json_t *questions_json(const BankGroupDetail *group)
{
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < group->question_count; ++i) {
        const BankQuestion *question = &group->questions[i];
        json_t *item = json_pack("{s:I,s:I,s:I,s:o,s:o,s:I,s:o,s:o,s:I,s:b,s:o}",
            "id", (json_int_t)question->id, "position", (json_int_t)question->position,
            "topic_id", (json_int_t)question->topic_id, "jlpt_level",
            question->jlpt_level == LEVEL_NONE ? json_null() : json_string(bank_levels[question->jlpt_level]),
            "question_type", question->question_type == QUESTION_TYPE_NONE ? json_null() : json_string(question_type_string(question->question_type)),
            "difficulty", (json_int_t)question->difficulty,
            "prompt", document_json(&question->prompt), "target_ref_id", nullable_text(&question->target_ref_id),
            "correct_option_position", (json_int_t)question->correct_option_position, "is_active", (int)question->is_active,
            "options", options_json(question));
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/** Ngữ liệu giữ thứ tự position đã đọc từ DB, label null khác chuỗi rỗng. */
static json_t *stimuli_json(const BankGroupDetail *group)
{
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < group->stimulus_count; ++i) {
        const Stimulus *stimulus = &group->stimuli[i];
        json_t *item = json_pack("{s:I,s:o,s:o}", "position", (json_int_t)stimulus->position,
            "label", nullable_text(&stimulus->label), "content", document_json(&stimulus->content));
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/** Chỉ xuất metadata công khai của asset; không có storage_key/đường dẫn server. */
static json_t *assets_json(const BankGroupDetail *group)
{
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < group->asset_count; ++i) {
        const AssetMetadata *asset = &group->assets[i];
        json_t *item = json_pack("{s:s%,s:s,s:s%,s:s,s:I}", "id", asset->id.data, asset->id.length,
            "kind", asset->kind == ASSET_IMAGE ? "image" : "audio", "media_type", asset->media_type.data,
            asset->media_type.length, "sha256", asset->sha256, "byte_size", (json_int_t)asset->byte_size);
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/** Dựng đầy đủ DTO admin dùng chung cho đọc và dự trù kích thước trước khi ghi. */
json_t *bank_group_detail_json(const BankGroupDetail *value)
{
    const BankGroupDetail result = *value;
    return json_pack("{s:I,s:o,s:o,s:o,s:b,s:b,s:b,s:o,s:o,s:o,s:o}",
        "id", (json_int_t)result.id, "instructions", document_json(&result.instructions),
        "transcript", nullable_text(&result.transcript), "difficulty", nullable_number(result.difficulty),
        "is_active", (int)result.is_active, "is_referenced", (int)result.is_referenced,
        "eligible_now", (int)result.readiness.eligible_now, "jlpt_options_valid",
        result.readiness.jlpt_options_valid.has_value ? json_boolean(result.readiness.jlpt_options_valid.value) : json_null(),
        "stimuli", stimuli_json(&result), "questions", questions_json(&result), "assets", assets_json(&result));
}

/** Kiểm tra toàn bộ response đọc lại với envelope hợp lệ dài nhất trước COMMIT. */
AppErrorCode bank_group_readback_fits(const BankGroupDetail *group)
{
    ProtocolResponse response = {.ok=true, .server_time=NQ_MAX_SAFE_INTEGER};
    memset(response.request_id, 'x', NQ_MAX_REQUEST_ID_BYTES);
    strcpy(response.action_name, "BANK_GET_GROUP");
    response.payload = json_pack("{s:o}", "group", bank_group_detail_json(group));
    if (!response.payload) return APP_INTERNAL_ERROR;
    OwnedBytes bytes = {0};
    AppErrorCode code = protocol_response_encode(&response, &bytes, NULL);
    /* DTO do server dựng đã được kiểm tra; lỗi encode không phải lỗi input của admin. */
    if (code == APP_INVALID_PAYLOAD) code = APP_INTERNAL_ERROR;
    owned_bytes_free(&bytes); protocol_response_free(&response); return code;
}

/**
 * Xử lý BANK_GET_GROUP, chỉ admin được nhận transcript và đáp án đúng.
 * @param services DB/registry mượn. @param context Danh tính lấy từ phiên hiện hành.
 * @param request group_id dương, không tồn tại trả QUESTION_NOT_FOUND. @param now Unix giây.
 * @param out Response sở hữu JSON, không trả nhóm từng phần. @param events Giữ rỗng.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi quyền/nhập/DB/frame.
 */
AppErrorCode handle_bank_get_group(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = prepare(request, ACTION_BANK_GET_GROUP, now, out, events, error);
    const json_t *id = code == APP_OK ? json_object_get(request->payload, "group_id") : NULL;
    if (code == APP_OK && (!json_is_integer(id) || !bank_id(json_integer_value(id)))) code = APP_INVALID_PAYLOAD;
    BankGroupDetail result = {0};
    /* Bước 1: service đọc mọi thành phần trong cùng snapshot và kiểm tra admin trước khi đọc nội dung. */
    if (code == APP_OK) code = bank_get_group(services, context, json_integer_value(json_object_get(request->payload, "group_id")), now, &result, error);
    /* Bước 2: ánh xạ từng trường; metadata media tách khỏi API cấp byte GET_ASSET. */
    if (code == APP_OK) {
        json_t *group = bank_group_detail_json(&result);
        /* Bước 3: codec đo toàn bộ envelope thật, vượt trần không để lại response thành công dở. */
        code = respond(request, now, json_pack("{s:o}", "group", group), out, error);
        if (code == APP_INVALID_PAYLOAD) code = APP_INTERNAL_ERROR;
    }
    bank_group_detail_free(&result);
    return bank_error(error, code);
}
