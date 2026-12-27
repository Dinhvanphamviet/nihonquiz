/**
 * @file exam_creation.c
 * @author Nguyễn Minh Quân
 * @brief Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 */

/** @file exam_creation.c
 * @brief Helper tạo đề được tách từ luồng phòng để phòng và luyện tập dùng chung một bản.
 */
#include "exam_internal.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief Đọc cấu hình từ JSON bằng parser dùng chung cho phòng và luyện tập.
 * @par Luồng gọi
 * handle_start_practice() / handle_create_room() → exam_config_parse().
 *
 * @param[in] source Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn
 *   câu khi thao tác có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
AppErrorCode exam_config_parse(const json_t *source, ExamConfig *out)
{
    if (!out || !json_is_object(source)) return APP_INVALID_PAYLOAD;
    /* Bước 1: Tách dạng đề và chế độ chọn đã qua kiểm tra ở giao thức. Các trường tùy chọn dùng
     * cờ has_value để phân biệt để trống và có số.
     */
    const char *format = json_string_value(json_object_get(source, "exam_format"));
    const char *mode = json_string_value(json_object_get(source, "selection_mode"));
    if (!format || !mode) return APP_INVALID_PAYLOAD;
    const json_t *topic = json_object_get(source, "topic_id"), *duration = json_object_get(source, "duration_seconds");
    const int level = exam_enum(json_string_value(json_object_get(source, "jlpt_level")), exam_levels, 6);
    *out = (ExamConfig){
        .exam_format = strcmp(format, "jlpt") ? FORMAT_CUSTOM : FORMAT_JLPT,
        .selection_mode = strcmp(mode, "by_type") ? SELECT_TOTAL : SELECT_BY_TYPE,
        .topic_id = {json_is_integer(topic), json_integer_value(topic)},
        .duration_seconds = {json_is_integer(duration), json_integer_value(duration)},
        .jlpt_level = level < 0 ? LEVEL_NONE : (JlptLevel)level
    };
    /* Bước 2: Đọc năm ô số lượng theo độ khó. Với chế độ theo dạng câu, cấp mảng theo số mục
     * client gửi và ghi từng quota vào mảng.
     */
    if (out->selection_mode == SELECT_TOTAL) {
        json_t *quotas = json_object_get(source, "difficulty_quotas");
        for (int level_index = 0; level_index < 5; ++level_index) {
            const char key[] = {(char)('1' + level_index), 0};
            out->difficulty_quotas[level_index] = json_integer_value(json_object_get(quotas, key));
        }
        return APP_OK;
    }

    const json_t *quotas = json_object_get(source, "type_quotas");
    size_t count = json_array_size(quotas);
    /* Giới hạn số chỉ tiêu trước khi cấp phát để cấu hình sai không làm tăng bộ nhớ tùy ý. */
    if (!count || count > QUESTION_LISTENING_INTEGRATED * 6u) return APP_INVALID_PAYLOAD;
    /* Cấu hình kết quả sở hữu mảng này. Sau khi gọi nghiệp vụ, handler dùng exam_config_free để
     * dọn.
     */
    out->type_quotas = calloc(count, sizeof *out->type_quotas);
    if (!out->type_quotas) return APP_INTERNAL_ERROR;
    out->type_quota_count = count;
    for (size_t i = 0; i < count; ++i) {
        json_t *quota = json_array_get(quotas, i);
        json_t *difficulty = json_object_get(quota, "difficulty");
        out->type_quotas[i] = (TypeQuota){
            .question_type=exam_type(json_string_value(json_object_get(quota, "question_type"))),
            .difficulty={json_is_integer(difficulty), json_integer_value(difficulty)},
            .quantity=json_integer_value(json_object_get(quota, "quantity"))
        };
    }
    return APP_OK;
}

/**
 * @brief Gán số nguyên tùy chọn vào tham số SQL; không có giá trị thì gán NULL.
 * @par Luồng gọi
 * insert_quotas() / repo_insert_exam_draft_tx() → bind_optional().
 *
 * @par Các bước xử lý
 * Bước 1: Trả giá trị biểu thức value.has_value ? sqlite3_bind_int64(stmt, index, value.value) : sqlite3_bind_null(stmt, index).
 *
 * @param[in,out] stmt Câu lệnh SQLite đang chuẩn bị thực thi.
 * @param[in] index Vị trí tham số, bắt đầu từ 1.
 * @param[in] value Giá trị tùy chọn được mượn.
 * @return Mã kết quả của sqlite3_bind_int64 hoặc sqlite3_bind_null.
 */
static int bind_optional(sqlite3_stmt *stmt, int index, NullableInt value)
{ return value.has_value ? sqlite3_bind_int64(stmt, index, value.value) : sqlite3_bind_null(stmt, index); }

/**
 * @brief Ghi các quota theo dạng vào đề nháp trong giao dịch hiện hành.
 * @par Luồng gọi
 * repo_insert_exam_draft_tx() → insert_quotas().
 *
 * @param[in] db Kết nối SQLite đang thuộc giao dịch của bên gọi.
 * @param[in] id Mã đề vừa tạo.
 * @param[in] config Cấu hình đã chuẩn hóa, được mượn.
 * @return APP_OK hoặc mã lỗi DB; không tự COMMIT/ROLLBACK.
 */
static AppErrorCode insert_quotas(sqlite3 *db, int64_t id, const ExamConfig *config)
{
    if (!config->type_quota_count) return APP_OK;
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, "INSERT INTO exam_type_quotas(exam_id,question_type,difficulty,quantity) "
                                   "VALUES(?1,?2,?3,?4)", -1, &stmt, NULL);
    for (size_t i = 0; rc == SQLITE_OK && i < config->type_quota_count; ++i) {
        const TypeQuota *quota = &config->type_quotas[i];
        rc = sqlite3_bind_int64(stmt, 1, id);
        if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 2, question_type_string(quota->question_type), -1, SQLITE_STATIC);
        if (rc == SQLITE_OK) rc = bind_optional(stmt, 3, quota->difficulty);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, quota->quantity);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) rc = sqlite3_reset(stmt);
    }
    /* Bước 2: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return exam_sql(rc);
}

/**
 * @brief Ghi đề nháp và quota trong giao dịch của bên gọi.
 *
 * @par Luồng Client → Server — startPractice() → sendTimedExamRequest() → sendExamRequest() → START_PRACTICE → handle_start_practice() → service_start_practice() → repo_start_practice_insert_exam_tx() → repo_insert_exam_draft_tx()
 *
 * CREATE_ROOM cũng dùng hàm này qua repo_room_insert_tx().
 *
 * @par Luồng gọi
 * repo_insert_practice_exam_tx() / repo_start_practice_insert_exam_tx() / repo_room_insert_tx() → repo_insert_exam_draft_tx().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] mode Giá trị <code>mode</code> do bên gọi truyền vào.
 * @param[in] owner Giá trị chủ phòng do bên gọi truyền vào.
 * @param[in] code Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[in] created_at Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung
 *   cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode repo_insert_exam_draft_tx(sqlite3 *db, ExamMode mode, int64_t owner, StringView code, const ExamConfig *config,
                            NullableInt created_at, int64_t *out, AppError *error)
{
    /* Việc tạo đề và ghi chỉ tiêu phải nằm trong cùng giao dịch để có thể hủy cả hai khi lỗi. */
    if (!db || sqlite3_get_autocommit(db)) return exam_error(error, APP_INVALID_STATE);
    if (!out || !config || (created_at.has_value && (created_at.value < 0 || created_at.value > NQ_MAX_SAFE_INTEGER)) ||
        (mode != MODE_ROOM && mode != MODE_PRACTICE) || owner < 1 || owner > NQ_MAX_SAFE_INTEGER ||
        (mode == MODE_ROOM && (!code.data || !code.length)) ||
        (mode == MODE_PRACTICE && (code.data || code.length)) || (unsigned)config->jlpt_level > LEVEL_N5 ||
        !config->duration_seconds.has_value || (config->type_quota_count && !config->type_quotas))
        return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, "INSERT INTO exams(mode,owner_id,room_code,topic_id,exam_format,jlpt_level,"
        "selection_mode,easy_count,level_2_count,medium_count,level_4_count,hard_count,duration_seconds,created_at) "
        "VALUES(?13,?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,coalesce(?14,unixepoch()))", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, owner);
    /* Đưa cả địa chỉ và số byte nội dung vào SQLite; cờ cuối chỉ cho biết cách mã hóa chuỗi. */
    if (rc == SQLITE_OK) rc = mode == MODE_ROOM ? sqlite3_bind_text64(stmt, 2, code.data, code.length, SQLITE_TRANSIENT, SQLITE_UTF8)
                                                    : sqlite3_bind_null(stmt, 2);
    if (rc == SQLITE_OK) rc = bind_optional(stmt, 3, config->topic_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 4, config->exam_format == FORMAT_JLPT ? "jlpt" : "custom", -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 5, exam_levels[config->jlpt_level], -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 6, config->selection_mode == SELECT_BY_TYPE ? "by_type" : "total", -1, SQLITE_STATIC);
    for (int i = 0; rc == SQLITE_OK && i < 5; ++i) rc = sqlite3_bind_int64(stmt, 7 + i, config->difficulty_quotas[i]);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 12, config->duration_seconds.value);
    if (rc == SQLITE_OK) rc = bind_optional(stmt, 14, created_at);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 13, mode == MODE_ROOM ? "room" : "practice", -1, SQLITE_STATIC);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    const bool collision = (rc & 0xff) == SQLITE_CONSTRAINT && sqlite3_extended_errcode(db) == SQLITE_CONSTRAINT_UNIQUE;
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    /* Tách lỗi trùng khóa để bên tạo phòng có thể thử mã khác. Các lỗi SQL khác phải truyền lên. */
    if (rc != SQLITE_DONE) return exam_error(error, collision ? APP_INVALID_STATE : exam_sql(rc));
    /* Lấy ID đề vừa ghi để gắn quota theo dạng câu. Trigger SQL đã tự tạo lượt cho chủ bài. Nếu
     * ghi quota lỗi, tầng gọi hủy cả giao dịch.
     */
    int64_t id = sqlite3_last_insert_rowid(db);
    AppErrorCode result = insert_quotas(db, id, config);
    if (result == APP_OK) *out = id;
    return exam_error(error, result);
}

/**
 * @brief Kiểm tra kích thước payload và giải phóng JSON sau khi mã hóa thử.
 * @par Luồng gọi
 * exam_started_response_fits() → exam_response_fits().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper protocol_response_encode().
 * Bước 2: Thực hiện helper owned_bytes_free().
 * Bước 3: Thực hiện helper protocol_response_free().
 *
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[in] action Chuỗi hoặc dãy byte lệnh do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode exam_response_fits(json_t *payload, const char *action)
{
    if (!payload) return APP_INTERNAL_ERROR;
    /* Dựng thử phản hồi với request ID dài nhất và thời điểm lớn nhất theo hợp đồng giao thức.
     * Serialize thử giúp phát hiện payload quá to trước khi commit.
     */
    ProtocolResponse response = {.ok=true, .server_time=NQ_MAX_SAFE_INTEGER, .payload=payload};
    memset(response.request_id, 'x', NQ_MAX_REQUEST_ID_BYTES);
    memcpy(response.action_name, action, strlen(action) + 1);
    OwnedBytes wire = {0};
    AppErrorCode code = protocol_response_encode(&response, &wire, NULL);
    owned_bytes_free(&wire);
    protocol_response_free(&response);
    return code;
}

/**
 * @brief Kiểm tra phản hồi trạng thái bắt đầu đề trước khi COMMIT.
 * @par Luồng gọi
 * service_start_practice() / room_started_response_fits() → exam_started_response_fits().
 *
 * @par Các bước xử lý
 * Bước 1: Dựng JSON từ DTO đã chuẩn bị (json_pack).
 * Bước 2: Dựng metadata bài và lượt làm (exam_state_json).
 *
 * @param[in] state Trạng thái bài thi, phần thi và lượt của người đang làm do bên gọi cung
 *   cấp.
 * @param[in] action Chuỗi hoặc dãy byte lệnh do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode exam_started_response_fits(const ExamState *state, const char *action)
{
    json_t *payload = json_pack("{s:o}", "exam", exam_state_json(state));
    return exam_response_fits(payload, action);
}
