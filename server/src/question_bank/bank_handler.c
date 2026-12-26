/* T09.2.2–T09.2.4 - Đinh Văn Phạm Việt: adapter danh mục/đọc nhóm và serializer admin dùng chung. */
#include "bank_internal.h"
#include <string.h>
#include <stdlib.h>
#include <sodium.h>

/**
 * @brief Kiểm tra envelope trước nghiệp vụ để request không hợp lệ không ghi DB.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
static AppErrorCode prepare(const ProtocolRequest *request, ProtocolAction action, int64_t now,
                           ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /*
     * Bước 1: Kiểm tra request/out/events, action, version, action_name và payload object.
     * Bước 2: Dựng thử response với payload rỗng để kiểm tra envelope/thời gian; dọn probe và JSON tạm
     * trước khi trả.
     */
    /* Chặn action sai hoặc đầu ra đã chứa dữ liệu trước khi cấp tài nguyên cho phản hồi. */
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

/**
 * @brief Đo toàn bộ response theo envelope thật; lỗi không để lại response thành công dở.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode respond(const ProtocolRequest *request, int64_t now, json_t *payload,
                           ProtocolResponse *out, AppError *error)
{
    /*
     * Bước 1: Yêu cầu payload được cấp phát, dựng response tạm rồi giảm tham chiếu payload.
     * Bước 2: Encode thử response để kiểm tra khả năng gửi và kích thước, sau đó dọn buffer encode.
     * Bước 3: Chỉ chuyển response sang out khi thành công; lỗi thì giải phóng response tạm.
     */
    /* Không đóng gói thành công nếu bước dựng JSON hết bộ nhớ. */
    if (!payload) return bank_error(error, APP_INTERNAL_ERROR);
    ProtocolResponse response = {0};
    AppErrorCode code = protocol_build_success(request, payload, now, &response, error);
    json_decref(payload);
    OwnedBytes encoded = {0};
    if (code == APP_OK) code = protocol_response_encode(&response, &encoded, error);
    owned_bytes_free(&encoded);
    /* Chỉ chuyển phản hồi cho router sau khi mã hóa thử thành công. Nếu lỗi, dọn dữ liệu tạm. */
    if (code == APP_OK) *out = response;
    else protocol_response_free(&response);
    return code;
}

/**
 * @brief Đọc pagination, chỉ dùng mặc định khi key bị bỏ qua; không ép null/số thực.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận giới hạn số dòng và vị trí bắt đầu trang khi thao tác có
 *   kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_page(const json_t *payload, Pagination *out)
{
    /*
     * Bước 1: Đọc limit/offset và từ chối trường có mặt nhưng không phải số nguyên.
     * Bước 2: Gắn cờ hiện diện vào PaginationInput, gọi validate_pagination để áp dụng mặc định và
     * kiểm tra miền.
     */
    const json_t *limit = json_object_get(payload, "limit"), *offset = json_object_get(payload, "offset");
    /* Không ép kiểu chuỗi hoặc null thành số 0 vì sẽ làm sai trang mà client yêu cầu. */
    if ((limit && !json_is_integer(limit)) || (offset && !json_is_integer(offset))) return APP_INVALID_PAYLOAD;
    const PaginationInput input = {.has_limit = limit != NULL, .has_offset = offset != NULL,
        .limit = json_integer_value(limit), .offset = json_integer_value(offset)};
    return validate_pagination(&input, out);
}

/**
 * @brief Trả trang chủ đề admin theo id giảm dần, không dùng catalog chọn đề của Quân.
 *
 * @par Luồng Client → Server — listBankTopics() → sendBankRequest() → BANK_LIST_TOPICS → handle_bank_list_topics() → service_bank_list_topics() → repo_bank_list_topics_tx()
 *
 * @param[in,out] services DB/registry mượn. @param context Kết nối đã HELLO.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request BANK_LIST_TOPICS với limit/offset tùy chọn. @param now Unix giây.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response độc lập. @param events Batch rỗng, không phát event danh mục.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi payload/quyền/DB/kích
 *   thước.
 * @return APP_OK hoặc lỗi payload/quyền/DB/kích thước.
 */
AppErrorCode handle_bank_list_topics(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /*
     * Bước 1: Kiểm tra envelope, đọc phân trang và gọi service lấy trang chủ đề dành cho admin.
     * Bước 2: Dựng mảng topic JSON và response chứa limit/offset/has_more khi các bước trước thành
     * công.
     * Bước 3: Giảm tham chiếu items, dọn TopicPage rồi trả mã lỗi đã cập nhật.
     */
    AppErrorCode code = prepare(request, ACTION_BANK_LIST_TOPICS, now, out, events, error);
    Pagination page = {0}; TopicPage result = {0};
    if (code == APP_OK) code = read_page(request->payload, &page);
    if (code == APP_OK) code = service_bank_list_topics(services, context, &page, now, &result, error);
    json_t *items = NULL;
    if (code == APP_OK) {
        items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
            const Topic *topic = &result.items[i];
            json_t *item = json_pack("{s:I,s:s%}", "id", (json_int_t)topic->id,
                                     "name", topic->name.data, topic->name.length);
            /* Nếu tạo hoặc thêm một chủ đề thất bại, dừng vòng lặp và bỏ cả trang khi dọn JSON. */
            if (!item || json_array_append_new(items, item)) code = APP_INTERNAL_ERROR;
        }
    }
    if (code == APP_OK) code = respond(request, now, json_pack("{s:O,s:I,s:I,s:b}", "items", items,
        "limit", (json_int_t)page.limit, "offset", (json_int_t)page.offset, "has_more", (int)result.has_more), out, error);
    json_decref(items);
    topic_page_free(&result);
    return bank_error(error, code);
}

/**
 * @brief Trả toàn bộ dạng JLPT và cấp được dùng, không phụ thuộc kho câu hỏi hiện tại.
 *
 * @par Luồng Client → Server — getBankTypeCatalog() → sendBankRequest() → BANK_GET_TYPE_CATALOG → handle_bank_get_type_catalog() → service_bank_get_type_catalog() → repo_bank_get_type_catalog_tx()
 *
 * @param[in,out] services DB/registry mượn. @param context Phiên admin hiện hành.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request BANK_GET_TYPE_CATALOG với object payload. @param now Unix giây.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response độc lập. @param events Không thêm event.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi quyền/DB/codec.
 * @return APP_OK hoặc lỗi quyền/DB/codec.
 */
AppErrorCode handle_bank_get_type_catalog(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = prepare(request, ACTION_BANK_GET_TYPE_CATALOG, now, out, events, error);
    /* Bước 1: service kiểm tra phiên/quyền và đọc catalog trong snapshot riêng. */
    BankTypeCatalog result = {0};
    if (code == APP_OK) code = service_bank_get_type_catalog(services, context, now, &result, error);
    json_t *items = NULL;
    if (code == APP_OK) {
        items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        /* Bước 2: đổi enum nội bộ thành mã wire, dựng levels cho từng dạng. */
        for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
            const BankType *type = &result.items[i];
            json_t *levels = json_array();
            /* Không gửi danh mục thiếu cấp JLPT khi tạo mảng levels thất bại. */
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

/**
 * @brief Nullable số/chuỗi giữ đúng nullability của DTO, không ép kiểu dữ liệu.
 * @param[in] value Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *nullable_number(NullableInt value)
{
    /*
     * Bước 1: Kiểm tra cờ has_value của NullableInt.
     * Bước 2: Đổi thành JSON integer khi có số, nếu không thành JSON null.
     */
    return value.has_value ? json_integer(value.value) : json_null();
}

/**
 * @brief Chuỗi rỗng khác SQL NULL; json_stringn cũng xác minh UTF-8 từ DB.
 * @param[in] text Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *nullable_text(const OwnedString *text)
{
    /*
     * Bước 1: Kiểm tra OwnedString có con trỏ dữ liệu hay không.
     * Bước 2: Tạo JSON string theo đúng độ dài hoặc JSON null khi không có dữ liệu.
     */
    return text->data ? json_stringn(text->data, text->length) : json_null();
}

/**
 * @brief Chỉ parse JSON document đã được repository sao chép độc lập khỏi statement.
 * @param[in] document Giá trị nội dung có cấu trúc do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *document_json(const ContentDocument *document)
{
    /*
     * Bước 1: Parse đúng số byte document đã lưu bằng json_loadb với JSON_REJECT_DUPLICATES.
     * Bước 2: Trả cây JSON mới hoặc NULL để caller nhận biết lỗi parse/cấp phát.
     */
    return json_loadb(document->json.data, document->json.length, JSON_REJECT_DUPLICATES, NULL);
}

/**
 * @brief Dựng summary admin; readiness không có dòng tương ứng phải trả null.
 * @param[in] group Giá trị nhóm câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *group_summary_json(const BankGroupSummary *group)
{
    /*
     * Bước 1: Đổi các giá trị tùy chọn difficulty/question_difficulty và readiness sang JSON tương
     * ứng.
     * Bước 2: Đóng gói ID, số câu, trạng thái active/referenced và các cờ đủ điều kiện vào summary.
     */
    return json_pack("{s:I,s:I,s:o,s:o,s:b,s:b,s:b,s:o}", "id", (json_int_t)group->id,
        "question_count", (json_int_t)group->question_count, "difficulty", nullable_number(group->difficulty),
        "question_difficulty", nullable_number(group->question_difficulty),
        "is_active", (int)group->is_active, "is_referenced", (int)group->is_referenced,
        "eligible_now", (int)group->readiness.eligible_now, "jlpt_options_valid",
        group->readiness.jlpt_options_valid.has_value ? json_boolean(group->readiness.jlpt_options_valid.value) : json_null());
}

/**
 * @brief Lấy filter từ payload đã qua validator runtime chung; omit và null không bị gộp.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_filter(const json_t *payload, BankFilter *out)
{
    /*
     * Bước 1: Đọc phân trang và entry_kind; kiểm tra kiểu/các giá trị single hoặc group.
     * Bước 2: Đọc active, topic và độ khó, giữ riêng cờ hiện diện với trường được phép null.
     * Bước 3: Ánh xạ JLPT/question_type sang enum, từ chối chuỗi lạ hoặc NUL ẩn rồi gọi
     * bank_filter_validate.
     */
    AppErrorCode code = read_page(payload, &out->page);
    const json_t *kind = json_object_get(payload, "entry_kind");
    if (kind) {
        /* Kiểm tra cả độ dài để chuỗi chứa NUL không thể giả làm một giá trị entry_kind hợp lệ. */
        if (!json_is_string(kind) || strlen(json_string_value(kind)) != json_string_length(kind)) return APP_INVALID_PAYLOAD;
        if (!strcmp(json_string_value(kind), "single")) out->entry_kind = BANK_ENTRY_SINGLE;
        else if (!strcmp(json_string_value(kind), "group")) out->entry_kind = BANK_ENTRY_GROUP;
        else return APP_INVALID_PAYLOAD;
    }
    const json_t *value = json_object_get(payload, "is_active");
    /* Trường lọc đã gửi phải đúng kiểu, tránh vô tình dùng giá trị mặc định cho dữ liệu sai. */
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
    /* Từ chối mã cấp không nhận diện được thay vì bỏ bộ lọc và trả thêm câu hỏi. */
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
 * @brief Xử lý BANK_LIST_GROUPS, gồm nhóm tắt/rỗng và filter cấp câu cùng một EXISTS.
 *
 * @par Luồng Client → Server — listBankGroups() → sendBankRequest() → BANK_LIST_GROUPS → handle_bank_list_groups() → service_bank_list_groups() → repo_bank_list_groups_tx() → repo_bank_get_group_readiness_tx()
 *
 * @param[in,out] services DB/registry mượn. @param context Phiên admin được service xác minh
 *   lại.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Payload filter V1. @param now Unix giây.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response độc lập, đo đúng envelope thực tế. @param events Giữ rỗng.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Lỗi tĩnh, không chứa SQL. @return APP_OK hoặc lỗi nhập/quyền/DB/frame.
 * @return APP_OK hoặc lỗi nhập/quyền/DB/frame.
 */
AppErrorCode handle_bank_list_groups(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = prepare(request, ACTION_BANK_LIST_GROUPS, now, out, events, error);
    /* Bước 1: kiểm tra kiểu cả khi caller gọi handler trực tiếp, trước khi ánh xạ enum. */
    BankFilter filter = {0}; BankGroupPage result = {0};
    if (code == APP_OK) code = read_filter(request->payload, &filter);
    if (code == APP_OK) code = service_bank_list_groups(services, context, &filter, now, &result, error);
    json_t *items = code == APP_OK ? json_array() : NULL;
    if (code == APP_OK && !items) code = APP_INTERNAL_ERROR;
    /* Bước 2: dựng wire DTO, không trả raw struct hoặc nội dung/đáp án trong trang summary. */
    for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
        json_t *item = group_summary_json(&result.items[i]);
        /* Không trả trang thiếu nhóm vì con trỏ phân trang vẫn tính theo kết quả truy vấn gốc. */
        if (!item || json_array_append_new(items, item)) code = APP_INTERNAL_ERROR;
    }
    if (code == APP_OK) code = respond(request, now, json_pack("{s:O,s:I,s:I,s:b}", "items", items,
        "limit", (json_int_t)result.page.limit, "offset", (json_int_t)result.page.offset,
        "has_more", (int)result.has_more), out, error);
    json_decref(items); bank_group_page_free(&result);
    return bank_error(error, code);
}

/**
 * @brief Dựng danh sách lựa chọn; number_only luôn có content=null.
 * @param[in] question Giá trị câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *options_json(const BankQuestion *question)
{
    /*
     * Bước 1: Tạo mảng và duyệt từng lựa chọn của câu hỏi.
     * Bước 2: Dựng position/presentation và document hoặc null theo kiểu lựa chọn, rồi thêm vào mảng.
     * Bước 3: Dọn mảng nếu dựng hoặc thêm item lỗi; chỉ bàn giao mảng hoàn tất.
     */
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < question->option_count; ++i) {
        const QuestionOption *option = &question->options[i];
        json_t *item = json_pack("{s:I,s:s,s:o}", "position", (json_int_t)option->position,
            "presentation", option->presentation == OPTION_CONTENT ? "content" : "number_only",
            "content", option->presentation == OPTION_CONTENT ? document_json(&option->content) : json_null());
        /* Nếu một lựa chọn lỗi, bỏ cả mảng để không làm lệch vị trí đáp án đúng. */
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/**
 * @brief Dựng câu admin, gồm topic/difficulty/active và đáp án đúng, không dùng DTO bài thi.
 * @param[in] group Giá trị nhóm câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *questions_json(const BankGroupDetail *group)
{
    /*
     * Bước 1: Tạo mảng JSON và duyệt các câu hỏi trong nhóm.
     * Bước 2: Dựng metadata, prompt, target_ref_id, đáp án đúng và mảng options cho từng câu quản trị.
     * Bước 3: Thêm item vào mảng; nếu lỗi thì giảm tham chiếu mảng và trả NULL.
     */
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
        /* Hủy mảng đã dựng khi một câu hỏi thiếu dữ liệu, tránh chuyển nhóm không đầy đủ sang client. */
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/**
 * @brief Ngữ liệu giữ thứ tự position đã đọc từ DB, label null khác chuỗi rỗng.
 * @param[in] group Giá trị nhóm câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *stimuli_json(const BankGroupDetail *group)
{
    /*
     * Bước 1: Tạo mảng JSON và duyệt từng stimulus của nhóm.
     * Bước 2: Dựng position, label nullable và content document; dọn mảng nếu dựng/thêm item lỗi.
     */
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < group->stimulus_count; ++i) {
        const Stimulus *stimulus = &group->stimuli[i];
        json_t *item = json_pack("{s:I,s:o,s:o}", "position", (json_int_t)stimulus->position,
            "label", nullable_text(&stimulus->label), "content", document_json(&stimulus->content));
        /* Không bỏ qua riêng ngữ liệu lỗi vì các câu hỏi có thể tham chiếu đến nó. */
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/**
 * @brief Chỉ xuất metadata công khai của asset; không có storage_key/đường dẫn server.
 * @param[in] group Giá trị nhóm câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *assets_json(const BankGroupDetail *group)
{
    /*
     * Bước 1: Tạo mảng JSON, duyệt metadata các asset của nhóm.
     * Bước 2: Đổi kind sang image/audio, đóng gói ID, MIME, hash, kích thước và thêm vào mảng; lỗi thì
     * dọn mảng.
     */
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < group->asset_count; ++i) {
        const AssetMetadata *asset = &group->assets[i];
        json_t *item = json_pack("{s:s%,s:s,s:s%,s:s,s:I}", "id", asset->id.data, asset->id.length,
            "kind", asset->kind == ASSET_IMAGE ? "image" : "audio", "media_type", asset->media_type.data,
            asset->media_type.length, "sha256", asset->sha256, "byte_size", (json_int_t)asset->byte_size);
        /* Nếu dựng metadata lỗi thì hủy cả danh sách, không trả bản xem trước thiếu tệp. */
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/**
 * @brief Dựng đầy đủ DTO admin dùng chung cho đọc và dự trù kích thước trước khi ghi.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
json_t *bank_group_detail_json(const BankGroupDetail *value)
{
    /*
     * Bước 1: Lấy bản sao cấu trúc nông và dựng các trường metadata/readiness của nhóm.
     * Bước 2: Ghép instructions/transcript với các mảng stimuli, questions, assets thành JSON chi tiết
     * quản trị.
     */
    const BankGroupDetail result = *value;
    return json_pack("{s:I,s:o,s:o,s:o,s:b,s:b,s:b,s:o,s:o,s:o,s:o}",
        "id", (json_int_t)result.id, "instructions", document_json(&result.instructions),
        "transcript", nullable_text(&result.transcript), "difficulty", nullable_number(result.difficulty),
        "is_active", (int)result.is_active, "is_referenced", (int)result.is_referenced,
        "eligible_now", (int)result.readiness.eligible_now, "jlpt_options_valid",
        result.readiness.jlpt_options_valid.has_value ? json_boolean(result.readiness.jlpt_options_valid.value) : json_null(),
        "stimuli", stimuli_json(&result), "questions", questions_json(&result), "assets", assets_json(&result));
}

/**
 * @brief Kiểm tra toàn bộ response đọc lại với envelope hợp lệ dài nhất trước COMMIT.
 * @param[in] group Giá trị nhóm câu hỏi do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_group_readback_fits(const BankGroupDetail *group)
{
    /*
     * Bước 1: Dựng response BANK_GET_GROUP với request ID dài tối đa và server_time lớn nhất.
     * Bước 2: Encode để kiểm tra giới hạn frame; lỗi payload của DTO server được đổi thành lỗi nội bộ.
     * Bước 3: Dọn buffer encode và response tạm, trả kết quả kiểm tra kích thước.
     */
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
 * @brief Xử lý BANK_GET_GROUP, chỉ admin được nhận transcript và đáp án đúng.
 *
 * @par Luồng Client → Server — getBankGroup() → sendBankRequest() → BANK_GET_GROUP → handle_bank_get_group() → service_bank_get_group() → repo_bank_get_group_tx() → repo_bank_group_is_referenced_tx() → repo_bank_get_group_readiness_tx()
 *
 * @param[in,out] services DB/registry mượn. @param context Danh tính lấy từ phiên hiện hành.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request group_id dương, không tồn tại trả QUESTION_NOT_FOUND. @param now Unix
 *   giây.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response sở hữu JSON, không trả nhóm từng phần. @param events Giữ rỗng.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Lỗi tĩnh. @return APP_OK hoặc lỗi quyền/nhập/DB/frame.
 * @return APP_OK hoặc lỗi quyền/nhập/DB/frame.
 */
AppErrorCode handle_bank_get_group(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = prepare(request, ACTION_BANK_GET_GROUP, now, out, events, error);
    const json_t *id = code == APP_OK ? json_object_get(request->payload, "group_id") : NULL;
    /* Không chuyển ID sai kiểu hoặc ngoài miền hợp lệ xuống tầng truy vấn. */
    if (code == APP_OK && (!json_is_integer(id) || !bank_id(json_integer_value(id)))) code = APP_INVALID_PAYLOAD;
    BankGroupDetail result = {0};
    /* Bước 1: service đọc mọi thành phần trong cùng snapshot và kiểm tra admin trước khi đọc nội dung. */
    if (code == APP_OK) code = service_bank_get_group(services, context, json_integer_value(json_object_get(request->payload, "group_id")), now, &result, error);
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


/* T09.2.7: adapter ghi aggregate và media; mọi quyền/transaction vẫn ở service. */
typedef struct { BankGroupEdit edit; json_t *documents; } WireGroup;

/**
 * @brief Mượn chuỗi JSON, giữ phân biệt NULL và chuỗi rỗng trong suốt lời gọi service.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return Giá trị kiểu <code>StringView</code> tương ứng với kết quả xử lý.
 */
static StringView wire_text(const json_t *value)
{
    /*
     * Bước 1: Lấy con trỏ chuỗi JSON và độ dài byte tương ứng.
     * Bước 2: Trả StringView mượn từ JSON; vòng đời dữ liệu do JSON gốc quản lý.
     */
    return (StringView){json_string_value(value),json_string_length(value)};
}

/**
 * @brief Giữ document đã serialize trong pool sở hữu để mọi StringView sống đến hết service.
 * @param[in,out] pool Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp;
 *   hàm cập nhật phần trạng thái liên quan.
 * @param[in] document Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận chuỗi mượn gồm địa chỉ và số byte nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode wire_document(json_t *pool,const json_t *document,StringView *out)
{
    /*
     * Bước 1: Serialize document dạng compact rồi tạo JSON string sở hữu bản sao; free buffer
     * serialize.
     * Bước 2: Gán StringView từ chuỗi vừa tạo và chuyển quyền giữ chuỗi cho pool qua append_new; trả
     * lỗi nếu thêm thất bại.
     */
    char *encoded=json_dumps(document,JSON_COMPACT);
    /* Nếu tuần tự hóa tài liệu thất bại, không tạo StringView trỏ vào bộ đệm rỗng. */
    if (!encoded) return APP_INTERNAL_ERROR;
    json_t *text=json_string(encoded); free(encoded);
    if (!text) return APP_INTERNAL_ERROR;
    *out=wire_text(text);
    return json_array_append_new(pool,text) ? APP_INTERNAL_ERROR : APP_OK;
}

/**
 * @brief Chuyển payload đã qua validator T03 thành input borrowed; bên gọi luôn dọn edit/pool.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode wire_group(const json_t *value,WireGroup *out)
{
    BankGroupEdit *edit=&out->edit; const json_t *stimuli=json_object_get(value,"stimuli"), *questions=json_object_get(value,"questions");
    size_t ns=json_array_size(stimuli), nq=json_array_size(questions), no=0;
    for (size_t i=0;i<nq;++i) no+=json_array_size(json_object_get(json_array_get(questions,i),"options"));
    out->documents=json_array();
    edit->stimuli=ns?calloc(ns,sizeof *edit->stimuli):NULL;
    edit->questions=nq?calloc(nq,sizeof *edit->questions):NULL;
    edit->options=no?calloc(no,sizeof *edit->options):NULL;
    /* Dừng nếu thiếu một trong các vùng nhớ. Bên gọi sẽ dọn cả phần đã cấp thành công. */
    if (!out->documents || (ns&&!edit->stimuli) || (nq&&!edit->questions) || (no&&!edit->options)) return APP_INTERNAL_ERROR;
    edit->input=(BankGroupInput){.stimuli=edit->stimuli,.stimulus_count=ns,.questions=edit->questions,.question_count=nq,
        .transcript=wire_text(json_object_get(value,"transcript")),.is_active=json_is_true(json_object_get(value,"is_active"))};
    const json_t *difficulty=json_object_get(value,"difficulty");
    edit->input.difficulty=(NullableInt){!json_is_null(difficulty),json_integer_value(difficulty)};
    AppErrorCode code=wire_document(out->documents,json_object_get(value,"instructions"),&edit->input.instructions_json);
    /* Bước 1: giữ nguyên position client; chuẩn hóa dữ liệu v6 cũ thuộc UI khi chuẩn bị biên tập. */
    for (size_t i=0;code==APP_OK&&i<ns;++i) {
        const json_t *item=json_array_get(stimuli,i); BankStimulusInput *target=&edit->stimuli[i];
        target->position=json_integer_value(json_object_get(item,"position")); target->label=wire_text(json_object_get(item,"label"));
        code=wire_document(out->documents,json_object_get(item,"content"),&target->content_json);
    }
    /* Bước 2: mảng options liên tục, các chuỗi khác mượn trực tiếp payload request. */
    size_t offset=0;
    for (size_t i=0;code==APP_OK&&i<nq;++i) {
        const json_t *item=json_array_get(questions,i), *options=json_object_get(item,"options");
        BankQuestionInput *target=&edit->questions[i];
        target->position=json_integer_value(json_object_get(item,"position")); target->topic_id=json_integer_value(json_object_get(item,"topic_id"));
        target->difficulty=json_integer_value(json_object_get(item,"difficulty"));
        target->correct_option_position=json_integer_value(json_object_get(item,"correct_option_position"));
        target->is_active=json_is_true(json_object_get(item,"is_active")); target->target_ref_id=wire_text(json_object_get(item,"target_ref_id"));
        const char *level=json_string_value(json_object_get(item,"jlpt_level")), *type=json_string_value(json_object_get(item,"question_type"));
        if (level) for (int j=1;j<=5;++j) if (!strcmp(level,bank_levels[j])) target->jlpt_level=(JlptLevel)j;
        if (type) for (int j=QUESTION_KANJI_READING;j<=QUESTION_LISTENING_INTEGRATED;++j)
            if (!strcmp(type,question_type_string((QuestionType)j))) target->question_type=(QuestionType)j;
        code=wire_document(out->documents,json_object_get(item,"prompt"),&target->prompt_json);
        target->options=edit->options?edit->options+offset:NULL; target->option_count=json_array_size(options);
        for (size_t j=0;code==APP_OK&&j<target->option_count;++j) {
            const json_t *option=json_array_get(options,j); BankOptionInput *dest=&edit->options[offset+j];
            dest->position=json_integer_value(json_object_get(option,"position"));
            dest->presentation=!strcmp(json_string_value(json_object_get(option,"presentation")),"content")?OPTION_CONTENT:OPTION_NUMBER_ONLY;
            if (dest->presentation==OPTION_CONTENT) code=wire_document(out->documents,json_object_get(option,"content"),&dest->content_json);
        }
        offset+=target->option_count;
    }
    return code;
}

/**
 * @brief Ghi nhóm qua service hiện có; response chỉ công bố ID/phiên bản sau COMMIT.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode write_group(ServiceContext *services,const RequestContext *context,const ProtocolRequest *request,
    int64_t now,ProtocolAction action,ProtocolResponse *out,EventBatch *events,AppError *error)
{
    /*
     * Bước 1: Kiểm tra envelope/payload, parse group thành WireGroup cùng pool document.
     * Bước 2: Chọn service_bank_create_group hoặc service_bank_update_group theo action, chuyển group_id khi cập nhật.
     * Bước 3: Nếu thành công, dựng kết quả phiên bản; luôn dọn edit và pool JSON trước khi trả.
     */
    AppErrorCode code=prepare(request,action,now,out,events,error);
    if (code==APP_OK) code=protocol_validate_request_payload(action,request->payload);
    WireGroup parsed={0}; BankWriteResult result={0};
    if (code==APP_OK) code=wire_group(json_object_get(request->payload,"group"),&parsed);
    if (code==APP_OK) {
        if (action==ACTION_BANK_CREATE_GROUP) code=service_bank_create_group(services,context,&parsed.edit.input,now,&result,error);
        else code=service_bank_update_group(services,context,json_integer_value(json_object_get(request->payload,"group_id")),&parsed.edit.input,now,&result,error);
    }
    if (code==APP_OK) code=respond(request,now,json_pack("{s:I,s:o,s:b}","group_id",(json_int_t)result.group_id,
        "previous_group_id",nullable_number(result.previous_group_id),"created_version",(int)result.created_version),out,error);
    /* Dọn cả tài liệu JSON và cấu trúc chỉnh sửa kể cả khi chỉ phân tích được một phần nhóm. */
    bank_group_edit_free(&parsed.edit); json_decref(parsed.documents); return bank_error(error,code);
}

/**
 * @brief Adapter tạo nhóm admin, gồm nội dung/câu/options trong cùng transaction của service.
 *
 * @par Luồng Client → Server — createBankGroup() → sendBankRequest() → BANK_CREATE_GROUP → handle_bank_create_group() → service_bank_create_group() → repo_bank_create_group_tx() → repo_bank_get_group_tx()
 *
 * Hai hàm write_group() trong bank_handler.c và bank_service.c lần lượt đọc và ghi nhóm.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_create_group(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Chọn ACTION_BANK_CREATE_GROUP cho luồng ghi nhóm dùng chung.
     * Bước 2: Chuyển toàn bộ context/request/đầu ra cho write_group và trả mã xử lý.
     */
    return write_group(s,c,r,n,ACTION_BANK_CREATE_GROUP,o,e,x);
}
/**
 * @brief Adapter sửa nhóm; service giữ nguyên snapshot và tạo phiên bản khi đã tham chiếu.
 *
 * @par Luồng Client → Server — updateBankGroup() → sendBankRequest() → BANK_UPDATE_GROUP → handle_bank_update_group() → service_bank_update_group() → repo_bank_group_is_referenced_tx()
 *
 * Hai hàm write_group() trong bank_handler.c và bank_service.c lần lượt đọc và ghi nhóm.
 * Sửa tại chỗ → repo_bank_update_group_metadata_tx() → repo_bank_update_group_replace_children_tx().
 * Đã được tham chiếu → repo_bank_create_group_tx() tạo phiên bản mới và service tắt bản cũ.
 * Cả hai nhánh đều đọc lại bằng repo_bank_get_group_tx().
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_update_group(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Chọn ACTION_BANK_UPDATE_GROUP cho luồng ghi nhóm dùng chung.
     * Bước 2: Chuyển toàn bộ context/request/đầu ra cho write_group và trả mã xử lý.
     */
    return write_group(s,c,r,n,ACTION_BANK_UPDATE_GROUP,o,e,x);
}

/**
 * @brief Đổi cờ qua service readiness/frame hiện có, không áp lại quy tắc biên tập lên nhóm
 *   cũ.
 *
 * @par Luồng Client → Server — setBankGroupActive() → sendBankRequest() → BANK_SET_GROUP_ACTIVE → handle_bank_set_group_active() → service_bank_set_group_active() → repo_bank_set_group_active_tx() → repo_bank_get_group_summary_tx() → repo_bank_get_group_readiness_tx()
 *
 * Khi bật nhóm, service còn gọi repo_bank_group_public_fits_tx() để kiểm tra kích thước.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_set_group_active(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Kiểm tra envelope và payload, đọc group_id cùng is_active.
     * Bước 2: Gọi service_bank_set_group_active; thành công thì trả group summary trong response, sau đó trả
     * mã lỗi.
     */
    AppErrorCode code=prepare(r,ACTION_BANK_SET_GROUP_ACTIVE,n,o,e,x); BankGroupSummary result={0};
    if (code==APP_OK) code=protocol_validate_request_payload(r->action,r->payload);
    if (code==APP_OK) code=service_bank_set_group_active(s,c,json_integer_value(json_object_get(r->payload,"group_id")),json_is_true(json_object_get(r->payload,"is_active")),n,&result,x);
    if (code==APP_OK) code=respond(r,n,json_pack("{s:o}","group",group_summary_json(&result)),o,x);
    return bank_error(x,code);
}

/**
 * @brief Dựng metadata công khai của phiên bản media, không xuất storage_key.
 * @param[in] asset Giá trị tệp media do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *asset_json(const AssetMetadata *asset)
{
    /*
     * Bước 1: Đổi kind của AssetMetadata sang image/audio và lấy các chuỗi theo độ dài.
     * Bước 2: Dựng JSON gồm ID, MIME, SHA-256 và byte_size cho phản hồi quản trị.
     */
    return json_pack("{s:s%,s:s,s:s%,s:s,s:I}","id",asset->id.data,asset->id.length,"kind",asset->kind==ASSET_IMAGE?"image":"audio",
    "media_type",asset->media_type.data,asset->media_type.length,"sha256",asset->sha256,"byte_size",(json_int_t)asset->byte_size);
}

/**
 * @brief Danh sách media có thể ngắn hơn limit để vừa frame; giữ has_more của service.
 *
 * @par Luồng Client → Server — listBankAssets() → sendBankRequest() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 * @par Luồng Client → Server — previewBankAsset() → previewAsset() → previewBankMedia() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_bank_list_assets(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Kiểm tra request/payload, đọc phân trang rồi gọi service_bank_list_assets.
     * Bước 2: Chuyển từng metadata sang JSON và dựng response items/limit/offset/has_more.
     * Bước 3: Dọn mảng JSON và BankAssetPage ở mọi đường trả kết quả.
     */
    AppErrorCode code=prepare(r,ACTION_BANK_LIST_ASSETS,n,o,e,x); Pagination page={0}; BankAssetPage result={0}; json_t *items=NULL;
    if (code==APP_OK) code=protocol_validate_request_payload(r->action,r->payload);
    if (code==APP_OK) code=read_page(r->payload,&page);
    if (code==APP_OK) code=service_bank_list_assets(s,c,&page,n,&result,x);
    if (code==APP_OK) { items=json_array(); if (!items) code=APP_INTERNAL_ERROR; }
    for (size_t i=0;code==APP_OK&&i<result.count;++i) {
        /* Lỗi tạo một mục sẽ chặn phản hồi thành công, tránh làm mất liên kết giữa trang và số tệp. */
        json_t *item=asset_json(&result.items[i]); if (!item||json_array_append_new(items,item)) code=APP_INTERNAL_ERROR;
    }
    if (code==APP_OK) code=respond(r,n,json_pack("{s:O,s:I,s:I,s:b}","items",items,"limit",(json_int_t)result.page.limit,
        "offset",(json_int_t)result.page.offset,"has_more",(int)result.has_more),o,x);
    json_decref(items); bank_asset_page_free(&result); return bank_error(x,code);
}

/**
 * @brief Đọc chunk preview admin qua helper file hiện có, mặc định 49152 byte chỉ khi omit.
 *
 * @par Luồng Client → Server — previewBankAsset() → previewAsset() → previewBankMedia() → BANK_GET_ASSET_CHUNK → handle_bank_get_asset_chunk() → service_bank_get_asset_chunk() → repo_bank_find_asset_tx() → asset_read_chunk()
 *
 * Repository đọc metadata từ SQLite. asset_read_chunk() đọc dữ liệu từ tệp.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_get_asset_chunk(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Kiểm tra envelope/payload, đọc asset_id, offset và length mặc định nếu vắng.
     * Bước 2: Gọi service đọc chunk, dựng response có Base64, kích thước và eof khi thành công.
     * Bước 3: Dọn BankAssetChunk tạm và trả mã xử lý.
     */
    AppErrorCode code=prepare(r,ACTION_BANK_GET_ASSET_CHUNK,n,o,e,x); BankAssetChunk result={0};
    if (code==APP_OK) code=protocol_validate_request_payload(r->action,r->payload);
    if (code==APP_OK) {
        const json_t *length=json_object_get(r->payload,"length");
        BankAssetChunkInput input={wire_text(json_object_get(r->payload,"asset_id")),json_integer_value(json_object_get(r->payload,"offset")),length?json_integer_value(length):NQ_MAX_ASSET_CHUNK_BYTES};
        code=service_bank_get_asset_chunk(s,c,&input,n,&result,x);
    }
    if (code==APP_OK) code=respond(r,n,json_pack("{s:s%,s:I,s:I,s:s%,s:b}","asset_id",result.asset_id.data,result.asset_id.length,
        "offset",(json_int_t)result.offset,"byte_size",(json_int_t)result.byte_size,
        "data_base64",result.data_base64.data,result.data_base64.length,"eof",(int)result.eof),o,x);
    /* Giải phóng cả dữ liệu base64 khi tạo phản hồi thất bại, không chỉ ở nhánh thành công. */
    bank_asset_chunk_free(&result); return bank_error(x,code);
}

/**
 * @brief Điều phối 4 lệnh upload, chỉ CHUNK giải mã base64; bytes không được lưu dưới dạng
 *   JSON.
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode upload_handler(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,
    ProtocolAction action,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Kiểm tra envelope và payload theo action upload.
     * Bước 2: BEGIN đọc metadata để mở upload; FINISH/ABORT dùng upload_id; CHUNK giải mã Base64 rồi
     * chuyển offset/byte cho service.
     * Bước 3: Dựng payload trạng thái upload, metadata asset hoặc object rỗng theo action đã xử lý.
     * Bước 4: Luôn dọn BankUploadState và AssetMetadata tạm trước khi trả mã lỗi.
     */
    AppErrorCode code=prepare(r,action,n,o,e,x); BankUploadState state={0}; AssetMetadata asset={0};
    if (code==APP_OK) code=protocol_validate_request_payload(action,r->payload);
    if (code==APP_OK && action==ACTION_BANK_UPLOAD_BEGIN) {
        BankUploadInput input={.kind=!strcmp(json_string_value(json_object_get(r->payload,"kind")),"image")?ASSET_IMAGE:ASSET_AUDIO,
            .media_type=wire_text(json_object_get(r->payload,"media_type")),.byte_size=json_integer_value(json_object_get(r->payload,"byte_size"))};
        code=service_bank_upload_begin(s,c,s->bank_uploads,&input,n,&state,x);
    } else if (code==APP_OK) {
        StringView id=wire_text(json_object_get(r->payload,"upload_id"));
        if (action==ACTION_BANK_UPLOAD_FINISH) code=service_bank_upload_finish(s,c,s->bank_uploads,id,n,&asset,x);
        else if (action==ACTION_BANK_UPLOAD_ABORT) code=service_bank_upload_abort(s,c,s->bank_uploads,id,n,x);
        else {
            unsigned char bytes[NQ_MAX_ASSET_CHUNK_BYTES]; size_t length=0; StringView encoded=wire_text(json_object_get(r->payload,"data_base64"));
            /* Base64 sai hoặc giải mã ra 0 byte thì từ chối ngay, không gọi service ghi tệp. */
            if (sodium_base642bin(bytes,sizeof bytes,encoded.data,encoded.length,NULL,&length,NULL,sodium_base64_VARIANT_ORIGINAL)||!length) code=APP_INVALID_PAYLOAD;
            else code=service_bank_upload_chunk(s,c,s->bank_uploads,id,json_integer_value(json_object_get(r->payload,"offset")),bytes,length,n,&state,x);
        }
    }
    if (code==APP_OK) {
        json_t *payload=action==ACTION_BANK_UPLOAD_ABORT?json_object():action==ACTION_BANK_UPLOAD_FINISH?json_pack("{s:o}","asset",asset_json(&asset)):
            json_pack("{s:s%,s:I,s:I,s:I}","upload_id",state.upload_id.data,state.upload_id.length,"next_offset",(json_int_t)state.next_offset,
                "byte_size",(json_int_t)state.byte_size,"expires_at",(json_int_t)state.expires_at);
        code=respond(r,n,payload,o,x);
    }
    /* Dọn cả hai loại kết quả tạm vì nhánh lỗi có thể xảy ra sau khi service đã cấp bộ nhớ. */
    bank_upload_state_free(&state); asset_metadata_free(&asset); return bank_error(x,code);
}
/**
 * @brief Adapter BEGIN upload admin.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_BEGIN → handle_bank_upload_begin() → upload_handler() → service_bank_upload_begin() → open_upload()
 *
 * Mở tệp tạm sau khi xác minh phiên admin. Metadata được ghi ở BANK_UPLOAD_FINISH.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_upload_begin(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Chọn ACTION_BANK_UPLOAD_BEGIN để mở lượt tải lên.
     * Bước 2: Ủy quyền parse, service và dựng response cho upload_handler, trả nguyên kết quả.
     */
    return upload_handler(s,c,r,n,ACTION_BANK_UPLOAD_BEGIN,o,e,x);
}
/**
 * @brief Adapter CHUNK upload admin.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_CHUNK → handle_bank_upload_chunk() → upload_handler() → service_bank_upload_chunk() → find_upload() → pwrite()
 *
 * Ghi từng phần vào tệp tạm sau khi kiểm tra phiên, chủ tải lên và offset.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_upload_chunk(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Chọn ACTION_BANK_UPLOAD_CHUNK để ghi tiếp dữ liệu tải lên.
     * Bước 2: Ủy quyền parse, service và dựng response cho upload_handler, trả nguyên kết quả.
     */
    return upload_handler(s,c,r,n,ACTION_BANK_UPLOAD_CHUNK,o,e,x);
}
/**
 * @brief Adapter FINISH upload admin.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_FINISH → handle_bank_upload_finish() → upload_handler() → service_bank_upload_finish() → inspect_file() → publish_file() → repo_bank_insert_asset_tx() → repo_bank_find_asset_tx()
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_upload_finish(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Chọn ACTION_BANK_UPLOAD_FINISH để hoàn tất tệp và metadata.
     * Bước 2: Ủy quyền parse, service và dựng response cho upload_handler, trả nguyên kết quả.
     */
    return upload_handler(s,c,r,n,ACTION_BANK_UPLOAD_FINISH,o,e,x);
}
/**
 * @brief Adapter ABORT upload admin.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_ABORT → handle_bank_upload_abort() → upload_handler() → service_bank_upload_abort() → find_upload() → unlink_owned() → release_upload()
 *
 * Hủy tệp tạm và giải phóng lượt tải sau khi kiểm tra phiên và quyền sở hữu.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_upload_abort(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /*
     * Bước 1: Chọn ACTION_BANK_UPLOAD_ABORT để hủy lượt tải lên.
     * Bước 2: Ủy quyền parse, service và dựng response cho upload_handler, trả nguyên kết quả.
     */
    return upload_handler(s,c,r,n,ACTION_BANK_UPLOAD_ABORT,o,e,x);
}
