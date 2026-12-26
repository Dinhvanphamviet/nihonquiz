/*
 * Tệp: answer_reader_handler.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Adapter GET_EXAM_ANSWERS, áp mặc định phân trang và dựng response chỉ có lựa chọn cá nhân.
 */
#include "answer_reader_internal.h"

/**
 * @brief Dựng JSON sở hữu mới; vị trí chưa có lựa chọn không được thêm placeholder.
 * @param[in] page Trang đáp án đã lưu và mốc đọc tiếp do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *page_json(const AnswerPage *page)
{
    /*
     * Bước 1: Tạo mảng items và thêm từng cặp vị trí câu hỏi/lựa chọn đã lưu; dọn mảng nếu thêm lỗi.
     * Bước 2: Đổi cursor tùy chọn sang số hoặc null, đóng gói cùng exam_id, revision và tổng đáp án.
     */
    json_t *items = json_array();
    /* Hết bộ nhớ khi dựng mảng thì báo thất bại, không trả danh sách trống như thể chưa có đáp án. */
    if (!items) return NULL;
    for (size_t i = 0; i < page->count; ++i) {
        const SavedAnswer *item = &page->items[i];
        if (json_array_append_new(items, json_pack("{s:I,s:I}", "position", (json_int_t)item->position,
            "selected_option_position", (json_int_t)item->selected_option_position))) { json_decref(items); return NULL; }
    }
    json_t *cursor = page->next_after_position.has_value ? json_integer(page->next_after_position.value) : json_null();
    return json_pack("{s:I,s:I,s:I,s:o,s:o}", "exam_id", (json_int_t)page->exam_id,
        "answers_revision", (json_int_t)page->answers_revision, "answer_count", (json_int_t)page->answer_count,
        "items", items, "next_after_position", cursor);
}

/**
 * @brief Nhận request đã parse envelope, kiểm payload rồi đọc trang; router/net của Quân dựng
 *   response lỗi/phát event.
 *
 * @par Luồng Client → Server — getExamAnswers() → sendExamRequest() → GET_EXAM_ANSWERS → handle_get_exam_answers() → service_get_exam_answers() → repo_get_exam_answers_tx()
 *
 * Nếu quá hạn, service gọi exam_finalize_due_tx() rồi đọc lại trong giao dịch mới.
 *
 * @param[in,out] services DB/phiên mượn. @param context Kết nối hiện hành, không lấy user_id
 *   từ payload.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Action GET_EXAM_ANSWERS, payload mượn; cursor mặc định 0, limit mặc định
 *   100 khi omit.
 * @param[in] now Unix giây. @param out Response sở hữu sau thành công, free bằng
 *   protocol_response_free.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Batch rỗng đầu vào, nhận sự kiện timeout đã commit kể cả khi bước
 *   đọc/encode sau đó lỗi.
 * @param[out] error Lỗi tĩnh; ANSWERS_CHANGED giữ details revision qua AppError.
 * @return APP_OK hoặc lỗi kiểu dữ liệu/quyền/revision/DB/cấp phát.
 */
AppErrorCode handle_get_exam_answers(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    if (!request || !out || request->action != ACTION_GET_EXAM_ANSWERS)
        return answer_reader_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = protocol_validate_request_payload(request->action, request->payload);
    /* Dừng trước khi đọc các trường JSON nếu cursor hoặc revision không hợp lệ. */
    if (code != APP_OK) return answer_reader_error(error, code);
    /* Bước 1: validator giữ nguyên phân biệt omit/null/sai kiểu; chỉ trường omit được dùng mặc định. */
    json_t *cursor = json_object_get(request->payload, "after_position"), *limit = json_object_get(request->payload, "limit");
    AnswerPageInput input = {json_integer_value(json_object_get(request->payload, "exam_id")),
        json_integer_value(json_object_get(request->payload, "answers_revision")),
        cursor ? json_integer_value(cursor) : 0, limit ? json_integer_value(limit) : 100};
    AnswerPage page = {0};
    code = service_get_exam_answers(services, context, &input, now, &page, events, error);
    /* Bước 2: payload chỉ có số nguyên/100 lựa chọn, luôn nhỏ hơn frame 1 MiB; codec vẫn kiểm tra lần cuối. */
    /* Khi đáp án đã đổi, giữ thông tin revision trong lỗi của service để client tải lại đúng phiên bản. */
    if (code == APP_OK) {
        json_t *payload = page_json(&page);
        code = payload ? protocol_build_success(request, payload, now, out, error) : answer_reader_error(error, APP_INTERNAL_ERROR);
        /* Payload do server dựng, envelope đã parse: validator JSON có thể báo INVALID_PAYLOAD khi thiếu bộ nhớ. */
        if (code == APP_INVALID_PAYLOAD) code = answer_reader_error(error, APP_INTERNAL_ERROR);
        json_decref(payload);
    }
    answer_page_free(&page);
    return code;
}
