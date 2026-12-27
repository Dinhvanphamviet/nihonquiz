/**
 * @file catalog_handler.c
 * @author Nguyễn Minh Quân
 * @brief Danh mục cấu hình, chọn câu đơn và ghép snapshot đề theo quota.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Danh mục cấu hình, chọn câu đơn và ghép snapshot đề theo quota.
 */

#include "questions_internal.h"
#include "router.h"

/**
 * @brief Đọc trang dữ liệu.
 * @par Luồng gọi
 * handle_list_topics() / read_catalog_filter() → read_page().
 *
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận giới hạn số dòng và vị trí bắt đầu trang khi thao tác có
 *   kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_page(const json_t *payload, Pagination *out)
{
    /*
     * Bước 1: Đọc limit/offset từ payload, từ chối trường có mặt nhưng sai kiểu số nguyên.
     * Bước 2: Tạo PaginationInput với cờ hiện diện rồi gọi validate_pagination để chuẩn hóa và kiểm
     * tra miền.
     */
    const json_t *limit = json_object_get(payload, "limit");
    const json_t *offset = json_object_get(payload, "offset");
    if ((limit && !json_is_integer(limit)) || (offset && !json_is_integer(offset)))
        return APP_INVALID_PAYLOAD;
    const PaginationInput filter = {
        .has_limit = limit != NULL, .has_offset = offset != NULL,
        .limit = json_integer_value(limit), .offset = json_integer_value(offset)
    };
    return validate_pagination(&filter, out);
}

/**
 * @brief Đóng gói các mục của một trang và thông tin cần để client tải trang sau.
 * @par Luồng gọi
 * handle_list_topics() / handle_list_question_types() → page_response().
 *
 * @param[in] request Yêu cầu đã giải mã, cung cấp ID và action cho phản hồi.
 * @param[in] now Thời điểm server trả lời, tính bằng giây Unix.
 * @param[in] page Giới hạn và vị trí bắt đầu trang đã dùng để lấy dữ liệu.
 * @param[in] more true nếu truy vấn còn dữ liệu sau trang hiện tại.
 * @param[in] items Mảng JSON kết quả do bên gọi giữ. Payload lấy thêm tham chiếu trong lúc dựng
 *   phản hồi.
 * @param[out] out Ô nhận phản hồi theo giao thức khi dựng thành công.
 * @param[out] error Ô nhận mã lỗi nếu bên gọi cần chi tiết.
 * @return APP_INTERNAL_ERROR nếu không dựng được payload. Nếu dựng được, trả kết quả
 *   protocol_build_success().
 */
static AppErrorCode page_response(const ProtocolRequest *request, int64_t now, Pagination page,
                                  bool more, json_t *items, ProtocolResponse *out, AppError *error)
{
    /*
     * Bước 1: Dựng payload items/limit/offset/has_more, trả lỗi nội bộ nếu cấp phát thất bại.
     * Bước 2: Dựng response thành công từ request và now, giảm tham chiếu payload tạm rồi trả mã xử
     * lý.
     */
    json_t *payload = json_pack("{s:O,s:I,s:I,s:b}", "items", items,
        "limit", (json_int_t)page.limit, "offset", (json_int_t)page.offset, "has_more", (int)more);
    if (!payload) return questions_result(error, APP_INTERNAL_ERROR);
    AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}

/**
 * @brief Xử lý LIST_TOPICS: lấy danh sách chủ đề.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_list_topics() → service_topic_list().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in] events Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_list_topics(ServiceContext *services, const RequestContext *context,
                               const ProtocolRequest *request, int64_t now, ProtocolResponse *out,
                               EventBatch *events, AppError *error)
{
    /*
     * Bước 1: Đọc phân trang và gọi service_topic_list để lấy các chủ đề người dùng được xem.
     * Bước 2: Chuyển mỗi Topic sang JSON, thêm vào items rồi dựng response phân trang khi chưa lỗi.
     * Bước 3: Giảm tham chiếu items và dọn TopicPage ở cả nhánh thành công lẫn lỗi.
     */
    (void)events;
    Pagination page = {0};
    AppErrorCode code = read_page(request->payload, &page);
    TopicPage result = {0};
    if (code == APP_OK) code = service_topic_list(services, context, &page, &result, NULL);
    json_t *items = code == APP_OK ? json_array() : NULL;
    if (code == APP_OK && !items) code = APP_INTERNAL_ERROR;
    for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
        const Topic *topic = &result.items[i];
        json_t *item = json_pack("{s:I,s:s%}", "id", (json_int_t)topic->id,
                                "name", topic->name.data, topic->name.length);
        if (json_array_append_new(items, item) != 0) code = APP_INTERNAL_ERROR;
    }
    if (code == APP_OK) code = page_response(request, now, page, result.has_more, items, out, NULL);
    json_decref(items);
    topic_page_free(&result);
    return questions_result(error, code);
}

/**
 * @brief Đọc danh mục bộ lọc.
 * @par Luồng gọi
 * handle_list_question_types() → read_catalog_filter().
 *
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[in,out] filter Giá trị bộ lọc của bên gọi, được cập nhật trong lượt này.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_catalog_filter(const json_t *payload, CatalogFilter *filter)
{
    /*
     * Bước 1: Kiểm tra jlpt_level đúng chuỗi N1..N5, chuyển sang enum tương ứng.
     * Bước 2: Đọc topic_id dạng null hoặc integer, đặt NullableInt và chuyển tiếp bước đọc phân trang.
     */
    const json_t *level = json_object_get(payload, "jlpt_level");
    const char *text = json_string_value(level);
    if (!text || json_string_length(level) != 2 || text[0] != 'N' || text[1] < '1' || text[1] > '5')
        return APP_INVALID_PAYLOAD;
    filter->jlpt_level = (JlptLevel)(text[1] - '0');
    const json_t *topic = json_object_get(payload, "topic_id");
    if (!json_is_null(topic) && !json_is_integer(topic)) return APP_INVALID_PAYLOAD;
    filter->topic_id = (NullableInt){ json_is_integer(topic), json_integer_value(topic) };
    return read_page(payload, &filter->page);
}

/**
 * @brief Xử lý LIST_QUESTION_TYPES: lấy các dạng câu hỏi còn dùng được.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_list_question_types() → service_question_type_list_available().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in] events Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_list_question_types(ServiceContext *services, const RequestContext *context,
                                        const ProtocolRequest *request, int64_t now, ProtocolResponse *out,
                                        EventBatch *events, AppError *error)
{
    /*
     * Bước 1: Đọc bộ lọc catalog và gọi service_question_type_list_available.
     * Bước 2: Dựng từng item gồm loại câu, câu kỹ năng, đơn vị chọn, tổng số và số lượng theo độ khó.
     * Bước 3: Dựng response phân trang khi thành công, luôn dọn items và QuestionTypePage trước khi
     * trả.
     */
    (void)events;
    CatalogFilter filter = {0};
    AppErrorCode code = read_catalog_filter(request->payload, &filter);
    QuestionTypePage result = {0};
    if (code == APP_OK) code = service_question_type_list_available(services, context, &filter, &result, NULL);
    json_t *items = code == APP_OK ? json_array() : NULL;
    if (code == APP_OK && !items) code = APP_INTERNAL_ERROR;
    for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
        const AvailableQuestionType *type = &result.items[i];
        json_t *item = json_pack("{s:s,s:s,s:s,s:I,s:I,s:I,s:I,s:I,s:I,s:I}",
            "question_type", question_type_string(type->question_type), "category", category_names[type->category],
            "selection_unit", "question",
            "available_count", (json_int_t)type->available_count,
            "level_1_count", (json_int_t)type->level_counts[0], "level_2_count", (json_int_t)type->level_counts[1],
            "level_3_count", (json_int_t)type->level_counts[2], "level_4_count", (json_int_t)type->level_counts[3],
            "level_5_count", (json_int_t)type->level_counts[4], "unrated_count", (json_int_t)type->unrated_count);
        if (json_array_append_new(items, item) != 0) code = APP_INTERNAL_ERROR;
    }
    if (code == APP_OK) code = page_response(request, now, filter.page, result.has_more, items, out, NULL);
    json_decref(items);
    question_type_page_free(&result);
    return questions_result(error, code);
}
