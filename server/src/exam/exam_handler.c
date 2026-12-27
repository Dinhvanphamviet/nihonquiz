/**
 * @file exam_handler.c
 * @author Nguyễn Minh Quân
 * @brief Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 */

#include "exam_internal.h"
#include "router.h"

#define WIRE_INT(value) ((json_int_t)(value))

/**
 * @brief Tính hoặc chuyển có thể không có dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * exam_config_json() / exam_state_json() / page_response() → nullable().
 *
 * @par Các bước xử lý
 * Bước 1: Dựng số nguyên JSON (json_integer).
 * Bước 2: Biểu diễn trường vắng bằng JSON null (json_null).
 *
 * @param[in] value Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *nullable(NullableInt value)
{ return value.has_value ? json_integer(value.value) : json_null(); }

/**
 * @brief Tính hoặc chuyển đoạn chữ dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * question_json() / exam_config_json() / exam_state_json() → text().
 *
 * @par Các bước xử lý
 * Bước 1: Biểu diễn trường vắng bằng JSON null (json_null).
 *
 * @param[in] value Chuỗi hoặc dãy byte <code>value</code> do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *text(const char *value)
{ return value ? json_string(value) : json_null(); }

/**
 * @brief Tính hoặc chuyển thuộc quyền sở hữu dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * question_json() / item_json() → owned().
 *
 * @par Các bước xử lý
 * Bước 1: Biểu diễn trường vắng bằng JSON null (json_null).
 *
 * @param[in] value Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *owned(const OwnedString *value)
{ return value->data ? json_stringn(value->data, value->length) : json_null(); }

/**
 * @brief Tính hoặc chuyển <code>doc</code> dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * question_json() / item_json() → doc().
 *
 * @par Các bước xử lý
 * Bước 1: Biểu diễn trường vắng bằng JSON null (json_null).
 *
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *doc(const ContentDocument *value)
{ return value->json.data ? json_loadb(value->json.data, value->json.length, JSON_REJECT_DUPLICATES, NULL) : json_null(); }

/**
 * @brief Tạo dữ liệu JSON cho phần thi.
 * @par Luồng gọi
 * exam_state_json() / page_response() → section_json().
 *
 * @par Các bước xử lý
 * Bước 1: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 *
 * @param[in] part Vị trí, mã và thời lượng của một phần thi do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *section_json(const Section *part)
{
    return json_pack("{s:I,s:s,s:I,s:I}", "position", WIRE_INT(part->position),
        "section_code", exam_section_codes[part->section_code], "duration_seconds", WIRE_INT(part->duration_seconds),
        "start_offset_seconds", WIRE_INT(part->start_offset_seconds));
}

/**
 * @brief Tạo dữ liệu JSON cho câu hỏi.
 * @par Luồng gọi
 * item_json() → question_json().
 *
 * @par Các bước xử lý
 * Bước 1: Khởi tạo mảng kết quả (json_array).
 * Bước 2: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 * Bước 3: Đưa phần tử vào mảng và chuyển quyền sở hữu (json_array_append_new).
 * Bước 4: Giảm tham chiếu JSON tạm (json_decref).
 * Bước 5: Gắn trường JSON và chuyển quyền sở hữu (json_object_set_new).
 *
 * @param[in] question Giá trị câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *question_json(const ExamQuestion *question)
{
    json_t *options = json_array();
    if (!options) return NULL;
    for (size_t i = 0; i < question->option_count; ++i) {
        const QuestionOption *option = &question->options[i];
        json_t *value = json_pack("{s:I,s:s,s:o}", "position",WIRE_INT(option->position),
            "presentation",option->presentation == OPTION_NUMBER_ONLY ? "number_only" : "content",
            "content",doc(&option->content));
        if (json_array_append_new(options, value) != 0) { json_decref(options); return NULL; }
    }
    json_t *value = json_pack("{s:I,s:o,s:o,s:o,s:o,s:o}", "position",WIRE_INT(question->position),
        "jlpt_level",text(exam_levels[question->jlpt_level]),
        "question_type",text(question_type_string(question->question_type)),"prompt",doc(&question->prompt),
        "target_ref_id",owned(&question->target_ref_id),"options",options);
    if (value && question->correct_option_position &&
        (json_object_set_new(value, "correct_option_position", json_integer(WIRE_INT(question->correct_option_position))) ||
        (question->explanation.length && json_object_set_new(value, "explanation", owned(&question->explanation))))) {
        json_decref(value);
        return NULL;
    }
    return value;
}

/**
 * @brief Tạo dữ liệu JSON cho câu hỏi.
 * @par Luồng gọi
 * page_response() → item_json().
 *
 * @param[in] entry Giá trị câu hỏi do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *item_json(const ExamItem *entry)
{
    json_t *stimuli = json_array(), *assets = json_array();
    json_t *value = NULL;
    if (!stimuli || !assets) goto done;
    /* Bước 1: Sao chép ngữ liệu và metadata, loại khóa tệp nội bộ. */
    for (size_t i = 0; i < entry->stimulus_count; ++i) {
        const Stimulus *item = &entry->stimuli[i];
        if (json_array_append_new(stimuli, json_pack("{s:I,s:o,s:o}", "position",WIRE_INT(item->position),
            "label",owned(&item->label),"content",doc(&item->content))) != 0) goto done;
    }
    for (size_t i = 0; i < entry->asset_count; ++i) {
        const AssetMetadata *item = &entry->assets[i];
        if (json_array_append_new(assets, json_pack("{s:o,s:s,s:o,s:s,s:I}", "id",owned(&item->id),
            "kind",item->kind == ASSET_AUDIO ? "audio" : "image","media_type",owned(&item->media_type),
            "sha256",item->sha256,"byte_size",WIRE_INT(item->byte_size))) != 0) goto done;
    }
    /* Bước 2: Ghép ngữ liệu và metadata vào cùng câu; chỉ xuất các trường cho phép. */
    value = question_json(&entry->question);
    if (value && (json_object_set_new(value, "instructions", doc(&entry->instructions)) ||
                  json_object_set(value, "stimuli", stimuli) || json_object_set(value, "assets", assets))) {
        json_decref(value);
        value = NULL;
    }
done:
    json_decref(stimuli);
    json_decref(assets);
    return value;
}

/**
 * @brief Tạo dữ liệu JSON cho cấu hình đề.
 * @par Luồng gọi
 * exam_state_json() → exam_config_json().
 *
 * @par Các bước xử lý
 * Bước 1: Khởi tạo mảng kết quả (json_array).
 * Bước 2: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 * Bước 3: Đưa phần tử vào mảng và chuyển quyền sở hữu (json_array_append_new).
 * Bước 4: Giảm tham chiếu JSON tạm (json_decref).
 *
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
json_t *exam_config_json(const ExamConfig *config)
{
    const bool by_type = config->selection_mode == SELECT_BY_TYPE;
    json_t *quotas = by_type ? json_array() : json_pack("{s:I,s:I,s:I,s:I,s:I}",
        "1",WIRE_INT(config->difficulty_quotas[0]),"2",WIRE_INT(config->difficulty_quotas[1]),
        "3",WIRE_INT(config->difficulty_quotas[2]),"4",WIRE_INT(config->difficulty_quotas[3]),
        "5",WIRE_INT(config->difficulty_quotas[4]));
    if (!quotas) return NULL;
    for (size_t i = 0; i < config->type_quota_count; ++i) {
        const TypeQuota *q = &config->type_quotas[i];
        if (json_array_append_new(quotas, json_pack("{s:s,s:o,s:I}",
            "question_type",question_type_string(q->question_type),"difficulty",nullable(q->difficulty),
            "quantity",WIRE_INT(q->quantity))) != 0) { json_decref(quotas); return NULL; }
    }
    return json_pack("{s:s,s:s,s:o,s:o,s:o,s:o}",
        "exam_format",config->exam_format == FORMAT_JLPT ? "jlpt" : "custom",
        "selection_mode",by_type ? "by_type" : "total","topic_id",nullable(config->topic_id),
        "jlpt_level",text(exam_levels[config->jlpt_level]),"duration_seconds",nullable(config->duration_seconds),
        by_type ? "type_quotas" : "difficulty_quotas",quotas);
}

/**
 * @brief Tạo dữ liệu JSON cho trạng thái bài thi.
 * @par Luồng gọi
 * exam_started_response_fits() / handle_get_exam() → exam_state_json().
 *
 * @par Các bước xử lý
 * Bước 1: Khởi tạo mảng kết quả (json_array).
 * Bước 2: Đưa phần tử vào mảng và chuyển quyền sở hữu (json_array_append_new).
 * Bước 3: Giảm tham chiếu JSON tạm (json_decref).
 * Bước 4: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 * Bước 5: Biểu diễn trường vắng bằng JSON null (json_null).
 *
 * @param[in] state Trạng thái bài thi, phần thi và lượt của người đang làm do bên gọi cung
 *   cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
json_t *exam_state_json(const ExamState *state)
{
    static const char *const statuses[] = {"waiting","running","finished"};
    json_t *sections = json_array();
    if (!sections) return NULL;
    for (size_t i = 0; i < state->section_count; ++i)
        if (json_array_append_new(sections, section_json(&state->sections[i])) != 0) {
            json_decref(sections);
            return NULL;
        }
    const AttemptState *attempt = &state->attempt;
    return json_pack("{s:I,s:s,s:s,s:o,s:o,s:I,s:o,s:o,s:o,s:o,s:o,s:{s:I,s:o,s:o,s:I,s:I},s:o}",
        "exam_id",WIRE_INT(state->exam_id),"mode",state->mode == MODE_ROOM ? "room" : "practice",
        "status",statuses[state->status],"config",exam_config_json(&state->config),"question_count",nullable(state->question_count),
        "created_at",WIRE_INT(state->created_at),"started_at",nullable(state->started_at),
        "deadline_at",nullable(state->deadline_at),"closed_at",nullable(state->closed_at),
        "sections",sections,"current_section_position",nullable(state->current_section_position),"attempt",
        "joined_at",WIRE_INT(attempt->joined_at),"submitted_at",nullable(attempt->submitted_at),
        "submit_reason",text(exam_submit_reasons[attempt->submit_reason]),"answer_count",WIRE_INT(attempt->answer_count),
        "answers_revision",WIRE_INT(attempt->answers_revision),"result",
        state->has_result ? protocol_result_json(&state->result) : json_null());
}

/**
 * @brief Dựng phản hồi cho bài thi.
 * @par Luồng gọi
 * handle_get_exam() / page_response() / answer_response() → exam_respond().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 * Bước 2: Giảm tham chiếu JSON tạm (json_decref).
 *
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode exam_respond(const ProtocolRequest *request, json_t *payload, int64_t now,
                          ProtocolResponse *out, AppError *error)
{
    if (!payload) return exam_error(error, APP_INTERNAL_ERROR);
    AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}

/**
 * @brief Tính hoặc chuyển số nguyên dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * handle_get_exam_section() / handle_update_answer() → integer().
 *
 * @par Các bước xử lý
 * Bước 1: Đọc trường số nguyên trong payload đã được parser kiểm tra.
 * Bước 2: Trả giá trị mặc định nếu trường tùy chọn vắng mặt.
 *
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] key Chuỗi hoặc dãy byte khóa do bên gọi cung cấp.
 * @param[in] omitted Giá trị <code>omitted</code> do bên gọi truyền vào.
 * @return Giá trị số đã tính cho số nguyên.
 */
static int64_t integer(const ProtocolRequest *request, const char *key, int64_t omitted)
{
    json_t *value = json_object_get(request->payload,key);
    return value ? json_integer_value(value) : omitted;
}

/**
 * @brief Xử lý GET_EXAM: đọc trạng thái bài thi.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_get_exam() → service_exam_get_state().
 *
 * @par Các bước xử lý
 * Bước 1: Gọi service_exam_get_state() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 2: Đóng gói payload thành response giao thức (exam_respond).
 * Bước 3: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 * Bước 4: Dựng metadata bài và lượt làm (exam_state_json).
 * Bước 5: Giải phóng trạng thái bài thi tạm (exam_state_free).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_get_exam(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                            int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ExamState state = {0};
    /* Đọc trạng thái bài và lượt của người đang đăng nhập. Nội dung câu được tải ở
     * GET_EXAM_SECTION.
     */
    AppErrorCode code = service_exam_get_state(services, context, integer(request,"exam_id",0), now, &state, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:o}","exam",exam_state_json(&state)), now, out, error);
    exam_state_free(&state);
    return code;
}

/**
 * @brief Tính hoặc chuyển trang dữ liệu phản hồi dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * handle_get_exam_section() → page_response().
 *
 * @par Các bước xử lý
 * Bước 1: Khởi tạo mảng kết quả (json_array).
 * Bước 2: Đưa phần tử vào mảng và chuyển quyền sở hữu (json_array_append_new).
 * Bước 3: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 * Bước 4: Đóng gói payload thành response giao thức (exam_respond).
 * Bước 5: Giảm tham chiếu JSON tạm (json_decref).
 *
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] page Các câu thuộc một trang của phần thi do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode page_response(const ProtocolRequest *request, const QuestionPage *page, int64_t now,
                                  ProtocolResponse *out, AppError *error)
{
    json_t *items = json_array();
    AppErrorCode code = items ? APP_OK : APP_INTERNAL_ERROR;
    for (size_t i = 0; code == APP_OK && i < page->count; ++i)
        if (json_array_append_new(items, item_json(&page->items[i])) != 0) code = APP_INTERNAL_ERROR;
    for (size_t count = page->count; code == APP_OK;) {
        NullableInt next = count == page->count ? page->next_after_position
            : (NullableInt){true,page->items[count - 1].question.position};
        json_t *payload = json_pack("{s:I,s:o,s:O,s:o}", "exam_id",WIRE_INT(page->exam_id),
            "section",section_json(&page->section),"items",items,"next_after_position",nullable(next));
        ProtocolResponse response = {0};
        code = exam_respond(request, payload, now, &response, NULL);
        OwnedBytes bytes = {0};
        if (code == APP_OK) code = protocol_response_encode(&response, &bytes, NULL);
        owned_bytes_free(&bytes);
        if (code == APP_OK) { *out = response; break; }
        protocol_response_free(&response);
        if (code != APP_PAYLOAD_TOO_LARGE || count <= 1) break;
        if (json_array_remove(items, --count) != 0) { code = APP_INTERNAL_ERROR; break; }
        code = APP_OK;
    }
    json_decref(items);
    return exam_error(error, code);
}

/**
 * @brief Xử lý GET_EXAM_SECTION: đọc câu hỏi của một phần đề.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_get_exam_section() → service_exam_get_section().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_get_exam_section(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Bước 1: Nhận vị trí phần và vị trí câu cuối của trang trước. Nếu không có limit thì lấy
     * tối đa 5 câu trong lượt gọi.
     */
    QuestionPageInput in = {integer(request,"exam_id",0),integer(request,"section_position",0),
        integer(request,"after_position",0),integer(request,"limit",5),
        json_is_true(json_object_get(request->payload, "review"))};
    QuestionPage page = {0};
    /* Bước 2: Nghiệp vụ kiểm quyền để trả câu từ snapshot của lượt này. Sau đó handler đổi
     * trang C thành phản hồi giao thức.
     */
    AppErrorCode code = service_exam_get_section(services, context, &in, now, &page, events, error);
    if (code == APP_OK) code = page_response(request, &page, now, out, error);
    question_page_free(&page);
    return code;
}

/**
 * @brief Tính hoặc chuyển đáp án phản hồi dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * handle_update_answer() / handle_clear_answer() → answer_response().
 *
 * @par Các bước xử lý
 * Bước 1: Đóng gói payload thành response giao thức (exam_respond).
 * Bước 2: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 *
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] result Vị trí, lựa chọn đã lưu và phiên bản đáp án mới do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode answer_response(const ProtocolRequest *request, const AnswerMutation *result, int64_t now,
                                    ProtocolResponse *out, AppError *error)
{
    /* Trả phiên bản đáp án cùng lựa chọn đã lưu. selected_option_position trả null nếu người làm
     * vừa bỏ lựa chọn.
     */
    return exam_respond(request, json_pack("{s:I,s:I,s:o,s:I}", "exam_id",WIRE_INT(result->exam_id),
        "position",WIRE_INT(result->position),"selected_option_position",nullable(result->selected_option_position),
        "answers_revision",WIRE_INT(result->answers_revision)), now, out, error);
}

/**
 * @brief Xử lý UPDATE_ANSWER: lưu lựa chọn.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_update_answer() → service_exam_update_answer().
 *
 * @par Các bước xử lý
 * Bước 1: Gọi service_exam_update_answer() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 2: Đóng gói revision và lựa chọn đã lưu (answer_response).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_update_answer(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Client gửi mã bài, vị trí câu và vị trí phương án. Nghiệp vụ dùng phiên trên kết nối để tìm
     * chủ lượt và kiểm lựa chọn theo đúng bản đề.
     */
    AnswerUpdateInput in = {integer(request,"exam_id",0),integer(request,"position",0),integer(request,"selected_option_position",0)};
    AnswerMutation result = {0};
    AppErrorCode code = service_exam_update_answer(services, context, &in, now, &result, events, error);
    return code == APP_OK ? answer_response(request, &result, now, out, error) : code;
}

/**
 * @brief Xử lý CLEAR_ANSWER: bỏ lựa chọn.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_clear_answer() → service_exam_clear_answer().
 *
 * @par Các bước xử lý
 * Bước 1: Gọi service_exam_clear_answer() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 2: Đóng gói revision và lựa chọn đã lưu (answer_response).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_clear_answer(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Yêu cầu bỏ chọn chỉ cần mã bài và vị trí câu. Hàm lưu dùng chung nhận lựa chọn rỗng để xóa
     * đáp án.
     */
    AnswerClearInput in = {integer(request,"exam_id",0),integer(request,"position",0)};
    AnswerMutation result = {0};
    AppErrorCode code = service_exam_clear_answer(services, context, &in, now, &result, events, error);
    return code == APP_OK ? answer_response(request, &result, now, out, error) : code;
}

/**
 * @brief Xử lý SUBMIT_EXAM: nộp bài.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_submit_exam() → service_exam_submit().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_submit_exam(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    Result result = {0};
    /* Bước 1: Gọi lõi chốt lượt và đọc điểm đã tính cho người yêu cầu. */
    AppErrorCode code = service_exam_submit(services, context, integer(request,"exam_id",0), now, &result, events, error);
    /* Bước 2: Đóng gói kết quả khi nghiệp vụ thành công. Mã lỗi được gửi về tầng kết nối để dựng
     * phản hồi lỗi.
     */
    if (code == APP_OK)
        code = exam_respond(request, json_pack("{s:o}","result",protocol_result_json(&result)), now, out, error);
    result_free(&result);
    return code;
}
