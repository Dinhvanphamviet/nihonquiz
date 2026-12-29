/*
 * Tệp: history_handler.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Adapter LIST_MY_EXAMS/GET_HISTORY; không đăng ký router hoặc gửi socket.
 */
#include "history_internal.h"
#include <string.h>

/**
 * @brief Chuyển giá trị số tùy chọn sang JSON: có giá trị thì trả số, chưa có thì trả null.
 * @param[in] value Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *nullable_json(NullableInt value)
{
    /* Bước 1: Kiểm tra has_value của trường số tùy chọn. Trả JSON integer nếu có giá trị, nếu không trả JSON null. */
    return value.has_value ? json_integer(value.value) : json_null();
}

/**
 * @brief Chuyển thông tin tóm tắt một bài thi sang JSON để trả cho client.
 * @param[in] item Giá trị <code>item</code> do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *exam_json(const MyExamSummary *item)
{
    /* Bước 1: Đổi mode/status sang chuỗi, mã phòng và các mốc thời gian sang JSON nullable. Đóng gói các trường công khai của lượt thi thành đối tượng JSON và trả kết quả cấp phát. */
    return json_pack("{s:I,s:s,s:o,s:s,s:o,s:o,s:o}", "exam_id", (json_int_t)item->exam_id,
        "mode", history_modes[item->mode], "room_code", item->room_code.data ? json_stringn(item->room_code.data, item->room_code.length) : json_null(),
        "status", history_statuses[item->status], "started_at", nullable_json(item->started_at),
        "deadline_at", nullable_json(item->deadline_at), "submitted_at", nullable_json(item->submitted_at));
}

/**
 * @brief Chuyển trang danh sách bài thi hoặc lịch sử sang JSON, kèm thông tin phân trang.
 * @param[in] exams Giá trị <code>exams</code> do bên gọi truyền vào.
 * @param[in] history Giá trị lịch sử do bên gọi truyền vào.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *page_json(const MyExamPage *exams, const HistoryPage *history)
{
    /* Bước 1: Tạo mảng JSON và chọn nguồn trang lịch sử hoặc danh sách bài thi theo tham số history. */
    json_t *items = json_array(); if (!items) return NULL;
    size_t count = history ? history->count : exams->count;
    /* Bước 2: Duyệt dữ liệu, dựng mỗi item đúng loại và thêm vào mảng; lỗi thì giảm tham chiếu mảng. */
    for (size_t i = 0; i < count; ++i) {
        json_t *item = history ? protocol_result_json(&history->items[i]) : exam_json(&exams->items[i]);
        /* Một phần tử không dựng được thì hủy cả mảng để client không nhầm trang thiếu dữ liệu là trang cuối. */
        if (!item) { json_decref(items); return NULL; }
        if (json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    /* Bước 3: Đóng gói items cùng limit, offset và has_more của nguồn đã chọn. */
    Pagination page = history ? history->page : exams->page;
    return json_pack("{s:o,s:I,s:I,s:b}", "items", items, "limit", (json_int_t)page.limit,
        "offset", (json_int_t)page.offset, "has_more", history ? history->has_more : exams->has_more);
}

/**
 * @brief Kiểm tra yêu cầu lấy danh sách bài thi hoặc lịch sử, đọc bộ lọc, gọi service
 *   và dựng response JSON trả cho client.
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
    /*
     * Bước 1: Kiểm tra điều kiện đầu vào.
     * - Xác định action cần xử lý dựa trên history.
     * - Request và nơi nhận response phải tồn tại.
     * - Action trong request phải đúng với nhánh đang xử lý.
     * - Payload phải đúng kiểu dữ liệu và giới hạn của giao thức.
     */
    if (!request || !out || request->action != action) return history_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = protocol_validate_request_payload(action, request->payload);
    /* Từ chối bộ lọc sai trước khi lấy giá trị từ JSON hoặc mở giao dịch. */
    if (code != APP_OK) return history_error(error, code);
    /*
     * Bước 2: Đọc thông tin phân trang và bộ lọc từ JSON.
     * - Không truyền limit thì mặc định 20.
     * - Không truyền offset thì mặc định 0.
     * - GET_HISTORY dùng bộ lọc mode.
     * - LIST_MY_EXAMS dùng bộ lọc status.
     * Các giá trị null hoặc sai kiểu đã bị từ chối ở bước 1.
     */
    const json_t *limit = json_object_get(request->payload, "limit"), *offset = json_object_get(request->payload, "offset");
    Pagination page = {limit ? json_integer_value(limit) : 20, offset ? json_integer_value(offset) : 0};
    const json_t *filter = json_object_get(request->payload, history ? "mode" : "status");
    MyExamPage exams = {0}; HistoryPage results = {0};
    /*
     * Bước 3: Chuyển bộ lọc JSON thành cấu trúc C và gọi service.
     * Service kiểm tra phiên, xác định người dùng và lấy dữ liệu.
     * - code nhận mã thành công hoặc lỗi.
     * - results hoặc exams nhận trang dữ liệu trả về.
     */
    if (history) {
        HistoryFilter input = {.page = page, .has_mode = filter != NULL};
        if (filter) input.mode = strcmp(json_string_value(filter), "room") == 0 ? MODE_ROOM : MODE_PRACTICE;
        code = service_get_history(services, context, &input, now, &results, events, error);
    } else {
        MyExamsFilter input = {.page = page, .has_status = filter != NULL};
        if (filter) for (int i = 0; i < 3; ++i) if (!strcmp(json_string_value(filter), history_statuses[i])) input.status = (ExamStatus)i;
        code = service_list_my_exams(services, context, &input, now, &exams, events, error);
    }
    /*
     * Bước 4: Nếu service thành công, tạo payload JSON từ trang dữ liệu
     * rồi dựng response thành công vào out.
     * Nếu không tạo được payload hoặc response không hợp lệ,
     * trả lỗi nội bộ vì dữ liệu này do server tạo.
     */
    if (code == APP_OK) {
        json_t *payload = page_json(history ? NULL : &exams, history ? &results : NULL);
        code = payload ? protocol_build_success(request, payload, now, out, error) : history_error(error, APP_INTERNAL_ERROR);
        /* Payload do server vừa dựng mà sai cấu trúc là lỗi nội bộ, không quy cho yêu cầu của client. */
        if (code == APP_INVALID_PAYLOAD) code = history_error(error, APP_INTERNAL_ERROR);
        // Bỏ tham chiếu payload tạm sau khi đã dựng response.
        json_decref(payload);
    }
    /*
     * Bước 5: Mã hóa thử toàn bộ response để kiểm tra có thể gửi đúng định dạng và trong giới hạn kích thước hay không.
     * Đây chưa phải bước gửi dữ liệu qua socket.
     * Nếu mã hóa thất bại, hủy response thành công đã dựng.
     */
    if (code == APP_OK) {
        OwnedBytes bytes = {0}; code = protocol_response_encode(out, &bytes, error); owned_bytes_free(&bytes);
        if (code == APP_INVALID_PAYLOAD) code = history_error(error, APP_INTERNAL_ERROR);
        /* Nếu mã hóa thử thất bại thì hủy phản hồi thành công đã dựng để router trả lỗi. */
        if (code != APP_OK) protocol_response_free(out);
    }
    /*
     * Bước 6: Giải phóng các trang dữ liệu tạm và trả mã kết quả.
     * Response thành công đã được dựng độc lập trong out.
     * Tầng gọi phía trên tiếp tục xử lý việc gửi response hoặc trả lỗi.
     */
    my_exam_page_free(&exams); history_page_free(&results); return code;
}

/**
 * @brief Xử lý yêu cầu LIST_MY_EXAMS để trả một trang danh sách bài thi của người đang đăng nhập.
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
    /* Bước 1: Chọn nhánh danh sách bài thi cá nhân bằng cờ history=false. Gọi handle_page với request/context hiện tại và trả response, events, mã lỗi từ helper. */
    return handle_page(services, context, request, now, false, out, events, error);
}

/**
 * @brief Xử lý yêu cầu GET_HISTORY để trả một trang kết quả đã nộp của người đang đăng nhập.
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
    /* Bước 1: Chọn nhánh lịch sử kết quả bằng cờ history=true. Gọi handle_page với request/context hiện tại và trả response, events, mã lỗi từ helper. */
    return handle_page(services, context, request, now, true, out, events, error);
}
