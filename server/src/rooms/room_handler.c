/**
 * @file room_handler.c
 * @author Nguyễn Minh Quân
 * @brief Tạo, đọc, tham gia và điều phối vòng đời phòng thi, thành viên và kết quả.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Tạo, đọc, tham gia và điều phối vòng đời phòng thi, thành viên và kết quả.
 */

#include "room_internal.h"
#include "router.h"
#include <stdlib.h>
#include <string.h>

#define WIRE_INT(value) ((json_int_t)(value))

/**
 * @brief Tính hoặc chuyển có thể không có dùng trong vòng đời phòng thi.
 * @par Luồng gọi
 * summary_json() / handle_list_room_members() → nullable().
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
 * @brief Tạo dữ liệu JSON cho bản tóm tắt.
 * @par Luồng gọi
 * details_json() / handle_list_rooms() / handle_join_room() → summary_json().
 *
 * @par Các bước xử lý
 * Bước 1: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 * Bước 2: Biểu diễn trường vắng bằng JSON null (json_null).
 *
 * @param[in] room Thông tin tóm tắt của phòng do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *summary_json(const RoomSummary *room)
{
    return json_pack("{s:I,s:s%,s:I,s:s%,s:s,s:I,s:o,s:I,s:o,s:s,s:o,s:s}",
        "exam_id",WIRE_INT(room->exam_id),"room_code",room->room_code.data,room->room_code.length,
        "owner_id",WIRE_INT(room->owner_id),"owner_name",room->owner_name.data,room->owner_name.length,
        "status",room_status_names[room->status],"member_count",WIRE_INT(room->member_count),
        "question_count",nullable(room->question_count),"duration_seconds",WIRE_INT(room->duration_seconds),
        "deadline_at",nullable(room->deadline_at),"exam_format",room->exam_format == FORMAT_JLPT ? "jlpt" : "custom",
        "jlpt_level",room->jlpt_level == LEVEL_NONE ? json_null() : json_string(exam_levels[room->jlpt_level]),
        "selection_mode",room->selection_mode == SELECT_BY_TYPE ? "by_type" : "total");
}

/**
 * @brief Tạo dữ liệu JSON cho <code>details</code>.
 * @par Luồng gọi
 * room_created_response_fits() / handle_create_room() / handle_get_room() → details_json().
 *
 * @par Các bước xử lý
 * Bước 1: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 *
 * @param[in] room Chi tiết phòng, gồm trạng thái và cấu hình đề do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *details_json(const RoomDetails *room)
{ return json_pack("{s:o,s:o}", "room", summary_json(&room->room), "config", exam_config_json(&room->config)); }

/**
 * @brief Tạo dữ liệu JSON cho <code>started</code>.
 * @par Luồng gọi
 * handle_start_room() → started_json().
 *
 * @par Các bước xử lý
 * Bước 1: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 * Bước 2: Dựng metadata bài và lượt làm (exam_state_json).
 *
 * @param[in] state Trạng thái bài thi, phần thi và lượt của người đang làm do bên gọi cung
 *   cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *started_json(const ExamState *state)
{ return json_pack("{s:o}", "exam", exam_state_json(state)); }

/**
 * @brief Tính hoặc chuyển phòng thi <code>created</code> phản hồi <code>fits</code> dùng
 *   trong vòng đời phòng thi.
 * @par Luồng gọi
 * service_room_create() → room_created_response_fits().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper exam_response_fits().
 * Bước 2: Thực hiện helper details_json().
 *
 * @param[in] room Chi tiết phòng, gồm trạng thái và cấu hình đề do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode room_created_response_fits(const RoomDetails *room)
{ return exam_response_fits(details_json(room), "CREATE_ROOM"); }

/**
 * @brief Tính hoặc chuyển phòng thi <code>started</code> phản hồi <code>fits</code> dùng
 *   trong vòng đời phòng thi.
 * @par Luồng gọi
 * service_room_start() → room_started_response_fits().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper exam_started_response_fits().
 *
 * @param[in] state Trạng thái bài thi, phần thi và lượt của người đang làm do bên gọi cung
 *   cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode room_started_response_fits(const ExamState *state)
{ return exam_started_response_fits(state, "START_ROOM"); }

/**
 * @brief Tính hoặc chuyển ID bài thi hoặc phòng dùng trong vòng đời phòng thi.
 * @par Luồng gọi
 * handle_get_room() / handle_start_room() / handle_close_room() → exam_id().
 *
 * @par Các bước xử lý
 * Bước 1: Lấy exam_id từ payload đã qua validator.
 * Bước 2: Trả ID cho service của thao tác phòng.
 *
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @return Giá trị số đã tính cho ID bài thi hoặc phòng.
 */
static int64_t exam_id(const ProtocolRequest *request)
{ return json_integer_value(json_object_get(request->payload, "exam_id")); }

/**
 * @brief Tính hoặc chuyển trang dữ liệu <code>input</code> dùng trong vòng đời phòng thi.
 * @par Luồng gọi
 * handle_list_rooms() / handle_list_room_members() / handle_get_room_results() → page_input().
 *
 * @par Các bước xử lý
 * Bước 1: Đọc trường dữ liệu JSON (json_object_get).
 * Bước 2: Lấy giá trị số nguyên đã kiểm tra (json_integer_value).
 *
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận giới hạn số dòng và vị trí bắt đầu trang khi thao tác có
 *   kết quả.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode page_input(const json_t *payload, Pagination *out)
{
    const json_t *limit = json_object_get(payload, "limit"), *offset = json_object_get(payload, "offset");
    PaginationInput input = {limit != NULL, offset != NULL, json_integer_value(limit), json_integer_value(offset)};
    return validate_pagination(&input, out);
}

/**
 * @brief Tạo dữ liệu JSON cho trang dữ liệu.
 * @par Luồng gọi
 * handle_list_rooms() / handle_list_room_members() / handle_get_room_results() → page_json().
 *
 * @par Các bước xử lý
 * Bước 1: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 *
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @param[in] more Giá trị <code>more</code> do bên gọi truyền vào.
 * @param[in] items Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *page_json(Pagination page, bool more, json_t *items)
{
    return json_pack("{s:o,s:I,s:I,s:b}", "items",items, "limit",WIRE_INT(page.limit),
                     "offset",WIRE_INT(page.offset),"has_more",(int)more);
}

/**
 * @brief Xử lý CREATE_ROOM: tạo phòng.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_create_room() → service_room_create().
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
AppErrorCode handle_create_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                               int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ExamConfig config = {0};
    RoomDetails room = {0};
    /* Bước 1: Đổi trường config trong JSON thành dữ liệu C. service_room_create tiếp tục kiểm kho và tạo
     * mã phòng.
     */
    AppErrorCode code = exam_config_parse(json_object_get(request->payload, "config"), &config);
    if (code == APP_OK) code = service_room_create(services, context, &config, now, &room, events, error);
    /* Bước 2: Đóng gói thông tin phòng mới và giữ ID request để client ghép phản hồi. */
    if (code == APP_OK) code = exam_respond(request, details_json(&room), now, out, error);
    exam_config_free(&config);
    room_details_free(&room);
    return exam_error(error, code);
}

/**
 * @brief Xử lý LIST_ROOMS: lấy danh sách phòng.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_list_rooms() → service_room_list().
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
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_list_rooms(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomFilter filter = {0};
    RoomPage page = {0};
    /* Bước 1: Lấy phân trang và bộ lọc trạng thái từ request. Nếu không có status thì lấy cả ba
     * trạng thái phòng.
     */
    AppErrorCode code = page_input(request->payload, &filter.page);
    const char *status = json_string_value(json_object_get(request->payload, "status"));
    if (status) {
        filter.has_status = true;
        filter.status = (ExamStatus)exam_enum(status, room_status_names, 3);
    }
    /* Bước 2: Gọi nghiệp vụ để lấy trang đã cập nhật trạng thái theo hạn thi. */
    if (code == APP_OK) code = service_room_list(services, context, &filter, now, &page, events, error);
    if (code == APP_OK) {
        /* Bước 3: Chuyển từng dòng sang JSON và trả cờ has_more để client biết khi nào cần tải
         * trang tiếp.
         */
        json_t *items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        for (size_t i = 0; code == APP_OK && i < page.count; ++i)
            if (json_array_append_new(items, summary_json(&page.items[i])) != 0) code = APP_INTERNAL_ERROR;
        if (code == APP_OK) code = exam_respond(request, page_json(page.page, page.has_more, items), now, out, error);
        else json_decref(items);
    }
    room_page_free(&page);
    return exam_error(error, code);
}

/**
 * @brief Xử lý JOIN_ROOM: vào phòng chờ.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_join_room() → service_room_join().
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
AppErrorCode handle_join_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                             int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Bước 1: Lấy địa chỉ chuỗi và độ dài mã phòng từ JSON. Hai giá trị còn hợp lệ trong khi
     * request sống.
     */
    json_t *value = json_object_get(request->payload, "room_code");
    StringView input = {json_string_value(value), json_string_length(value)};
    RoomSummary room = {0};
    /* Bước 2: Gọi nghiệp vụ kiểm phiên và phòng chờ. Nếu thành công, trả tóm tắt phòng để client
     * mở màn hình chờ.
     */
    AppErrorCode code = service_room_join(services, context, input, now, &room, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:o}", "room",summary_json(&room)), now, out, error);
    room_summary_free(&room);
    return code;
}

/**
 * @brief Xử lý GET_ROOM: đọc chi tiết phòng.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_get_room() → service_room_get().
 *
 * @par Các bước xử lý
 * Bước 1: Gọi service_room_get() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 2: Đóng gói payload thành response giao thức (exam_respond).
 * Bước 3: Giải phóng cấu hình và thông tin phòng tạm (room_details_free).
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
AppErrorCode handle_get_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                            int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomDetails room = {0};
    AppErrorCode code = service_room_get(services, context, exam_id(request), now, &room, events, error);
    if (code == APP_OK) code = exam_respond(request, details_json(&room), now, out, error);
    room_details_free(&room);
    return code;
}

/**
 * @brief Xử lý LIST_ROOM_MEMBERS: đọc thành viên của phòng.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_list_room_members() → service_room_list_members().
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
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_list_room_members(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                     int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Bước 1: Lấy mã phòng và tham số trang. Nghiệp vụ sẽ kiểm người yêu cầu thực sự là thành
     * viên.
     */
    RoomPageInput input = {.exam_id=exam_id(request)};
    MemberPage page = {0};
    AppErrorCode code = page_input(request->payload, &input.page);
    if (code == APP_OK) code = service_room_list_members(services, context, &input, now, &page, events, error);
    if (code == APP_OK) {
        json_t *items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        for (size_t i = 0; code == APP_OK && i < page.count; ++i) {
            /* Bước 2: Dựng thông tin mỗi thành viên. Nếu submitted_at chưa có, JSON trả null để
             * giao diện biết người đó chưa nộp.
             */
            const Member *item = &page.items[i];
            json_t *member = json_pack("{s:I,s:s%,s:b,s:I,s:o}",
                "user_id",WIRE_INT(item->user_id),"display_name",item->display_name.data,item->display_name.length,
                "is_owner",(int)item->is_owner,"joined_at",WIRE_INT(item->joined_at),"submitted_at",nullable(item->submitted_at));
            if (json_array_append_new(items, member) != 0) code = APP_INTERNAL_ERROR;
        }
        if (code == APP_OK) code = exam_respond(request, page_json(page.page, page.has_more, items), now, out, error);
        else json_decref(items);
    }
    member_page_free(&page);
    return exam_error(error, code);
}

/**
 * @brief Xử lý LEAVE_ROOM: rời phòng chờ.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_leave_room() → service_room_leave().
 *
 * @par Các bước xử lý
 * Bước 1: Gọi service_room_leave() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 2: Đóng gói payload thành response giao thức (exam_respond).
 * Bước 3: Dựng JSON từ DTO đã chuẩn bị (json_pack).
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
AppErrorCode handle_leave_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    int64_t id = exam_id(request);
    AppErrorCode code = service_room_leave(services, context, id, now, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:I}", "exam_id",WIRE_INT(id)), now, out, error);
    return code;
}

/**
 * @brief Xử lý START_ROOM: bắt đầu phòng thi.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_start_room() → service_room_start().
 *
 * @par Các bước xử lý
 * Bước 1: Gọi service_room_start() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 2: Đóng gói payload thành response giao thức (exam_respond).
 * Bước 3: Dựng payload bài thi vừa bắt đầu (started_json).
 * Bước 4: Giải phóng trạng thái bài thi tạm (exam_state_free).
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
AppErrorCode handle_start_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ExamState state = {0};
    /* Gọi nghiệp vụ để kiểm quyền và chốt đề. Phản hồi cho chủ phòng là trạng thái đã bắt đầu,
     * còn mỗi thành viên gọi GET_EXAM_SECTION để lấy nội dung bản đề của mình.
     */
    AppErrorCode code = service_room_start(services, context, exam_id(request), now, &state, events, error);
    if (code == APP_OK) code = exam_respond(request, started_json(&state), now, out, error);
    exam_state_free(&state);
    return code;
}

/**
 * @brief Xử lý CLOSE_ROOM: đóng phòng.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_close_room() → service_room_close().
 *
 * @par Các bước xử lý
 * Bước 1: Gọi service_room_close() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 2: Đóng gói payload thành response giao thức (exam_respond).
 * Bước 3: Dựng JSON từ DTO đã chuẩn bị (json_pack).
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
AppErrorCode handle_close_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomClosed room = {0};
    /* Lấy phòng từ payload và người thao tác từ context. Chỉ khi nghiệp vụ đóng phòng thành công
     * mới trả mốc closed_at.
     */
    AppErrorCode code = service_room_close(services, context, exam_id(request), now, &room, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:I,s:I}",
        "exam_id",WIRE_INT(room.exam_id),"closed_at",WIRE_INT(room.closed_at)), now, out, error);
    return code;
}

/**
 * @brief Xử lý GET_ROOM_RESULTS: đọc kết quả phòng.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_get_room_results() → service_room_get_results().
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
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_get_room_results(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomPageInput input = {.exam_id=exam_id(request)};
    RoomResultPage page = {0};
    /* Bước 1: Đọc tham số phân trang. service_room_get_results kiểm quyền thành viên và trạng thái phòng
     * trước khi trả điểm.
     */
    AppErrorCode code = page_input(request->payload, &input.page);
    if (code == APP_OK) code = service_room_get_results(services, context, &input, now, &page, events, error);
    if (code == APP_OK) {
        json_t *items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        for (size_t i = 0; code == APP_OK && i < page.count; ++i) {
            /* Bước 2: Dựng một dòng kết quả cho từng thành viên. json_stringn dùng đúng số byte
             * của tên hiển thị.
             */
            const RoomResult *result = &page.items[i];
            json_t *item = protocol_result_json(&result->result);
            if (!item || json_object_set_new(item, "display_name",
                json_stringn(result->display_name.data, result->display_name.length)) != 0) {
                json_decref(item);
                code = APP_INTERNAL_ERROR;
            } else if (json_array_append_new(items, item) != 0) code = APP_INTERNAL_ERROR;
        }
        if (code == APP_OK) {
            json_t *payload = page_json(page.page, page.has_more, items);
            if (!payload) code = APP_INTERNAL_ERROR;
            else if (json_object_set_new(payload, "exam_id", json_integer(page.exam_id)) != 0 ||
                     json_object_set_new(payload, "question_count", json_integer(page.question_count)) != 0) {
                json_decref(payload);
                code = APP_INTERNAL_ERROR;
            } else code = exam_respond(request, payload, now, out, error);
        } else json_decref(items);
    }
    room_result_page_free(&page);
    return exam_error(error, code);
}
