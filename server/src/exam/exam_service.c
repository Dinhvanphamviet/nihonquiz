/**
 * @file exam_service.c
 * @author Nguyễn Minh Quân
 * @brief Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 */

#include "exam_internal.h"
#include "permissions.h"
#include "clock.h"

/**
 * @brief Tính hoặc chuyển bài thi <code>current</code> phần thi dùng trong luồng làm và chấm
 *   bài thi.
 * @par Luồng gọi
 * service_exam_get_state_tx() / service_exam_require_active_section_tx() → exam_current_section().
 *
 * @param[in] exam Bản ghi bài thi từ SQLite, gồm cấu hình và các mốc thời gian do bên gọi
 *   cung cấp.
 * @param[in] sections Các phần thi của cấu hình; nếu tham số là số, đây là số phần được phép
 *   khi ghép.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phần thi hiện hành và mốc mở, đóng của phần khi thao tác
 *   có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_EXAM_NOT_STARTED khi bài thi chưa bắt đầu; APP_SECTION_NOT_ACTIVE khi phần thi không
 *   mở; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode exam_current_section(const ExamRecord *exam, const SectionList *sections, int64_t now,
                                   SectionWindow *out, AppError *error)
{
    if (!exam || !sections || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: Chặn bài chưa mở, đã tới hạn hoặc đã đóng. Các nhánh trả mã riêng để handler biết
     * vì sao thao tác không thực hiện được.
     */
    if (!exam->started_at.has_value || now < exam->started_at.value) return exam_error(error, APP_EXAM_NOT_STARTED);
    if (exam->deadline_at.has_value && now >= exam->deadline_at.value)
        return exam_error(error, APP_EXAM_EXPIRED);
    if (exam->closed_at.has_value) return exam_error(error, APP_EXAM_CLOSED);
    /* Bước 2: Dùng số giây đã trôi qua để tìm phần đang mở. Nếu phần đầu kéo dài 600 giây thì
     * đúng giây 600 đã thuộc phần sau, nếu phần đó có trong đề.
     */
    int64_t elapsed = now - exam->started_at.value;
    for (size_t i = 0; i < sections->count; ++i) {
        Section part = sections->items[i];
        if (elapsed >= part.start_offset_seconds && elapsed - part.start_offset_seconds < part.duration_seconds) {
            *out = (SectionWindow){part, exam->started_at.value + part.start_offset_seconds,
                                  exam->started_at.value + part.start_offset_seconds + part.duration_seconds};
            return exam_error(error, APP_OK);
        }
    }
    return exam_error(error, APP_SECTION_NOT_ACTIVE);
}

/**
 * @brief Bắt đầu bài thi thuộc quyền sở hữu.
 * @par Luồng gọi
 * service_exam_get_state() / service_exam_get_section() / save_answer() → service_exam_begin_owned() → service_exam_finalize_due_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] user_id ID tài khoản mà thao tác đang áp dụng.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_begin_owned(ServiceContext *services, const RequestContext *context, int64_t id,
                               int64_t now, int64_t *user_id, EventBatch *events)
{
    if (!services || !services->db || !context || !user_id || !events || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return APP_INVALID_PAYLOAD;
    /* Bước 1: Mở giao dịch ghi vì kiểm hạn có thể dẫn đến chốt bài. */
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return code;
    User user = {0};
    /* Bước 2: Lấy tài khoản từ phiên rồi kiểm quyền sở hữu theo cặp user_id và exam_id. Sau đó
     * đồng bộ hạn trước khi cho request tiếp tục.
     */
    code = require_authenticated_tx(services, context, now, &user, NULL);
    if (code == APP_OK) code = require_attempt_owner_tx(services->db, user.id, id, NULL);
    if (code == APP_OK) code = service_exam_finalize_due_tx(services, id, now, events, NULL);
    /* Bước 3: Giao ID người làm nếu các bước đều hợp lệ. Khi lỗi, rollback và bỏ sự kiện chưa
     * được lưu.
     */
    if (code == APP_OK) *user_id = user.id;
    else { database_rollback(services->db); event_batch_free(events); }
    user_free(&user);
    return code;
}

/**
 * @brief Hoàn tất bài thi.
 * @par Luồng gọi
 * service_exam_finish_request() / service_exam_get_state() / service_exam_submit() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[in,out] pending Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode service_exam_finish(ServiceContext *services, AppErrorCode code, EventBatch *pending, EventBatch *out, AppError *error)
{
    /* Bước 1: Chỉ thử commit khi nghiệp vụ thành công. Nếu commit lỗi, ghi mã lỗi cố định để theo
     * dõi.
     */
    if (code == APP_OK) {
        code = database_commit(services->db);
        if (code != APP_OK)
            logger_write(services->logger, LOG_ERROR, LOG_APPLICATION, NULL,
                         (StringView){"database_commit_failed", sizeof "database_commit_failed" - 1});
        if (code == APP_OK) {
            /* Chuyển quyền sở hữu lô sự kiện sau khi commit. Đặt pending về rỗng để phía gọi
             * không giải phóng cùng một lô hai lần.
             */
            *out = *pending;
            *pending = (EventBatch){0};
            return exam_error(error, APP_OK);
        }
    }
    if (code == APP_INTERNAL_ERROR || code == APP_SERVER_BUSY)
        logger_write(services->logger, LOG_ERROR, LOG_APPLICATION, NULL,
                     (StringView){"exam_transaction_failed", sizeof "exam_transaction_failed" - 1});
    /* Bước 2: Khi thất bại, hủy giao dịch và dọn sự kiện tạm. Client khác không nhận thông báo về
     * thay đổi chưa được lưu.
     */
    database_rollback(services->db);
    event_batch_free(pending);
    return exam_error(error, code);
}

/**
 * @brief Hoàn tất bài thi yêu cầu.
 * @par Luồng gọi
 * service_exam_get_section() / save_answer() → service_exam_finish_request() → service_exam_finish() → service_exam_finalize_due_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[in,out] pending Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode service_exam_finish_request(ServiceContext *services, int64_t id, int64_t now, AppErrorCode code,
                                  EventBatch *pending, EventBatch *out, AppError *error)
{
    /* Bước 1: Chốt hoặc hủy giao dịch của request. Chỉ lỗi hết giờ mới cần mở giao dịch mới để xử
     * lý việc đóng bài.
     */
    code = service_exam_finish(services, code, pending, out, error);
    if (code != APP_EXAM_EXPIRED) return code;

    /* Transaction của request đã rollback. Hoàn tất timeout độc lập trước khi trả lỗi. */
    /* Bước 2: Chốt bài quá hạn bằng giao dịch riêng. Nếu việc chốt thành công, request ban đầu
     * vẫn nhận APP_EXAM_EXPIRED.
     */
    code = database_begin_immediate(services->db);
    if (code != APP_OK) return exam_error(error, code);
    code = service_exam_finalize_due_tx(services, id, now, pending, NULL);
    code = service_exam_finish(services, code, pending, out, error);
    return code == APP_OK ? exam_error(error, APP_EXAM_EXPIRED) : code;
}

/**
 * @brief Lấy trạng thái bài thi.
 * @par Luồng gọi
 * service_exam_get_state() → service_exam_get_state_tx() → repo_exam_find_tx() → repo_attempt_find_tx() → repo_exam_sections_load_tx() → repo_attempt_result_load_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận trạng thái bài thi, phần thi và lượt của người đang làm
 *   khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode service_exam_get_state_tx(ServiceContext *services, int64_t user, int64_t id, int64_t now,
                               ExamState *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    ExamRecord exam = {0};
    AttemptRecord attempt = {0};
    SectionList parts = {0};
    ExamState state = {0};
    /* Bước 1: Đọc thông tin chung của đề và lượt riêng của người dùng. Các phần thi được tải sau
     * khi bài có giờ bắt đầu.
     */
    AppErrorCode code = repo_exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) code = repo_attempt_find_tx(services, id, user, &attempt, NULL);
    if (code == APP_OK && exam.started_at.has_value) code = repo_exam_sections_load_tx(services, id, &parts, NULL);
    if (code == APP_OK) {
        /* Bước 2: Ghép dữ liệu chung và riêng vào state. Chuyển quyền sở hữu cấu hình để
         * exam_record_free không giải phóng vùng nhớ mới bàn giao.
         */
        state = (ExamState){.exam_id=id,.mode=exam.mode,.status=exam.status,.config=exam.config,
            .question_count=exam.question_count,.created_at=exam.created_at,.started_at=exam.started_at,
            .deadline_at=exam.deadline_at,.closed_at=exam.closed_at,.sections=parts.items,.section_count=parts.count,
            .attempt=attempt.state};
        exam.config = (ExamConfig){0};
        SectionWindow current = {0};
        if (exam_current_section(&exam, &parts, now, &current, NULL) == APP_OK)
            state.current_section_position = (NullableInt){true,current.section.position};
        /* Bước 3: Chỉ đọc kết quả cá nhân khi lượt đã nộp. Lượt còn mở chỉ có trạng thái để
         * client tiếp tục làm bài.
         */
        if (attempt.state.submitted_at.has_value) {
            code = repo_attempt_result_load_tx(services, id, user, &state.result, NULL);
            state.has_result = code == APP_OK;
        }
    }
    exam_record_free(&exam);
    if (code == APP_OK) *out = state;
    else exam_state_free(&state);
    return exam_error(error, code);
}

/**
 * @brief Kiểm quyền đối với bài thi đang hoạt động phần thi.
 * @par Luồng gọi
 * service_exam_get_section() / save_answer() → service_exam_require_active_section_tx() → repo_exam_find_tx() → repo_attempt_find_tx() → repo_exam_sections_load_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Truy vấn/ghi dữ liệu qua repo_exam_find_tx() trong transaction hiện hành.
 * Bước 2: Truy vấn/ghi dữ liệu qua repo_attempt_find_tx() trong transaction hiện hành.
 * Bước 3: Truy vấn/ghi dữ liệu qua repo_exam_sections_load_tx() trong transaction hiện hành.
 * Bước 4: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phần thi hiện hành và mốc mở, đóng của phần khi thao tác
 *   có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_ATTEMPT_SUBMITTED khi lượt đã nộp; mã từ bước
 *   được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_require_active_section_tx(ServiceContext *services, int64_t user, int64_t id, int64_t now,
                                             SectionWindow *out, AppError *error)
{
    ExamRecord exam = {0};
    AttemptRecord attempt = {0};
    SectionList parts = {0};
    AppErrorCode code = repo_exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) code = repo_attempt_find_tx(services, id, user, &attempt, NULL);
    if (code == APP_OK && exam.started_at.has_value) code = repo_exam_sections_load_tx(services, id, &parts, NULL);
    /* Kiểm thời điểm theo bố cục đề đã chốt. Dù phòng vẫn còn giờ, người đã nộp không được sửa
     * đáp án hoặc tiếp tục đọc phần như khi đang làm.
     */
    if (code == APP_OK) code = exam_current_section(&exam, &parts, now, out, NULL);
    if (code == APP_OK && attempt.state.submitted_at.has_value) code = APP_ATTEMPT_SUBMITTED;
    section_list_free(&parts);
    exam_record_free(&exam);
    return exam_error(error, code);
}

/**
 * @brief Kiểm quyền đối với bài thi <code>review</code>.
 * @par Luồng gọi
 * service_exam_get_section() → service_exam_require_review_tx() → repo_exam_find_tx() → repo_attempt_find_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Truy vấn/ghi dữ liệu qua repo_exam_find_tx() trong transaction hiện hành.
 * Bước 2: Truy vấn/ghi dữ liệu qua repo_attempt_find_tx() trong transaction hiện hành.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return APP_OK khi bước xử lý thành công; APP_FORBIDDEN khi người gọi không có quyền; mã từ
 *   bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_require_review_tx(ServiceContext *services, int64_t user, int64_t id)
{
    ExamRecord exam = {0};
    AttemptRecord attempt = {0};
    AppErrorCode code = repo_exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) code = repo_attempt_find_tx(services, id, user, &attempt, NULL);
    /* Chặn xem lại trước khi đóng đề hoặc nộp bài. Với luyện tập, người xem còn phải là chủ lượt thi. */
    if (code == APP_OK && ((exam.mode == MODE_PRACTICE && exam.owner_id != user) || !exam.closed_at.has_value ||
        !attempt.state.submitted_at.has_value)) code = APP_FORBIDDEN;
    exam_record_free(&exam);
    return code;
}

/**
 * @brief Kiểm tra bài thi <code>events</code> <code>ready</code>.
 * @par Luồng gọi
 * service_exam_get_state() / service_exam_get_section() / save_answer() → exam_events_ready().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra con trỏ EventBatch tồn tại.
 * Bước 2: Chỉ chấp nhận batch chưa sở hữu mảng sự kiện và có count bằng 0.
 *
 * @param[in] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần đã
 *   commit.
 * @return true khi hoàn thành việc đọc hoặc ghi được yêu cầu; false khi không thể hoàn thành.
 */
bool exam_events_ready(const EventBatch *events)
{ return events && !events->items && !events->count; }

/**
 * @brief Lấy trạng thái bài thi.
 * @par Luồng gọi
 * handle_get_exam() → service_exam_get_state() → service_exam_begin_owned() → service_exam_get_state_tx() → service_exam_finish().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 * Bước 2: Gọi service_exam_begin_owned() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 3: Gọi service_exam_get_state_tx() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 4: Gọi service_exam_finish() để kiểm điều kiện và điều phối nghiệp vụ.
 * Bước 5: Giải phóng trạng thái bài thi tạm (exam_state_free).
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
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_get_state(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                             ExamState *out, EventBatch *events, AppError *error)
{
    if (!out || !exam_events_ready(events)) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    EventBatch pending = {0};
    AppErrorCode code = service_exam_begin_owned(services, context, id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    ExamState result = {0};
    code = service_exam_get_state_tx(services, user, id, now, &result, NULL);
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else exam_state_free(&result);
    return code;
}

/**
 * @brief Trả câu của chính người gọi trong phần đang mở hoặc chế độ xem lại được phép.
 * @par Luồng gọi
 * handle_get_exam_section() → service_exam_get_section() → service_exam_begin_owned() → service_exam_require_review_tx() → service_exam_require_active_section_tx() → repo_exam_questions_page_tx() → service_exam_finish_request().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] in ID bài, vị trí phần và mốc trang câu do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận các câu thuộc một trang của phần thi khi thao tác
 *   có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_SECTION_NOT_ACTIVE khi phần thi không mở; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_get_section(ServiceContext *services, const RequestContext *context, const QuestionPageInput *in,
                               int64_t now, QuestionPage *out, EventBatch *events, AppError *error)
{
    if (!in || !out || !exam_events_ready(events)) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    EventBatch pending = {0};
    /* Bước 1: Kiểm phiên và xác định người sở hữu lượt thi từ kết nối. */
    AppErrorCode code = service_exam_begin_owned(services, context, in->exam_id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    SectionWindow section = {0};
    QuestionPage result = {0};
    /* Bước 2: Kiểm quyền xem lại hoặc so vị trí phần được yêu cầu với phần đang mở theo thời gian
     * server.
     */
    if (in->review) code = service_exam_require_review_tx(services, user, in->exam_id);
    else {
        code = service_exam_require_active_section_tx(services, user, in->exam_id, now, &section, NULL);
        if (code == APP_OK && section.section.position != in->section_position) code = APP_SECTION_NOT_ACTIVE;
    }
    /* Bước 3: Đọc đúng trang câu hỏi theo exam_id và user. Hai thành viên cùng phòng có thể nhận
     * nội dung câu khác nhau.
     */
    if (code == APP_OK) code = repo_exam_questions_page_tx(services, user, in, &result, NULL);
    /* Bước 4: Chốt giao dịch rồi bàn giao trang kết quả. Nếu thất bại, dọn trang vừa dựng. */
    code = service_exam_finish_request(services, in->exam_id, now, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else question_page_free(&result);
    return code;
}

/**
 * @brief Kiểm câu, phương án và mốc thời gian rồi lưu hoặc bỏ lựa chọn của đúng người làm.
 * @par Luồng gọi
 * service_exam_update_answer() / service_exam_clear_answer() → save_answer() → service_exam_begin_owned() → service_exam_require_active_section_tx() → repo_exam_answer_target_tx() → repo_answer_upsert_tx() → repo_answer_delete_tx() → repo_attempt_find_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] position Vị trí câu trong bản đề đã chốt của người đang làm, lấy từ yêu cầu lưu
 *   hoặc bỏ đáp án.
 * @param[in] option Phương án do client chọn; nếu không có giá trị thì xóa lựa chọn đã lưu.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận vị trí, lựa chọn đã lưu và phiên bản đáp án mới khi thao
 *   tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; APP_SECTION_NOT_ACTIVE khi phần
 *   thi không mở; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode save_answer(ServiceContext *services, const RequestContext *context, int64_t id, int64_t position,
                                NullableInt option, int64_t now, AnswerMutation *out, EventBatch *events, AppError *error)
{
    if (!out || !exam_events_ready(events) || position < 1 || position > NQ_MAX_SAFE_INTEGER ||
        (option.has_value && (option.value < 1 || option.value > NQ_MAX_SAFE_INTEGER)))
        return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    EventBatch pending = {0};
    /* Bước 1: Lấy người làm từ phiên rồi kiểm tra họ có sở hữu lượt thi này. */
    AppErrorCode code = service_exam_begin_owned(services, context, id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    SectionWindow section = {0};
    AttemptRecord attempt = {0};
    /* Bước 2: Kiểm phần đang thi và vị trí câu, phương án theo đề riêng của người đó. */
    code = service_exam_require_active_section_tx(services, user, id, now, &section, NULL);
    if (code == APP_OK) code = repo_exam_answer_target_tx(services, id, user, section.section.position, position, option);
    /* Bước 3: Có lựa chọn thì ghi hoặc đổi. Không có lựa chọn thì xóa đáp án đang lưu. */
    if (code == APP_OK) {
        code = option.has_value
            ? repo_answer_upsert_tx(services, user, &(AnswerUpdateInput){id,position,option.value}, NULL)
            : repo_answer_delete_tx(services, user, &(AnswerClearInput){id,position}, NULL);
        const bool changed = code == APP_OK && sqlite3_changes(services->db) > 0;
        /* Bước 4: Kiểm lại đồng hồ khi ghi có thể vừa chạm hạn hoặc trigger báo ràng buộc. Không
         * xác nhận một thay đổi đã quá giờ.
         */
        const bool time_guard_failed = code == APP_INTERNAL_ERROR &&
            (sqlite3_extended_errcode(services->db) & 0xff) == SQLITE_CONSTRAINT;
        /* DELETE có thể tác động 0 dòng và không chạy trigger thời gian của SQLite. */
        if (code == APP_OK || time_guard_failed) {
            const int64_t current = clock_unix_seconds();
            if (current < 0) code = APP_INTERNAL_ERROR;
            else if (current >= section.deadline_at) {
                now = current;
                SectionWindow latest = {0};
                AppErrorCode active = service_exam_require_active_section_tx(services, user, id, now, &latest, NULL);
                if (active != APP_OK) code = active;
                else if (latest.section.position != section.section.position) code = APP_SECTION_NOT_ACTIVE;
            }
        }
        /* Đọc lại số phiên bản đáp án từ lượt làm. Nếu đáp án không thay đổi, ví dụ xóa câu chưa
         * từng chọn, vẫn trả phiên bản hiện tại nhưng không phát ATTEMPT_UPDATED.
         */
        if (code == APP_OK) code = repo_attempt_find_tx(services, id, user, &attempt, NULL);
        if (code == APP_OK && changed)
            code = exam_add_event(&pending, (DomainEvent){.audience=AUDIENCE_USER,.target_id=user,
                .payload={.type=EVENT_ATTEMPT_UPDATED,.data.attempt_updated={id,attempt.state.answers_revision}}});
    }
    /* Bước 5: Kết thúc giao dịch và trả lựa chọn vừa lưu cùng phiên bản đáp án. */
    code = service_exam_finish_request(services, id, now, code, &pending, events, error);
    if (code == APP_OK) *out = (AnswerMutation){id,position,option,attempt.state.answers_revision};
    return code;
}

/**
 * @brief Cập nhật bài thi đáp án.
 * @par Luồng gọi
 * handle_update_answer() → service_exam_update_answer().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] in ID bài, vị trí câu và phương án cần lưu do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận vị trí, lựa chọn đã lưu và phiên bản đáp án mới khi thao
 *   tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_update_answer(ServiceContext *services, const RequestContext *context, const AnswerUpdateInput *in,
                                 int64_t now, AnswerMutation *out, EventBatch *events, AppError *error)
{
    if (!in) return exam_error(error, APP_INVALID_PAYLOAD);
    return save_answer(services, context, in->exam_id, in->position, (NullableInt){true,in->selected_option_position},
                       now, out, events, error);
}

/**
 * @brief Xóa bài thi đáp án.
 * @par Luồng gọi
 * handle_clear_answer() → service_exam_clear_answer().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] in ID bài và vị trí câu cần bỏ lựa chọn do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận vị trí, lựa chọn đã lưu và phiên bản đáp án mới khi thao
 *   tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_clear_answer(ServiceContext *services, const RequestContext *context, const AnswerClearInput *in,
                                int64_t now, AnswerMutation *out, EventBatch *events, AppError *error)
{
    if (!in) return exam_error(error, APP_INVALID_PAYLOAD);
    return save_answer(services, context, in->exam_id, in->position, (NullableInt){0}, now, out, events, error);
}

/**
 * @brief Chốt lượt một lần, lấy điểm từ bản đề đã phát và gom sự kiện báo kết quả.
 * @par Luồng gọi
 * handle_submit_exam() → service_exam_submit() → service_exam_begin_owned() → repo_exam_find_tx() → repo_attempt_find_tx() → repo_attempt_submit_tx() → service_exam_finalize_due_tx() → service_exam_emit_result_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận số câu đúng, tổng số câu và thời điểm chốt của một lượt
 *   khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_EXAM_NOT_STARTED khi bài thi chưa bắt đầu; mã từ bước được gọi nếu lỗi phát sinh ở
 *   đó.
 */
AppErrorCode service_exam_submit(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                          Result *out, EventBatch *events, AppError *error)
{
    if (!out || !exam_events_ready(events)) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    EventBatch pending = {0};
    /* Bước 1: Xác thực quyền sở hữu rồi đọc đề và lượt làm hiện tại. */
    AppErrorCode code = service_exam_begin_owned(services, context, id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    ExamRecord exam = {0};
    AttemptRecord attempt = {0};
    Result result = {0};
    code = repo_exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) code = repo_attempt_find_tx(services, id, user, &attempt, NULL);
    /* Bước 2: Chỉ đóng dấu nộp nếu lượt còn mở. Nếu đã nộp từ trước, bỏ qua bước ghi và đọc lại
     * kết quả.
     */
    if (code == APP_OK && !attempt.state.submitted_at.has_value) {
        if (!exam.started_at.has_value || now < exam.started_at.value) code = APP_EXAM_NOT_STARTED;
        else code = repo_attempt_submit_tx(services, id, user, SUBMIT_MANUAL, now, NULL);
        const bool submitted = code == APP_OK;
        if (code == APP_INTERNAL_ERROR && (sqlite3_extended_errcode(services->db) & 0xff) == SQLITE_CONSTRAINT) {
            /* Nếu thao tác ghi vướng ràng buộc ngay lúc hết hạn, lấy lại giờ để cho luồng tự nộp
             * xử lý.
             */
            const int64_t current = clock_unix_seconds();
            if (exam.deadline_at.has_value && current >= exam.deadline_at.value)
                code = service_exam_finalize_due_tx(services, id, current, &pending, NULL);
        }
        if (submitted) code = service_exam_emit_result_tx(services, id, user, &pending);
        if (code == APP_OK && submitted && exam.mode == MODE_ROOM)
            code = exam_add_event(&pending, (DomainEvent){
                .audience = AUDIENCE_USER, .target_id = exam.owner_id,
                .payload = {.type = EVENT_ROOM_UPDATED, .data.room_updated = {id}}
            });
        if (code == APP_OK && submitted && exam.mode == MODE_PRACTICE) {
            code = repo_exam_close_tx(services, id, now, NULL);
            if (code == APP_OK) code = exam_emit_practice_closed(&exam, now, &pending);
        }
    }
    /* Bước 3: Đọc điểm theo bản đề của đúng người làm rồi commit. Bên gọi nhận kết quả sau khi
     * transaction thành công.
     */
    if (code == APP_OK) code = repo_attempt_result_load_tx(services, id, user, &result, NULL);
    exam_record_free(&exam);
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else result_free(&result);
    return code;
}
