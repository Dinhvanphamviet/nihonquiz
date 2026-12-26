/*
 * Tệp: history_handler.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Adapter LIST_MY_EXAMS/GET_HISTORY; không đăng ký router hoặc gửi socket.
 */
#include "history_internal.h"
#include <string.h>

/**
 * @brief Giữ timestamp chưa có giá trị ở dạng JSON null.
 * @param[in] value Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *nullable_json(NullableInt value)
{
    /*
     * Bước 1: Kiểm tra has_value của trường số tùy chọn.
     * Bước 2: Trả JSON integer nếu có giá trị, nếu không trả JSON null.
     */
    return value.has_value ? json_integer(value.value) : json_null();
}

/**
 * @brief Chỉ đưa các trường MyExamSummary của V1 ra wire.
 * @param[in] item Giá trị <code>item</code> do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *exam_json(const MyExamSummary *item)
{
    /*
     * Bước 1: Đổi mode/status sang chuỗi, mã phòng và các mốc thời gian sang JSON nullable.
     * Bước 2: Đóng gói các trường công khai của lượt thi thành đối tượng JSON và trả kết quả cấp phát.
     */
    return json_pack("{s:I,s:s,s:o,s:s,s:o,s:o,s:o}", "exam_id", (json_int_t)item->exam_id,
        "mode", history_modes[item->mode], "room_code", item->room_code.data ? json_stringn(item->room_code.data, item->room_code.length) : json_null(),
        "status", history_statuses[item->status], "started_at", nullable_json(item->started_at),
        "deadline_at", nullable_json(item->deadline_at), "submitted_at", nullable_json(item->submitted_at));
}

/**
 * @brief Dựng trang JSON sở hữu mới và dọn cây dở nếu thiếu bộ nhớ/UTF-8 không hợp lệ.
 * @param[in] exams Giá trị <code>exams</code> do bên gọi truyền vào.
 * @param[in] history Giá trị lịch sử do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *page_json(const MyExamPage *exams, const HistoryPage *history)
{
    /*
     * Bước 1: Tạo mảng JSON và chọn nguồn trang lịch sử hoặc danh sách bài thi theo tham số history.
     * Bước 2: Duyệt dữ liệu, dựng mỗi item đúng loại và thêm vào mảng; lỗi thì giảm tham chiếu mảng.
     * Bước 3: Đóng gói items cùng limit, offset và has_more của nguồn đã chọn.
     */
    json_t *items = json_array(); if (!items) return NULL;
    size_t count = history ? history->count : exams->count;
    for (size_t i = 0; i < count; ++i) {
        json_t *item = history ? protocol_result_json(&history->items[i]) : exam_json(&exams->items[i]);
        /* Một phần tử không dựng được thì hủy cả mảng để client không nhầm trang thiếu dữ liệu là trang cuối. */
        if (!item) { json_decref(items); return NULL; }
        if (json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    Pagination page = history ? history->page : exams->page;
    return json_pack("{s:o,s:I,s:I,s:b}", "items", items, "limit", (json_int_t)page.limit,
        "offset", (json_int_t)page.offset, "has_more", history ? history->has_more : exams->has_more);
}

/**
 * @brief Chuẩn hóa request đã qua validator, gọi service rồi kiểm cả envelope trước khi bàn
 *   giao response.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] history Giá trị lịch sử do bên gọi truyền vào.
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
static AppErrorCode handle_page(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                 int64_t now, bool history, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ProtocolAction action = history ? ACTION_GET_HISTORY : ACTION_LIST_MY_EXAMS;
    if (!request || !out || request->action != action) return history_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = protocol_validate_request_payload(action, request->payload);
    /* Từ chối bộ lọc sai trước khi lấy giá trị từ JSON hoặc mở giao dịch. */
    if (code != APP_OK) return history_error(error, code);
    /* Bước 1: chỉ omit dùng mặc định; null hoặc sai kiểu đã bị validator từ chối. */
    const json_t *limit = json_object_get(request->payload, "limit"), *offset = json_object_get(request->payload, "offset");
    Pagination page = {limit ? json_integer_value(limit) : 20, offset ? json_integer_value(offset) : 0};
    const json_t *filter = json_object_get(request->payload, history ? "mode" : "status");
    MyExamPage exams = {0}; HistoryPage results = {0};
    if (history) {
        HistoryFilter input = {.page = page, .has_mode = filter != NULL};
        if (filter) input.mode = strcmp(json_string_value(filter), "room") == 0 ? MODE_ROOM : MODE_PRACTICE;
        code = service_get_history(services, context, &input, now, &results, events, error);
    } else {
        MyExamsFilter input = {.page = page, .has_status = filter != NULL};
        if (filter) for (int i = 0; i < 3; ++i) if (!strcmp(json_string_value(filter), history_statuses[i])) input.status = (ExamStatus)i;
        code = service_list_my_exams(services, context, &input, now, &exams, events, error);
    }
    /* Bước 2: dựng response sở hữu độc lập; không phụ thuộc vòng đời trang hoặc request. */
    if (code == APP_OK) {
        json_t *payload = page_json(history ? NULL : &exams, history ? &results : NULL);
        code = payload ? protocol_build_success(request, payload, now, out, error) : history_error(error, APP_INTERNAL_ERROR);
        /* Payload do server vừa dựng mà sai cấu trúc là lỗi nội bộ, không quy cho yêu cầu của client. */
        if (code == APP_INVALID_PAYLOAD) code = history_error(error, APP_INTERNAL_ERROR);
        json_decref(payload);
    }
    /* Bước 3: dữ liệu nhập offline có mã phòng dài; đo toàn envelope, không gửi trang dở hoặc vượt frame. */
    if (code == APP_OK) {
        OwnedBytes bytes = {0}; code = protocol_response_encode(out, &bytes, error); owned_bytes_free(&bytes);
        if (code == APP_INVALID_PAYLOAD) code = history_error(error, APP_INTERNAL_ERROR);
        /* Nếu mã hóa thử thất bại thì hủy phản hồi thành công đã dựng để router trả lỗi. */
        if (code != APP_OK) protocol_response_free(out);
    }
    my_exam_page_free(&exams); history_page_free(&results); return code;
}

/**
 * @brief Nhận LIST_MY_EXAMS đã parse; xem contract quyền/ownership và bàn giao router tại
 *   history.h.
 *
 * @par Luồng Client → Server — listMyExams() → sendHistoryRequest() → LIST_MY_EXAMS → handle_list_my_exams() → handle_page() → service_list_my_exams() → list_personal() → read_page() → repo_list_my_exams_tx()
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
AppErrorCode handle_list_my_exams(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                 int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /*
     * Bước 1: Chọn nhánh danh sách bài thi cá nhân bằng cờ history=false.
     * Bước 2: Gọi handle_page với request/context hiện tại và trả response, events, mã lỗi từ helper.
     */
    return handle_page(services, context, request, now, false, out, events, error);
}

/**
 * @brief Nhận GET_HISTORY đã parse; không phát event hoặc thao tác socket.
 *
 * @par Luồng Client → Server — getHistory() → sendHistoryRequest() → GET_HISTORY → handle_get_history() → handle_page() → service_get_history() → list_personal() → read_page() → repo_get_history_tx()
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
AppErrorCode handle_get_history(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                 int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /*
     * Bước 1: Chọn nhánh lịch sử kết quả bằng cờ history=true.
     * Bước 2: Gọi handle_page với request/context hiện tại và trả response, events, mã lỗi từ helper.
     */
    return handle_page(services, context, request, now, true, out, events, error);
}
