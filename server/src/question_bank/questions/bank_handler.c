/* Handler quản lý câu hỏi, danh mục và phân loại. */
#include "../bank_internal.h"
#include <string.h>
#include <stdlib.h>


/**
 * @brief Xử lý BANK_LIST_TOPICS: đọc phân trang, gọi service lấy chủ đề dành cho admin và trả danh sách JSON
 *   theo ID giảm dần.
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
    AppErrorCode code = bank_handler_prepare(request, ACTION_BANK_LIST_TOPICS, now, out, events, error);
    Pagination page = {0}; TopicPage result = {0};
    if (code == APP_OK) code = bank_handler_read_page(request->payload, &page);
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
    if (code == APP_OK) code = bank_handler_respond(request, now, bank_handler_page_json(items, page, result.has_more), out, error);
    json_decref(items);
    topic_page_free(&result);
    return bank_error(error, code);
}


/**
 * @brief Xử lý BANK_GET_TYPE_CATALOG để trả các dạng câu JLPT, nhóm kỹ năng, số lựa chọn chuẩn và các trình
 *   độ được phép của từng dạng.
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
    AppErrorCode code = bank_handler_prepare(request, ACTION_BANK_GET_TYPE_CATALOG, now, out, events, error);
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
            json_t *item = code == APP_OK ? json_pack("{s:s,s:s,s:I,s:I,s:O}",
                "code", question_type_string(type->code), "category", bank_categories[type->category],
                "position", (json_int_t)type->position, "option_count", (json_int_t)type->option_count,
                "levels", levels) : NULL;
            json_decref(levels);
            if (!item || json_array_append_new(items, item)) code = APP_INTERNAL_ERROR;
        }
    }
    /* Bước 3: response sao chép JSON; mọi nhánh đều giải phóng catalog và cây tạm. */
    if (code == APP_OK) code = bank_handler_respond(request, now, json_pack("{s:O}", "items", items), out, error);
    json_decref(items);
    bank_type_catalog_free(&result);
    return bank_error(error, code);
}


/**
 * @brief Chuyển NullableInt thành số nguyên JSON khi có giá trị, ngược lại trả JSON null.
 * @param[in] value Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *nullable_number(NullableInt value)
{
    /* Bước 1: Kiểm tra cờ has_value của NullableInt. Đổi thành JSON integer khi có số, nếu không thành JSON null. */
    return value.has_value ? json_integer(value.value) : json_null();
}


/**
 * @brief Chuyển OwnedString thành chuỗi JSON hoặc JSON null, giữ khác biệt giữa chuỗi rỗng và không có chuỗi.
 * @param[in] text Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *nullable_text(const OwnedString *text)
{
    /* Bước 1: Kiểm tra OwnedString có con trỏ dữ liệu hay không. Tạo JSON string theo đúng độ dài hoặc JSON null khi không có dữ liệu. */
    return text->data ? json_stringn(text->data, text->length) : json_null();
}


/**
 * @brief Phân tích chuỗi JSON nội dung đã đọc từ database thành cây JSON để đưa vào phản hồi câu hỏi.
 * @param[in] document Giá trị nội dung có cấu trúc do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *document_json(const ContentDocument *document)
{
    /* Bước 1: Parse đúng số byte document đã lưu bằng json_loadb với JSON_REJECT_DUPLICATES. Trả cây JSON mới hoặc NULL để caller nhận biết lỗi parse/cấp phát. */
    return json_loadb(document->json.data, document->json.length, JSON_REJECT_DUPLICATES, NULL);
}


/**
 * @brief Dựng JSON tóm tắt câu hỏi từ DTO; eligible_now luôn là boolean, còn jlpt_options_valid có thể là
 *   boolean hoặc null.
 * @param[in] entry Giá trị câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *question_summary_json(const BankQuestionSummary *entry)
{
    /* Bước 1: Đổi các giá trị tùy chọn difficulty/question_difficulty và readiness sang JSON tương ứng. Đóng gói ID, trạng thái active/referenced và các cờ đủ điều kiện vào summary. */
    return json_pack("{s:I,s:o,s:o,s:b,s:b,s:b,s:o}", "id", (json_int_t)entry->id,
        "difficulty", nullable_number(entry->difficulty),
        "question_difficulty", nullable_number(entry->question_difficulty),
        "is_active", (int)entry->is_active, "is_referenced", (int)entry->is_referenced,
        "eligible_now", (int)entry->readiness.eligible_now, "jlpt_options_valid",
        entry->readiness.jlpt_options_valid.has_value ? json_boolean(entry->readiness.jlpt_options_valid.value) : json_null());
}


/**
 * @brief Đọc và kiểm tra các bộ lọc câu hỏi từ payload JSON để tạo BankFilter; giữ khác biệt giữa bỏ lọc và
 *   lọc trình độ/dạng câu chưa được gắn.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_filter(const json_t *payload, BankFilter *out)
{
    /* Bước 1: Đọc phân trang; kiểm tra kiểu và miền của các bộ lọc câu hỏi. */
    AppErrorCode code = protocol_validate_request_payload(ACTION_BANK_LIST_QUESTIONS, payload);
    if (code != APP_OK) return code;
    code = bank_handler_read_page(payload, &out->page);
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
 * @brief Xử lý BANK_LIST_QUESTIONS: đọc bộ lọc, gọi service lấy trang câu hỏi và trả summary, bao gồm câu
 *   nháp hoặc đã tắt nếu bộ lọc cho phép.
 *
 * @par Luồng Client → Server — listBankQuestions() → sendBankRequest() → BANK_LIST_QUESTIONS → handle_bank_list_questions() → service_bank_list_questions() → repo_bank_list_questions_tx() → repo_bank_get_question_readiness_tx()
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
AppErrorCode handle_bank_list_questions(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = bank_handler_prepare(request, ACTION_BANK_LIST_QUESTIONS, now, out, events, error);
    /* Bước 1: kiểm tra kiểu cả khi caller gọi handler trực tiếp, trước khi ánh xạ enum. */
    BankFilter filter = {0}; BankQuestionPage result = {0};
    if (code == APP_OK) code = read_filter(request->payload, &filter);
    if (code == APP_OK) code = service_bank_list_questions(services, context, &filter, now, &result, error);
    json_t *items = code == APP_OK ? json_array() : NULL;
    if (code == APP_OK && !items) code = APP_INTERNAL_ERROR;
    /* Bước 2: dựng wire DTO, không trả raw struct hoặc nội dung/đáp án trong trang summary. */
    for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
        json_t *item = question_summary_json(&result.items[i]);
        /* Không trả trang thiếu câu hỏi vì con trỏ phân trang vẫn tính theo kết quả truy vấn gốc. */
        if (!item || json_array_append_new(items, item)) code = APP_INTERNAL_ERROR;
    }
    if (code == APP_OK) code = bank_handler_respond(request, now, bank_handler_page_json(items, result.page, result.has_more), out, error);
    json_decref(items); bank_question_page_free(&result);
    return bank_error(error, code);
}


/**
 * @brief Chuyển các lựa chọn của câu hỏi thành mảng JSON; lựa chọn number_only được trả với content=null.
 * @param[in] question Giá trị câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *options_json(const BankQuestion *question)
{
    /* Bước 1: Tạo mảng và duyệt từng lựa chọn của câu hỏi. */
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < question->option_count; ++i) {
        /* Bước 2: Dựng position/presentation và document hoặc null theo kiểu lựa chọn, rồi thêm vào mảng. */
        const QuestionOption *option = &question->options[i];
        json_t *item = json_pack("{s:I,s:s,s:o}", "position", (json_int_t)option->position,
            "presentation", option->presentation == OPTION_CONTENT ? "content" : "number_only",
            "content", option->presentation == OPTION_CONTENT ? document_json(&option->content) : json_null());
        /* Nếu một lựa chọn lỗi, bỏ cả mảng để không làm lệch vị trí đáp án đúng. */
        /* Bước 3: Dọn mảng nếu dựng hoặc thêm item lỗi; chỉ bàn giao mảng hoàn tất. */
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}


/**
 * @brief Chuyển ngữ liệu đính kèm thành mảng JSON gồm vị trí, nhãn và nội dung, giữ thứ tự đã được repository
 *   đọc.
 * @param[in] entry Giá trị câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *stimuli_json(const BankEntryDetail *entry)
{
    /* Bước 1: Tạo mảng JSON và duyệt từng stimulus của câu hỏi. */
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < entry->stimulus_count; ++i) {
        /* Bước 2: Dựng position, label nullable và content document; dọn mảng nếu dựng/thêm item lỗi. */
        const Stimulus *stimulus = &entry->stimuli[i];
        json_t *item = json_pack("{s:I,s:o,s:o}", "position", (json_int_t)stimulus->position,
            "label", nullable_text(&stimulus->label), "content", document_json(&stimulus->content));
        /* Không bỏ qua riêng ngữ liệu lỗi vì các câu hỏi có thể tham chiếu đến nó. */
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}


/**
 * @brief Dựng JSON đầy đủ của câu hỏi dành cho admin, dùng để trả chi tiết và kiểm tra kích thước dữ liệu đọc
 *   lại trước commit.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
json_t *bank_entry_detail_json(const BankEntryDetail *value)
{
    if (!value->question) return NULL;
    const BankQuestion *question = value->question;
    json_t *question_value = json_pack("{s:I,s:I,s:I,s:o,s:o,s:I,s:o,s:o,s:I,s:b,s:o}",
        "id", (json_int_t)question->id, "position", (json_int_t)question->position,
        "topic_id", (json_int_t)question->topic_id, "jlpt_level",
        question->jlpt_level == LEVEL_NONE ? json_null() : json_string(bank_levels[question->jlpt_level]),
        "question_type", question->question_type == QUESTION_TYPE_NONE ? json_null() : json_string(question_type_string(question->question_type)),
        "difficulty", (json_int_t)question->difficulty,
        "prompt", document_json(&question->prompt), "target_ref_id", nullable_text(&question->target_ref_id),
        "correct_option_position", (json_int_t)question->correct_option_position, "is_active", (int)question->is_active,
        "options", options_json(question));
    /* Không gửi phần chi tiết thiếu câu khi việc dựng JSON thất bại. */
    if (!question_value) return NULL;
    return json_pack("{s:I,s:o,s:o,s:o,s:b,s:b,s:b,s:o,s:o,s:o,s:o}",
        "id", (json_int_t)value->id, "instructions", document_json(&value->instructions),
        "transcript", nullable_text(&value->transcript), "difficulty", nullable_number(value->difficulty),
        "is_active", (int)value->is_active, "is_referenced", (int)value->is_referenced,
        "eligible_now", (int)value->readiness.eligible_now, "jlpt_options_valid",
        value->readiness.jlpt_options_valid.has_value ? json_boolean(value->readiness.jlpt_options_valid.value) : json_null(),
        "stimuli", stimuli_json(value), "question", question_value, "assets", bank_handler_assets_json(value->assets, value->asset_count));
}


/**
 * @brief Kiểm tra toàn bộ chi tiết câu hỏi có vừa phản hồi BANK_GET_QUESTION với thông tin bao ngoài dài tối
 *   đa trước khi service commit dữ liệu.
 * @param[in] entry Giá trị câu hỏi do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_entry_readback_fits(const BankEntryDetail *entry)
{
    /* Bước 1: Dựng response BANK_GET_QUESTION với request ID dài tối đa và server_time lớn nhất. */
    ProtocolResponse response = {.ok=true, .server_time=NQ_MAX_SAFE_INTEGER};
    memset(response.request_id, 'x', NQ_MAX_REQUEST_ID_BYTES);
    strcpy(response.action_name, "BANK_GET_QUESTION");
    response.payload = json_pack("{s:o}", "entry", bank_entry_detail_json(entry));
    if (!response.payload) return APP_INTERNAL_ERROR;
    /* Bước 2: Encode để kiểm tra giới hạn frame; lỗi payload của DTO server được đổi thành lỗi nội bộ. */
    OwnedBytes bytes = {0};
    AppErrorCode code = protocol_response_encode(&response, &bytes, NULL);
    /* DTO do server dựng đã được kiểm tra; lỗi encode không phải lỗi input của admin. */
    if (code == APP_INVALID_PAYLOAD) code = APP_INTERNAL_ERROR;
    /* Bước 3: Dọn buffer encode và response tạm, trả kết quả kiểm tra kích thước. */
    owned_bytes_free(&bytes); protocol_response_free(&response); return code;
}


/**
 * @brief Xử lý BANK_GET_QUESTION: kiểm tra ID, gọi service đọc chi tiết dành cho admin và trả nội dung, đáp
 *   án đúng, transcript cùng metadata media.
 *
 * @par Luồng Client → Server — getBankQuestion() → sendBankRequest() → BANK_GET_QUESTION → handle_bank_get_question() → service_bank_get_question() → repo_bank_get_question_tx() → repo_bank_question_is_referenced_tx() → repo_bank_get_question_readiness_tx()
 *
 * @param[in,out] services DB/registry mượn. @param context Danh tính lấy từ phiên hiện hành.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request question_id dương, không tồn tại trả QUESTION_NOT_FOUND. @param now Unix
 *   giây.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response sở hữu JSON, không trả câu hỏi từng phần. @param events Giữ rỗng.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Lỗi tĩnh. @return APP_OK hoặc lỗi quyền/nhập/DB/frame.
 * @return APP_OK hoặc lỗi quyền/nhập/DB/frame.
 */
AppErrorCode handle_bank_get_question(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = bank_handler_prepare(request, ACTION_BANK_GET_QUESTION, now, out, events, error);
    const json_t *id = code == APP_OK ? json_object_get(request->payload, "question_id") : NULL;
    /* Không chuyển ID sai kiểu hoặc ngoài miền hợp lệ xuống tầng truy vấn. */
    if (code == APP_OK && (!json_is_integer(id) || !bank_id(json_integer_value(id)))) code = APP_INVALID_PAYLOAD;
    BankEntryDetail result = {0};
    /* Bước 1: service đọc mọi thành phần trong cùng snapshot và kiểm tra admin trước khi đọc nội dung. */
    if (code == APP_OK) code = service_bank_get_question(services, context, json_integer_value(json_object_get(request->payload, "question_id")), now, &result, error);
    /* Bước 2: ánh xạ từng trường; metadata media tách khỏi API cấp byte GET_ASSET. */
    if (code == APP_OK) {
        json_t *entry = bank_entry_detail_json(&result);
        /* Bước 3: codec đo toàn bộ envelope thật, vượt trần không để lại response thành công dở. */
        code = bank_handler_respond(request, now, json_pack("{s:o}", "entry", entry), out, error);
        if (code == APP_INVALID_PAYLOAD) code = APP_INTERNAL_ERROR;
    }
    bank_entry_detail_free(&result);
    return bank_error(error, code);
}



/* T09.2.7: adapter ghi aggregate và media; mọi quyền/transaction vẫn ở service. */
typedef struct { BankEntryEdit edit; json_t *documents; } WireEntry;




/**
 * @brief Chuyển tài liệu JSON thành chuỗi được giữ trong pool để các StringView truyền xuống service còn hiệu
 *   lực trong suốt lời gọi.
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
    /* Bước 1: Serialize document dạng compact rồi tạo JSON string sở hữu bản sao; free buffer serialize. */
    char *encoded=json_dumps(document,JSON_COMPACT);
    /* Nếu tuần tự hóa tài liệu thất bại, không tạo StringView trỏ vào bộ đệm rỗng. */
    if (!encoded) return APP_INTERNAL_ERROR;
    json_t *text=json_string(encoded); free(encoded);
    if (!text) return APP_INTERNAL_ERROR;
    /* Bước 2: Gán StringView từ chuỗi vừa tạo và chuyển quyền giữ chuỗi cho pool qua append_new; trả lỗi nếu thêm thất bại. */
    *out=bank_handler_wire_text(text);
    return json_array_append_new(pool,text) ? APP_INTERNAL_ERROR : APP_OK;
}


/**
 * @brief Chuyển JSON câu hỏi đã qua kiểm tra payload thành các struct C, cấp mảng ngữ liệu/lựa chọn và giữ
 *   chuỗi nội dung trong pool tạm.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode wire_entry(const json_t *value,WireEntry *out)
{
    BankEntryEdit *edit = &out->edit;
    const json_t *stimuli = json_object_get(value, "stimuli");
    const json_t *item = json_object_get(value, "question");
    const json_t *options = json_object_get(item, "options");
    size_t ns = json_array_size(stimuli), no = json_array_size(options);
    out->documents = json_array();
    edit->stimuli = ns ? calloc(ns, sizeof *edit->stimuli) : NULL;
    edit->question = calloc(1, sizeof *edit->question);
    edit->options = no ? calloc(no, sizeof *edit->options) : NULL;
    /* Caller dọn cả vùng đã cấp nếu một cấp phát khác thất bại. */
    if (!out->documents || !edit->question || (ns && !edit->stimuli) || (no && !edit->options))
        return APP_INTERNAL_ERROR;
    edit->input = (BankEntryInput){.stimuli=edit->stimuli,.stimulus_count=ns,.question=edit->question,
        .transcript=bank_handler_wire_text(json_object_get(value,"transcript")),.is_active=json_is_true(json_object_get(value,"is_active"))};
    const json_t *difficulty=json_object_get(value,"difficulty");
    edit->input.difficulty=(NullableInt){!json_is_null(difficulty),json_integer_value(difficulty)};
    AppErrorCode code=wire_document(out->documents,json_object_get(value,"instructions"),&edit->input.instructions_json);
    /* Bước 1: giữ nguyên position client; chuẩn hóa dữ liệu đã lưu thuộc UI khi chuẩn bị biên tập. */
    for (size_t i=0;code==APP_OK&&i<ns;++i) {
        const json_t *item=json_array_get(stimuli,i); BankStimulusInput *target=&edit->stimuli[i];
        target->position=json_integer_value(json_object_get(item,"position")); target->label=bank_handler_wire_text(json_object_get(item,"label"));
        code=wire_document(out->documents,json_object_get(item,"content"),&target->content_json);
    }
    BankQuestionInput *target = edit->question;
    target->position=json_integer_value(json_object_get(item,"position")); target->topic_id=json_integer_value(json_object_get(item,"topic_id"));
    target->difficulty=json_integer_value(json_object_get(item,"difficulty"));
    target->correct_option_position=json_integer_value(json_object_get(item,"correct_option_position"));
    target->is_active=json_is_true(json_object_get(item,"is_active")); target->target_ref_id=bank_handler_wire_text(json_object_get(item,"target_ref_id"));
    const char *level=json_string_value(json_object_get(item,"jlpt_level")), *type=json_string_value(json_object_get(item,"question_type"));
    if (level) for (int j=1;j<=5;++j) if (!strcmp(level,bank_levels[j])) target->jlpt_level=(JlptLevel)j;
    if (type) for (int j=QUESTION_KANJI_READING;j<=QUESTION_LISTENING_INTEGRATED;++j)
        if (!strcmp(type,question_type_string((QuestionType)j))) target->question_type=(QuestionType)j;
    if (code == APP_OK) code=wire_document(out->documents,json_object_get(item,"prompt"),&target->prompt_json);
    target->options=edit->options; target->option_count=no;
    for (size_t j=0;code==APP_OK&&j<target->option_count;++j) {
        const json_t *option=json_array_get(options,j); BankOptionInput *dest=&edit->options[j];
        dest->position=json_integer_value(json_object_get(option,"position"));
        dest->presentation=!strcmp(json_string_value(json_object_get(option,"presentation")),"content")?OPTION_CONTENT:OPTION_NUMBER_ONLY;
        if (dest->presentation==OPTION_CONTENT) code=wire_document(out->documents,json_object_get(option,"content"),&dest->content_json);
    }
    return code;
}


/**
 * @brief Xử lý chung request thêm/sửa câu hỏi: kiểm tra payload, chuyển JSON sang struct C, gọi service và
 *   trả ID cùng thông tin phiên bản sau khi lưu thành công.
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
static AppErrorCode write_question(ServiceContext *services,const RequestContext *context,const ProtocolRequest *request,
    int64_t now,ProtocolAction action,ProtocolResponse *out,EventBatch *events,AppError *error)
{
    /* Bước 1: Kiểm tra envelope/payload, parse câu hỏi thành WireEntry cùng pool document. */
    AppErrorCode code=bank_handler_prepare(request,action,now,out,events,error);
    if (code==APP_OK) code=protocol_validate_request_payload(action,request->payload);
    WireEntry parsed={0}; BankWriteResult result={0};
    if (code==APP_OK) code=wire_entry(json_object_get(request->payload,"entry"),&parsed);
    /* Bước 2: Chọn service_bank_create_question hoặc service_bank_update_question theo action, chuyển question_id khi cập nhật. */
    if (code==APP_OK) {
        if (action==ACTION_BANK_CREATE_QUESTION) code=service_bank_create_question(services,context,&parsed.edit.input,now,&result,error);
        else code=service_bank_update_question(services,context,json_integer_value(json_object_get(request->payload,"question_id")),&parsed.edit.input,now,&result,error);
    }
    /* Bước 3: Nếu thành công, dựng kết quả phiên bản; luôn dọn edit và pool JSON trước khi trả. */
    if (code==APP_OK) code=bank_handler_respond(request,now,json_pack("{s:I,s:o,s:b}","question_id",(json_int_t)result.question_id,
        "previous_question_id",nullable_number(result.previous_question_id),"created_version",(int)result.created_version),out,error);
    /* Dọn cả tài liệu JSON và cấu trúc chỉnh sửa kể cả khi chỉ phân tích được một phần câu hỏi. */
    bank_entry_edit_free(&parsed.edit); json_decref(parsed.documents); return bank_error(error,code);
}


/**
 * @brief Tiếp nhận BANK_CREATE_QUESTION và chuyển request vào luồng ghi chung để tạo mục câu hỏi mới cùng ngữ
 *   liệu, nội dung và lựa chọn.
 *
 * @par Luồng Client → Server — createBankQuestion() → sendBankRequest() → BANK_CREATE_QUESTION → handle_bank_create_question() → service_bank_create_question() → repo_bank_create_question_tx() → repo_bank_get_question_tx()
 *
 * Hai hàm write_question() trong bank_handler.c và bank_service.c lần lượt đọc và ghi câu hỏi.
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
AppErrorCode handle_bank_create_question(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Chọn ACTION_BANK_CREATE_QUESTION cho luồng ghi câu hỏi dùng chung. Chuyển toàn bộ context/request/đầu ra cho write_question và trả mã xử lý. */
    return write_question(s,c,r,n,ACTION_BANK_CREATE_QUESTION,o,e,x);
}

/**
 * @brief Tiếp nhận BANK_UPDATE_QUESTION và chuyển request vào luồng ghi chung để service sửa câu hiện có hoặc
 *   tạo phiên bản mới khi cần.
 *
 * @par Luồng Client → Server — updateBankQuestion() → sendBankRequest() → BANK_UPDATE_QUESTION → handle_bank_update_question() → service_bank_update_question() → repo_bank_question_is_referenced_tx()
 *
 * Hai hàm write_question() trong bank_handler.c và bank_service.c lần lượt đọc và ghi câu hỏi.
 * Sửa tại chỗ → repo_bank_update_question_tx().
 * Đã được tham chiếu → repo_bank_create_question_tx() tạo phiên bản mới và service tắt bản cũ.
 * Cả hai nhánh đều đọc lại bằng repo_bank_get_question_tx().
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
AppErrorCode handle_bank_update_question(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Chọn ACTION_BANK_UPDATE_QUESTION cho luồng ghi câu hỏi dùng chung. Chuyển toàn bộ context/request/đầu ra cho write_question và trả mã xử lý. */
    return write_question(s,c,r,n,ACTION_BANK_UPDATE_QUESTION,o,e,x);
}


/**
 * @brief Xử lý BANK_SET_QUESTION_ACTIVE: đọc ID và trạng thái yêu cầu, gọi service bật/tắt câu rồi trả
 *   summary sau khi cập nhật thành công.
 *
 * @par Luồng Client → Server — setBankQuestionActive() → sendBankRequest() → BANK_SET_QUESTION_ACTIVE → handle_bank_set_question_active() → service_bank_set_question_active() → repo_bank_set_question_active_tx() → repo_bank_get_question_summary_tx() → repo_bank_get_question_readiness_tx()
 *
 * Khi bật câu hỏi, service còn gọi repo_bank_question_public_fits_tx() để kiểm tra kích thước.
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
AppErrorCode handle_bank_set_question_active(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Kiểm tra envelope và payload, đọc question_id cùng is_active. */
    AppErrorCode code=bank_handler_prepare(r,ACTION_BANK_SET_QUESTION_ACTIVE,n,o,e,x); BankQuestionSummary result={0};
    if (code==APP_OK) code=protocol_validate_request_payload(r->action,r->payload);
    /* Bước 2: Gọi service_bank_set_question_active; thành công thì trả summary câu hỏi trong response, sau đó trả mã lỗi. */
    if (code==APP_OK) code=service_bank_set_question_active(s,c,json_integer_value(json_object_get(r->payload,"question_id")),json_is_true(json_object_get(r->payload,"is_active")),n,&result,x);
    if (code==APP_OK) code=bank_handler_respond(r,n,json_pack("{s:o}","entry",question_summary_json(&result)),o,x);
    return bank_error(x,code);
}
