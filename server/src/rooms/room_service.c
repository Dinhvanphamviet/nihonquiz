/**
 * @file room_service.c
 * @author Nguyễn Minh Quân
 * @brief Kiểm quyền, quản lý transaction và điều phối các thao tác phòng thi.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Tạo, đọc, tham gia và điều phối vòng đời phòng thi, thành viên và kết quả.
 */

#include "room_internal.h"
#include "exam_plan.h"
#include "permissions.h"
#include <sodium.h>
#include <string.h>

/**
 * @brief Chuẩn bị một lượt xử lý cho vòng đời phòng thi.
 * @par Luồng gọi
 * service_room_create() / service_room_list() / service_room_join() → begin().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper exam_events_ready().
 * Bước 2: Thực hiện helper database_begin_immediate().
 * Bước 3: Thực hiện helper require_authenticated_tx().
 * Bước 4: Thực hiện helper database_rollback().
 * Bước 5: Thực hiện helper user_free().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] user Ô nhận người dùng do hàm tính từ dữ liệu đầu vào.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode begin(ServiceContext *services, const RequestContext *context, int64_t now,
                          EventBatch *events, int64_t *user)
{
    if (!services || !services->db || !context || !exam_events_ready(events) || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return APP_INVALID_PAYLOAD;
    /* Mở giao dịch ghi trước khi kiểm tra phiên. Nếu phiên không hợp lệ thì rollback ngay để
     * không giữ khóa SQLite.
     */
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return code;
    User active = {0};
    code = require_authenticated_tx(services, context, now, &active, NULL);
    if (code == APP_OK) *user = active.id;
    else database_rollback(services->db);
    user_free(&active);
    return code;
}

/**
 * @brief Tính hoặc chuyển phòng thi đã thay đổi dùng trong vòng đời phòng thi.
 * @par Luồng gọi
 * service_room_create() / service_room_join() / service_room_leave() → room_changed().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper exam_add_event().
 *
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] departing_user Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi
 *   cung cấp.
 * @param[in,out] pending Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode room_changed(int64_t id, NullableInt departing_user, EventBatch *pending)
{
    /* Gom hai thông báo cho hai màn hình: ROOM_UPDATED cho người trong phòng và ROOM_LIST_UPDATED
     * cho người đã đăng nhập. Người vừa rời phòng vẫn có thể nhận thông báo nhờ departing_user.
     */
    AppErrorCode code = exam_add_event(pending, (DomainEvent){
        .audience = AUDIENCE_ROOM_MEMBERS, .target_id = id, .extra_user_id = departing_user,
        .payload = {.type = EVENT_ROOM_UPDATED, .data.room_updated = {id}}
    });
    if (code == APP_OK) code = exam_add_event(pending, (DomainEvent){
        .audience = AUDIENCE_ALL_AUTHENTICATED, .payload.type = EVENT_ROOM_LIST_UPDATED
    });
    return code;
}

/**
 * @brief Tính hoặc chuyển phòng thi <code>details</code> dùng trong vòng đời phòng thi.
 * @par Luồng gọi
 * service_room_create() / service_room_get() → room_details_tx() → repo_room_summary_load_tx() → repo_exam_find_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Truy vấn/ghi dữ liệu qua repo_room_summary_load_tx() trong transaction hiện hành.
 * Bước 2: Truy vấn/ghi dữ liệu qua repo_exam_find_tx() trong transaction hiện hành.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Ô của bên gọi nhận chi tiết phòng, gồm trạng thái và cấu hình đề khi thao
 *   tác có kết quả.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode room_details_tx(ServiceContext *services, int64_t id, RoomDetails *out)
{
    ExamRecord exam = {0};
    AppErrorCode code = repo_room_summary_load_tx(services->db, id, &out->room, NULL);
    if (code == APP_OK) code = repo_exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) {
        out->config = exam.config;
        exam.config = (ExamConfig){0};
    }
    exam_record_free(&exam);
    return code;
}

/**
 * @brief Sinh mã mới bằng bảng ký tự dễ phân biệt để người dùng nhập vào phòng.
 * @par Luồng gọi
 * insert_room() → room_code_generate().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 *
 * @param[out] out Mảng của bên gọi còn chỗ cho NQ_NEW_ROOM_CODE_LENGTH ký tự và dấu '\0' ở
 *   cuối.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi ghi xong mã, APP_INVALID_PAYLOAD khi out là NULL, APP_INTERNAL_ERROR khi
 *   khởi tạo nguồn ngẫu nhiên thất bại.
 */
AppErrorCode room_code_generate(char out[NQ_NEW_ROOM_CODE_LENGTH + 1], AppError *error)
{
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    if (sodium_init() < 0) return exam_error(error, APP_INTERNAL_ERROR);
    /* Mỗi lượt lấy chỉ số từ 0 đến số ký tự trong alphabet trừ 1. sizeof alphabet - 1 bỏ ô '\0'
     * để mã phòng không bị kết thúc giữa chừng.
     */
    for (size_t i = 0; i < NQ_NEW_ROOM_CODE_LENGTH; ++i)
        out[i] = alphabet[randombytes_uniform(sizeof alphabet - 1)];
    out[NQ_NEW_ROOM_CODE_LENGTH] = '\0';
    return exam_error(error, APP_OK);
}

/**
 * @brief Thêm phòng thi.
 * @par Luồng gọi
 * service_room_create() → insert_room() → repo_room_insert_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Truy vấn/ghi dữ liệu qua repo_room_insert_tx() trong transaction hiện hành.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return APP_OK khi bước xử lý thành công; APP_SERVER_BUSY khi server hoặc DB đang bận; mã
 *   từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode insert_room(sqlite3 *db, int64_t user, const ExamConfig *config, int64_t *id)
{
    char code[NQ_NEW_ROOM_CODE_LENGTH + 1];
    for (int tries = 0; tries < 16; ++tries) {
        AppErrorCode error = room_code_generate(code, NULL);
        if (error != APP_OK) return error;
        error = repo_room_insert_tx(db, user, (StringView){code, NQ_NEW_ROOM_CODE_LENGTH}, config, id, NULL);
        /* APP_INVALID_STATE ở đây báo trùng mã phòng. Chỉ trường hợp đó mới bốc lại, tối đa 16
         * lần.
         */
        if (error != APP_INVALID_STATE) return error; /* UNIQUE collision */
    }
    return APP_SERVER_BUSY;
}

/**
 * @brief Tạo phòng chờ sau khi chuẩn hóa cấu hình và kiểm khả năng bốc đề.
 * @par Luồng gọi
 * handle_create_room() → service_room_create() → service_exam_config_validate_tx() → service_exam_plan_build_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] input Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi cung
 *   cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận chi tiết phòng, gồm trạng thái và cấu hình đề khi thao
 *   tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi commit và trả chi tiết phòng; mã tham số, quyền, thiếu câu hoặc lỗi
 *   SQLite khi không hoàn tất.
 */
AppErrorCode service_room_create(ServiceContext *services, const RequestContext *context, const ExamConfig *input,
                          int64_t now, RoomDetails *out, EventBatch *events, AppError *error)
{
    if (!input || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0, id = 0;
    /* Bước 1: Mở giao dịch và xác định người tạo từ phiên kết nối. */
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    ExamConfig config = {0};
    ExamPlan plan = {0};
    RoomDetails result = {0};
    EventBatch pending = {0};
    /* Bước 2: Chuẩn hóa cấu hình rồi thử ghép để biết kho có đủ. Plan chỉ để kiểm ở đây; khi bắt
     * đầu phòng sẽ bốc đề thật.
     */
    code = service_exam_config_validate_tx(services, input, &config, NULL);
    if (code == APP_OK) code = service_exam_plan_build_tx(services, &config, &plan, NULL);
    /* Bước 3: Chỉ tạo mã và ghi phòng khi cấu hình cùng kho hợp lệ. */
    if (code == APP_OK) code = insert_room(services->db, user, &config, &id);
    if (code == APP_OK) code = room_details_tx(services, id, &result);
    if (code == APP_OK) code = room_created_response_fits(&result);
    if (code == APP_OK) code = room_changed(id, (NullableInt){0}, &pending);
    exam_plan_free(&plan);
    exam_config_free(&config);
    /* Bước 4: Commit rồi giao kết quả. Nếu lỗi thì giải phóng chi tiết phòng dựng dở và không
     * phát sự kiện chưa commit.
     */
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_details_free(&result);
    return code;
}

/**
 * @brief Cập nhật các phòng đã tới hạn rồi trả một trang phòng khớp bộ lọc.
 * @par Luồng gọi
 * handle_list_rooms() → service_room_list() → service_exam_finalize_overdue_tx() → repo_room_list_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] filter Trạng thái cần lọc và thông tin phân trang phòng do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận trang danh sách phòng khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_room_list(ServiceContext *services, const RequestContext *context, const RoomFilter *filter,
                        int64_t now, RoomPage *out, EventBatch *events, AppError *error)
{
    if (!filter || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    /* Bước 1: Kiểm tra phiên từ kết nối và mở giao dịch. LIST_ROOMS có thể phải đóng những phòng
     * vừa quá hạn.
     */
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    RoomPage result = {0};
    /* Bước 2: Xử lý hạn trước khi đọc danh sách. Đối số true chỉ quét phòng thi, để client nhận
     * trạng thái mới trong chính lần tải này.
     */
    code = service_exam_finalize_overdue_tx(services, now, true, &pending);
    if (code == APP_OK) code = repo_room_list_tx(services->db, filter, &result, NULL);
    /* Bước 3: Gộp thông báo tải lại danh sách nếu nhiều phòng vừa đóng, rồi commit cùng giao
     * dịch.
     */
    if (code == APP_OK) exam_coalesce_room_list_events(&pending);
    code = service_exam_finish(services, code, &pending, events, error);
    /* Bước 4: Chỉ bàn giao trang dữ liệu khi commit thành công. Nếu lỗi, giải phóng trang dựng
     * dở.
     */
    if (code == APP_OK) *out = result;
    else room_page_free(&result);
    return code;
}

/**
 * @brief Kiểm tra ký tự khoảng trắng trong vòng đời phòng thi.
 * @par Luồng gọi
 * lookup_room() → space().
 *
 * @par Các bước xử lý
 * Bước 1: Nhận diện dấu cách hoặc ký tự điều khiển từ tab đến carriage return.
 * Bước 2: Trả kết quả để bộ chuẩn hóa mã phòng bỏ khoảng trắng.
 *
 * @param[in] c Giá trị <code>c</code> do bên gọi truyền vào.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool space(char c)
{ return c == ' ' || (c >= '\t' && c <= '\r'); }

/**
 * @brief Tra phòng thi.
 * @par Luồng gọi
 * service_room_join() → lookup_room() → repo_room_find_by_code_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Truy vấn/ghi dữ liệu qua repo_room_find_by_code_tx() trong transaction hiện hành.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] input Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode lookup_room(sqlite3 *db, StringView input, int64_t *id)
{
    if (!input.data || !input.length || input.length > NQ_MAX_FRAME_BYTES || memchr(input.data, 0, input.length))
        return APP_INVALID_PAYLOAD;
    /* Chỉ dịch địa chỉ bắt đầu và giảm độ dài chuỗi mượn. Ví dụ " ABC " thành vùng 3 byte "ABC"
     * mà không phải sửa dữ liệu request.
     */
    while (input.length && space(input.data[0])) { ++input.data; --input.length; }
    while (input.length && space(input.data[input.length - 1])) --input.length;
    if (!input.length) return APP_INVALID_PAYLOAD;
    /* SQLite so mã phòng theo NOCASE, bỏ qua hoa thường ASCII và vẫn tra được mã cũ như JP-102. */
    return repo_room_find_by_code_tx(db, input, id, NULL);
}

/**
 * @brief Vào phòng theo mã sau khi kiểm tra trạng thái còn chờ.
 * @par Luồng gọi
 * handle_join_room() → service_room_join() → repo_room_summary_load_tx() → repo_room_member_insert_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] input Mã phòng người dùng nhập; bước tra phòng cắt khoảng trắng trước và sau mã.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận thông tin tóm tắt của phòng khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_ROOM_NOT_WAITING khi phòng không còn ở trạng thái chờ; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode service_room_join(ServiceContext *services, const RequestContext *context, StringView input, int64_t now,
                        RoomSummary *out, EventBatch *events, AppError *error)
{
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0, id = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    RoomSummary result = {0};
    /* Bước 1: Dò mã phòng rồi đọc trạng thái. Phòng đang thi hoặc kết thúc đều không nhận thêm
     * người.
     */
    code = lookup_room(services->db, input, &id);
    if (code == APP_OK) code = repo_room_summary_load_tx(services->db, id, &result, NULL);
    if (code == APP_OK && result.status != STATUS_WAITING) code = APP_ROOM_NOT_WAITING;
    if (code == APP_OK) code = repo_room_member_insert_tx(services->db, id, user, NULL);
    /* Bước 2: Chỉ tăng số thành viên và gom sự kiện khi INSERT thực sự thêm một dòng; vào lại
     * không được đếm thêm.
     */
    if (code == APP_OK && sqlite3_changes(services->db) != 0) {
        ++result.member_count;
        code = room_changed(id, (NullableInt){0}, &pending);
    }
    /* Bước 3: Trả thông tin phòng sau khi giao dịch chốt thành công. */
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_summary_free(&result);
    return code;
}

/**
 * @brief Lấy phòng thi.
 * @par Luồng gọi
 * handle_get_room() → service_room_get() → service_exam_finalize_due_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận chi tiết phòng, gồm trạng thái và cấu hình đề khi thao
 *   tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_room_get(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                       RoomDetails *out, EventBatch *events, AppError *error)
{
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    /* Bước 1: Kiểm tra trạng thái hoặc quyền đầu vào trước khi thao tác ở bước sau. */
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    RoomDetails result = {0};
    /* Kiểm người xem thuộc phòng rồi đồng bộ hạn. Chi tiết đọc sau bước này phản ánh phòng đã
     * đóng nếu vừa hết giờ.
     */
    code = require_room_member_tx(services->db, user, id, NULL);
    if (code == APP_OK) code = service_exam_finalize_due_tx(services, id, now, &pending, NULL);
    if (code == APP_OK) code = room_details_tx(services, id, &result);
    /* Bước 2: Kết thúc giao dịch theo mã xử lý hiện tại rồi chuyển kết quả về bên gọi. */
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_details_free(&result);
    return code;
}

/**
 * @brief Lấy danh sách phòng thi <code>members</code>.
 * @par Luồng gọi
 * handle_list_room_members() → service_room_list_members() → service_exam_finalize_due_tx() → repo_room_members_page_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] in ID phòng và tham số phân trang do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận trang thành viên phòng khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_room_list_members(ServiceContext *services, const RequestContext *context, const RoomPageInput *in,
                                int64_t now, MemberPage *out, EventBatch *events, AppError *error)
{
    if (!in || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    /* Bước 1: Xác định người dùng từ phiên kết nối. ID phòng đến từ request, còn ID người xem lấy
     * ở server.
     */
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    MemberPage result = {0};
    /* Bước 2: Chỉ thành viên mới đọc được danh sách. Đồng bộ trạng thái quá hạn trước rồi lấy
     * đúng trang theo limit và offset.
     */
    code = require_room_member_tx(services->db, user, in->exam_id, NULL);
    if (code == APP_OK) code = service_exam_finalize_due_tx(services, in->exam_id, now, &pending, NULL);
    if (code == APP_OK) code = repo_room_members_page_tx(services->db, in, &result, NULL);
    /* Bước 3: Commit và giao trang thành viên. Nếu lỗi thì dọn trang và bỏ các sự kiện chưa công
     * bố.
     */
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else member_page_free(&result);
    return code;
}

/**
 * @brief Rời phòng chờ bằng phiên thành viên rồi phát sự kiện cập nhật.
 * @par Luồng gọi
 * handle_leave_room() → service_room_leave() → repo_room_summary_load_tx() → repo_room_member_delete_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_FORBIDDEN khi người gọi không có quyền;
 *   APP_ROOM_NOT_WAITING khi phòng không còn ở trạng thái chờ; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode service_room_leave(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                         EventBatch *events, AppError *error)
{
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    RoomSummary room = {0};
    EventBatch pending = {0};
    /* Bước 1: Kiểm tra người yêu cầu đang là thành viên. Chủ phòng bị từ chối và phòng phải còn ở
     * trạng thái chờ.
     */
    code = require_room_member_tx(services->db, user, id, NULL);
    if (code == APP_OK) code = repo_room_summary_load_tx(services->db, id, &room, NULL);
    if (code == APP_OK && room.owner_id == user) code = APP_FORBIDDEN;
    if (code == APP_OK && room.status != STATUS_WAITING) code = APP_ROOM_NOT_WAITING;
    /* Bước 2: Xóa lượt thành viên rồi gom thông báo. Giữ ID người vừa rời trong sự kiện để gửi cả
     * cho kết nối của họ.
     */
    if (code == APP_OK) code = repo_room_member_delete_tx(services->db, id, user, NULL);
    if (code == APP_OK) code = room_changed(id, (NullableInt){true,user}, &pending);
    room_summary_free(&room);
    /* Bước 3: Chốt thay đổi và chuyển sự kiện cho tầng mạng khi commit thành công. */
    return service_exam_finish(services, code, &pending, events, error);
}

/**
 * @brief Kiểm chủ phòng, lưu đề gốc và đề riêng rồi chuyển phòng sang đang thi.
 * @par Luồng gọi
 * handle_start_room() → service_room_start() → repo_exam_find_tx() → service_exam_plan_build_tx() → repo_exam_plan_store_tx() → service_exam_room_versions_store_tx() → service_exam_start_tx() → service_exam_get_state_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận trạng thái bài thi, phần thi và lượt của người đang làm
 *   khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi commit và trả trạng thái lượt của chủ phòng; APP_ROOM_NOT_WAITING hoặc
 *   lỗi quyền, cấu hình, kho và giao dịch nếu không bắt đầu được.
 * @details Tất cả snapshot và mốc bắt đầu thuộc cùng transaction. Bài đã bắt đầu tiếp tục đọc
 *   đúng đề đã lưu kể cả khi client nối lại.
 */
AppErrorCode service_room_start(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                         ExamState *out, EventBatch *events, AppError *error)
{
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    ExamRecord exam = {0};
    ExamPlan plan = {0};
    ExamState result = {0};
    /* Bước 1: Kiểm chủ phòng và trạng thái chờ trước khi ghép để tránh ghi một bộ đề mới vào
     * phòng đang thi.
     */
    code = require_room_owner_tx(services->db, user, id, NULL);
    if (code == APP_OK) code = repo_exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK && exam.status != STATUS_WAITING) code = APP_ROOM_NOT_WAITING;
    /* Bước 2: Bốc đề gốc và thử tạo biến thể cho từng tài khoản. Nếu kho không có bộ phù hợp khác
     * thì người đó dùng đề gốc.
     */
    if (code == APP_OK) code = service_exam_plan_build_tx(services, &exam.config, &plan, NULL);
    if (code == APP_OK) code = repo_exam_plan_store_tx(services, id, &plan, NULL);
    if (code == APP_OK) code = service_exam_room_versions_store_tx(services, id, user, &exam.config, &plan);
    /* Bước 3: Sau khi các bản đề được lưu, ghi giờ bắt đầu chung và dựng trạng thái trả về cho
     * chủ phòng.
     */
    if (code == APP_OK) code = service_exam_start_tx(services, id, now, &pending, NULL);
    if (code == APP_OK) code = service_exam_get_state_tx(services, user, id, now, &result, NULL);
    if (code == APP_OK) code = room_started_response_fits(&result);
    exam_plan_free(&plan);
    exam_record_free(&exam);
    /* Bước 4: Chốt đề và trạng thái cùng giao dịch. Lỗi ở giữa không để phòng chuyển sang đang
     * thi với đề lưu dở.
     */
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else exam_state_free(&result);
    return code;
}

/**
 * @brief Kết thúc phòng và chốt lượt còn mở hoặc đọc lại giờ đóng cũ.
 * @par Luồng gọi
 * handle_close_room() → service_room_close() → repo_exam_find_tx() → service_exam_close_with_events_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận ID phòng và thời điểm đã đóng khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_room_close(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                         RoomClosed *out, EventBatch *events, AppError *error)
{
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    /* Bước 1: Xác thực phiên. Sau đó chỉ chủ phòng mới có quyền yêu cầu kết thúc phòng. */
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    ExamRecord exam = {0};
    RoomClosed result = {.exam_id=id};
    code = require_room_owner_tx(services->db, user, id, NULL);
    if (code == APP_OK) code = repo_exam_find_tx(services, id, &exam, NULL);
    /* Bước 2: Phòng chưa bắt đầu trả lỗi. Phòng đã kết thúc trả lại thời điểm cũ để bấm đóng lần
     * nữa không thay đổi kết quả.
     */
    if (code == APP_OK && exam.status == STATUS_WAITING) code = APP_ROOM_NOT_STARTED;
    if (code == APP_OK && exam.status == STATUS_FINISHED) result.closed_at = exam.closed_at.value;
    /* Bước 3: Với phòng đang chạy, dùng thời điểm hiện tại để đóng. So với deadline để phân biệt
     * hết giờ và chủ phòng chủ động đóng.
     */
    if (code == APP_OK && exam.status == STATUS_RUNNING) {
        const bool expired = now >= exam.deadline_at.value;
        result.closed_at = now;
        code = service_exam_close_with_events_tx(services, &exam, result.closed_at,
                                        expired ? CLOSE_TIMEOUT : CLOSE_ROOM_CLOSED, &pending);
    }
    exam_record_free(&exam);
    /* Bước 4: Commit trước khi trả thời điểm đóng và bàn giao thông báo kết quả. */
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    return code;
}

/**
 * @brief Kiểm tư cách thành viên và lấy một trang kết quả của phòng đã kết thúc.
 * @par Luồng gọi
 * handle_get_room_results() → service_room_get_results() → service_exam_finalize_due_tx() → repo_room_results_page_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] in ID phòng và tham số phân trang do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận trang kết quả của các thành viên khi thao tác có kết
 *   quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_room_get_results(ServiceContext *services, const RequestContext *context, const RoomPageInput *in,
                               int64_t now, RoomResultPage *out, EventBatch *events, AppError *error)
{
    if (!in || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    /* Bước 1: Lấy người xem từ phiên. Mã phòng trong request chỉ xác định dữ liệu cần đọc, không
     * cấp quyền xem.
     */
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    RoomResultPage result = {0};
    /* Bước 2: Kiểm tra tư cách thành viên và xử lý hạn của phòng. Tầng truy vấn trả
     * APP_RESULTS_NOT_READY nếu phòng vẫn chưa kết thúc.
     */
    code = require_room_member_tx(services->db, user, in->exam_id, NULL);
    if (code == APP_OK) code = service_exam_finalize_due_tx(services, in->exam_id, now, &pending, NULL);
    if (code == APP_OK) code = repo_room_results_page_tx(services->db, in, &result, NULL);
    /* Bước 3: Commit rồi trả một trang kết quả. Nếu thất bại, dọn các dòng đã dựng và bỏ sự kiện
     * chưa công bố.
     */
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_result_page_free(&result);
    return code;
}
