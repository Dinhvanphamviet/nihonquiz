/**
 * @file exam_timer.c
 * @author Nguyễn Minh Quân
 * @brief Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 */

#include "exam_internal.h"
#include "exam_plan.h"
#include <stdlib.h>

/**
 * @brief Thêm bài thi sự kiện.
 * @par Luồng gọi
 * save_answer() / service_exam_submit() / add_close_events() → exam_add_event().
 *
 * @par Các bước xử lý
 * Bước 1: Mở rộng EventBatch và thêm sự kiện nội bộ.
 * Bước 2: Khi không cấp phát được, giải phóng payload sự kiện và trả lỗi.
 *
 * @param[in,out] batch Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần đã
 *   commit.
 * @param[in] event Sự kiện kèm phạm vi người nhận do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode exam_add_event(EventBatch *batch, DomainEvent event)
{
    if (batch->count >= SIZE_MAX / sizeof event - 1) return APP_INTERNAL_ERROR;
    DomainEvent *items = realloc(batch->items, (batch->count + 1) * sizeof *items);
    if (!items) return APP_INTERNAL_ERROR;
    batch->items = items;
    batch->items[batch->count++] = event;
    return APP_OK;
}

/**
 * @brief Thêm đóng <code>events</code>.
 * @par Luồng gọi
 * exam_emit_practice_closed() / service_exam_close_with_events_tx() → add_close_events().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper exam_add_event().
 *
 * @param[in] exam Bản ghi bài thi từ SQLite, gồm cấu hình và các mốc thời gian do bên gọi
 *   cung cấp.
 * @param[in] at Giá trị <code>at</code> do bên gọi truyền vào.
 * @param[in] reason Giá trị lý do do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode add_close_events(const ExamRecord *exam, int64_t at, CloseReason reason, EventBatch *out)
{
    DomainEvent event = {
        .audience = exam->mode == MODE_ROOM ? AUDIENCE_ROOM_MEMBERS : AUDIENCE_USER,
        .target_id = exam->mode == MODE_ROOM ? exam->exam_id : exam->owner_id,
        .payload = {.type = EVENT_EXAM_CLOSED, .data.exam_closed = {exam->exam_id, at, reason}}
    };
    AppErrorCode code = exam_add_event(out, event);
    if (code == APP_OK && exam->mode == MODE_ROOM)
        code = exam_add_event(out, (DomainEvent){.audience = AUDIENCE_ALL_AUTHENTICATED,
                                               .payload.type = EVENT_ROOM_LIST_UPDATED});
    return code;
}

/**
 * @brief Gom thông báo về bài thi luyện tập <code>closed</code>.
 * @par Luồng gọi
 * service_exam_submit() → exam_emit_practice_closed().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper add_close_events().
 *
 * @param[in] exam Bản ghi bài thi từ SQLite, gồm cấu hình và các mốc thời gian do bên gọi
 *   cung cấp.
 * @param[in] at Giá trị <code>at</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode exam_emit_practice_closed(const ExamRecord *exam, int64_t at, EventBatch *out)
{ return add_close_events(exam, at, CLOSE_PRACTICE_SUBMITTED, out); }

/**
 * @brief Gom thông báo về bài thi kết quả.
 * @par Luồng gọi
 * service_exam_submit() → service_exam_emit_result_tx() → repo_attempt_result_load_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Truy vấn/ghi dữ liệu qua repo_attempt_result_load_tx() trong transaction hiện hành.
 * Bước 2: Giải phóng kết quả tạm (result_free).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode service_exam_emit_result_tx(ServiceContext *services, int64_t id, int64_t user, EventBatch *out)
{
    DomainEvent event = {.audience = AUDIENCE_USER, .target_id = user, .payload.type = EVENT_ATTEMPT_SUBMITTED};
    Result *result = &event.payload.data.attempt_submitted;
    AppErrorCode code = repo_attempt_result_load_tx(services, id, user, result, NULL);
    if (code == APP_OK) code = exam_add_event(out, event);
    if (code != APP_OK) result_free(result);
    return code;
}

/**
 * @brief Đóng bài thi <code>with</code> <code>events</code>.
 * @par Luồng gọi
 * service_exam_finalize_due_tx() → service_exam_close_with_events_tx() → repo_exam_close_tx() → repo_attempt_result_load_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] exam Bản ghi bài thi từ SQLite, gồm cấu hình và các mốc thời gian do bên gọi
 *   cung cấp.
 * @param[in] at Giá trị <code>at</code> do bên gọi truyền vào.
 * @param[in] reason Giá trị lý do do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode service_exam_close_with_events_tx(ServiceContext *services, const ExamRecord *exam, int64_t at,
                                           CloseReason reason, EventBatch *out)
{
    if (!exam_has_tx(services)) return APP_INVALID_STATE;
    if (!exam || !out) return APP_INVALID_PAYLOAD;
    const int64_t id = exam->exam_id;
    AppErrorCode code = APP_OK;
    /* Giữ ID người chưa nộp trước khi trigger hoàn tất các lượt còn mở. */
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    /* Lấy danh sách người chưa nộp trước khi đóng. Nếu đọc sau lúc chốt, không còn phân biệt được
     * ai cần nhận thông báo nộp tự động.
     */
    int rc = sqlite3_prepare_v2(services->db, "SELECT user_id FROM attempts WHERE exam_id=?1 "
                                              "AND submitted_at IS NULL ORDER BY user_id", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    size_t first = out->count;
    if (rc == SQLITE_OK)
        while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW)
            code = exam_add_event(out, (DomainEvent){
                .audience = AUDIENCE_USER, .target_id = sqlite3_column_int64(stmt, 0),
                .payload.type = EVENT_ATTEMPT_SUBMITTED});
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) code = exam_sql(rc);
    /* Chốt phòng và các lượt còn mở. Sau đó đọc điểm của từng người vừa được chốt vào sự kiện đã
     * giữ chỗ.
     */
    if (code == APP_OK) code = repo_exam_close_tx(services, id, at, NULL);
    for (size_t i = first; code == APP_OK && i < out->count; ++i)
        code = repo_attempt_result_load_tx(services, id, out->items[i].target_id,
                                      &out->items[i].payload.data.attempt_submitted, NULL);
    if (code == APP_OK) code = add_close_events(exam, at, reason, out);
    /* Nếu lỗi, chỉ hủy các sự kiện thêm trong lần gọi này. first là số sự kiện có sẵn trước khi
     * hàm bắt đầu.
     */
    if (code != APP_OK) {
        for (size_t i = first; i < out->count; ++i)
            if (out->items[i].payload.type == EVENT_ATTEMPT_SUBMITTED)
                result_free(&out->items[i].payload.data.attempt_submitted);
        out->count = first;
    }
    return code;
}

/**
 * @brief Đóng đề đã tới hạn trong transaction ghi của bên gọi; thêm event nếu thực sự đóng.
 * @par Luồng gọi
 * service_get_exam_answers() / service_exam_begin_owned() / service_exam_finish_request() → service_exam_finalize_due_tx() → repo_exam_find_tx() → service_exam_close_with_events_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 * Bước 2: Truy vấn/ghi dữ liệu qua repo_exam_find_tx() trong transaction hiện hành.
 * Bước 3: Gọi service_exam_close_with_events_tx() để kiểm điều kiện và điều phối nghiệp vụ.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode service_exam_finalize_due_tx(ServiceContext *services, int64_t id, int64_t now, EventBatch *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!out || now < 0 || now > NQ_MAX_SAFE_INTEGER) return exam_error(error, APP_INVALID_PAYLOAD);
    ExamRecord exam = {0};
    AppErrorCode code = repo_exam_find_tx(services, id, &exam, NULL);
    /* Chỉ đóng khi bài đang chạy và đã tới hạn. Lần quét sau gặp bài đóng rồi sẽ bỏ qua việc
     * chốt.
     */
    if (code == APP_OK && exam.status == STATUS_RUNNING && exam.deadline_at.has_value && now >= exam.deadline_at.value)
        code = service_exam_close_with_events_tx(services, &exam, now, CLOSE_TIMEOUT, out);
    exam_record_free(&exam);
    return exam_error(error, code);
}

/**
 * @brief Tính hoặc chuyển kích thước câu trong đề chờ dùng trong
 *   luồng làm và chấm bài thi.
 * @par Luồng gọi
 * service_exam_start_tx() → draft_questions_fit().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode draft_questions_fit(ServiceContext *services, int64_t id)
{
    sqlite3_stmt *stmt = NULL;
    const char *query = "SELECT g.position,g.payload_json,s.position,s.section_code,s.duration_seconds,"
        "coalesce((SELECT sum(x.duration_seconds) FROM exam_sections x WHERE x.exam_id=s.exam_id "
        "AND x.position<s.position),0) FROM exam_snapshots g JOIN exam_sections s ON s.exam_id=g.exam_id "
        "AND s.position=g.section_position WHERE g.exam_id=?1";
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    int rc = sqlite3_prepare_v2(services->db, query, -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    AppErrorCode code = APP_OK;
    if (rc == SQLITE_OK)
        while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            int section = exam_enum((const char *)sqlite3_column_text(stmt, 3), exam_section_codes, 5);
            if (section < 0) { code = APP_INTERNAL_ERROR; break; }
            Section part = {sqlite3_column_int64(stmt, 2), (SectionCode)section,
                            sqlite3_column_int64(stmt, 4), sqlite3_column_int64(stmt, 5)};
            const char *payload = (const char *)sqlite3_column_text(stmt, 1);
            code = exam_plan_question_fits((StringView){payload, (size_t)sqlite3_column_bytes(stmt, 1)},
                                        sqlite3_column_int64(stmt, 0), &part);
        }
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return code == APP_OK ? exam_sql(rc) : code;
}

/**
 * @brief Ghi thời điểm bắt đầu và gom thông báo bắt đầu cho thành viên phòng.
 * @par Luồng gọi
 * service_start_practice() / service_room_start() → service_exam_start_tx() → repo_exam_find_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode service_exam_start_tx(ServiceContext *services, int64_t id, int64_t now, EventBatch *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!out || now < 0 || now > NQ_MAX_SAFE_INTEGER) return exam_error(error, APP_INVALID_PAYLOAD);
    ExamRecord exam = {0};
    /* Bước 1: Phòng phải đang chờ, giờ bắt đầu không trước giờ tạo và giờ bắt đầu cộng thời lượng
     * phải nằm trong giới hạn.
     */
    AppErrorCode code = repo_exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK && (exam.status != STATUS_WAITING || now < exam.created_at ||
                          exam.config.duration_seconds.value > NQ_MAX_SAFE_INTEGER - now))
        code = APP_INVALID_STATE;
    sqlite3_stmt *stmt = NULL;
    int rc = SQLITE_OK;
    /* Bước 2: Kiểm các nhóm đã lưu rồi ghi started_at. Snapshot phải có sẵn trước khi chuyển sang
     * đang thi.
     */
    if (code == APP_OK) code = draft_questions_fit(services, id);
    if (code == APP_OK) {
        rc = sqlite3_prepare_v2(services->db, "UPDATE exams SET started_at=?2 WHERE id=?1", -1, &stmt, NULL);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, now);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        code = (rc & 0xff) == SQLITE_CONSTRAINT ? APP_INVALID_STATE : exam_sql(rc);
    }
    /* Bước 3: Gom thông báo bắt đầu cho thành viên. Hạn thi chung bằng giờ bắt đầu cộng thời
     * lượng. Sự kiện chỉ ra mạng sau khi giao dịch commit.
     */
    if (code == APP_OK && exam.mode == MODE_ROOM) {
        code = exam_add_event(out, (DomainEvent){.audience = AUDIENCE_ROOM_MEMBERS,.target_id=id,
            .payload = {.type=EVENT_EXAM_STARTED,.data.exam_started={id, now, now+exam.config.duration_seconds.value}}});
        if (code == APP_OK)
            code = exam_add_event(out, (DomainEvent){.audience=AUDIENCE_ALL_AUTHENTICATED,.payload.type=EVENT_ROOM_LIST_UPDATED});
    }
    exam_record_free(&exam);
    return exam_error(error, code);
}

/**
 * @brief Tính hoặc chuyển <code>sections</code> đã thay đổi dùng trong luồng làm và chấm bài
 *   thi.
 * @par Luồng gọi
 * service_exam_timer_tick() → sections_changed().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] previous Giá trị <code>previous</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode sections_changed(ServiceContext *services, int64_t now, int64_t previous, EventBatch *out)
{
    /* Chọn phần vừa mở kể từ lần quét trước và vẫn còn thời gian làm. Mỗi lượt chưa nộp nhận
     * riêng thông báo đổi phần.
     */
    const char *sql = "SELECT e.id,a.user_id,s.position,e.started_at+s.start_offset_seconds,"
        "e.started_at+s.start_offset_seconds+s.duration_seconds FROM exams e "
        "JOIN exam_section_payload s ON s.exam_id=e.id JOIN attempts a ON a.exam_id=e.id "
        "WHERE e.closed_at IS NULL AND e.deadline_at>?1 AND a.submitted_at IS NULL AND s.position>1 "
        "AND e.started_at+s.start_offset_seconds>?2 AND e.started_at+s.start_offset_seconds<=?1 "
        "AND ?1<e.started_at+s.start_offset_seconds+s.duration_seconds ORDER BY e.id,a.user_id";
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(services->db, sql, -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, now);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, previous);
    AppErrorCode code = APP_OK;
    if (rc == SQLITE_OK)
        while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW)
            code = exam_add_event(out, (DomainEvent){.audience=AUDIENCE_USER,.target_id=sqlite3_column_int64(stmt,1),
                .payload={.type=EVENT_SECTION_CHANGED,.data.section_changed={
                    sqlite3_column_int64(stmt,0),sqlite3_column_int64(stmt,2),
                    sqlite3_column_int64(stmt,3),sqlite3_column_int64(stmt,4)}}});
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return code == APP_OK ? exam_sql(rc) : code;
}

/**
 * @brief Chốt bài thi quá hạn.
 * @par Luồng gọi
 * service_exam_timer_tick() → service_exam_finalize_overdue_tx() → service_exam_finalize_due_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] rooms_only Giá trị <code>rooms</code> <code>only</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_finalize_overdue_tx(ServiceContext *services, int64_t now, bool rooms_only, EventBatch *out)
{
    if (!exam_has_tx(services)) return APP_INVALID_STATE;
    AppErrorCode code = APP_OK;
    /* Đặt lại con trỏ truy vấn trước khi sửa bảng exams trong cùng giao dịch. */
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(services->db, "SELECT id FROM exams WHERE started_at IS NOT NULL "
        "AND closed_at IS NULL AND deadline_at<=?1 AND (?2=0 OR mode='room') ORDER BY deadline_at,id LIMIT 1", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, now);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 2, rooms_only);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    while (code == APP_OK && rc == SQLITE_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        /* Truy vấn lấy một bài mỗi lần. Reset statement trước khi chốt bài đó để lượt tiếp theo
         * đọc được hàng quá hạn kế tiếp.
         */
        int64_t id = sqlite3_column_int64(stmt, 0);
        rc = sqlite3_reset(stmt);
        if (rc == SQLITE_OK) code = service_exam_finalize_due_tx(services, id, now, out, NULL);
    }
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return code == APP_OK ? exam_sql(rc) : code;
}

/**
 * @brief Gộp bài thi phòng thi danh sách <code>events</code>.
 * @par Luồng gọi
 * service_exam_timer_tick() → exam_coalesce_room_list_events().
 *
 * @par Các bước xử lý
 * Bước 1: Hoàn tất cập nhật các trường trạng thái trong hàm.
 *
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 */
void exam_coalesce_room_list_events(EventBatch *events)
{
    size_t kept = 0;
    bool rooms_changed = false;
    for (size_t i = 0; i < events->count; ++i) {
        if (events->items[i].payload.type == EVENT_ROOM_LIST_UPDATED) rooms_changed = true;
        else events->items[kept++] = events->items[i];
    }
    if (rooms_changed)
        events->items[kept++] = (DomainEvent){.audience=AUDIENCE_ALL_AUTHENTICATED,.payload.type=EVENT_ROOM_LIST_UPDATED};
    events->count = kept;
}

/**
 * @brief Định kỳ chuyển phần và chốt các bài đã đến hạn.
 * @par Luồng gọi
 * net_run_timers() → service_exam_timer_tick() → service_exam_finalize_overdue_tx() → service_exam_finish().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_timer_tick(ServiceContext *services, int64_t now, EventBatch *out, AppError *error)
{
    if (!services || !services->db || !out || out->items || out->count || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return exam_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: Mở giao dịch ghi để xử lý các bài hết giờ và gom thông báo trong cùng lượt. */
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    /* Bước 2: Chốt các bài quá hạn trước. Sau đó tìm phần thi vừa chuyển bằng mốc quét trước và
     * thời điểm hiện tại.
     */
    code = service_exam_finalize_overdue_tx(services, now, false, &pending);
    if (code == APP_OK && services->exam_timer_observed && now > services->exam_timer_at)
        code = sections_changed(services, now, services->exam_timer_at, &pending);
    if (code == APP_OK) exam_coalesce_room_list_events(&pending);
    /* Bước 3: Chỉ ghi nhớ mốc quét mới khi commit thành công. Nếu lỗi, lần sau vẫn có thể rà lại
     * từ mốc trước.
     */
    code = service_exam_finish(services, code, &pending, out, error);
    if (code == APP_OK && (!services->exam_timer_observed || now > services->exam_timer_at)) {
        services->exam_timer_observed = true;
        services->exam_timer_at = now;
    }
    return code;
}
