/**
 * @file exam_repository.c
 * @author Nguyễn Minh Quân
 * @brief Truy vấn trạng thái, đáp án và kết quả trong transaction của service.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 */

#include "exam_internal.h"
#include <stdlib.h>
#include <string.h>

const char *const exam_levels[] = {NULL, "N1", "N2", "N3", "N4", "N5"};
const char *const exam_section_codes[] = {"custom","knowledge_reading","vocabulary","grammar_reading","listening"};
const char *const exam_submit_reasons[] = {NULL, "manual", "timeout", "room_closed"};

/**
 * @brief Tính hoặc chuyển bài thi lỗi dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * repo_insert_exam_draft_tx() / exam_respond() / page_response() → exam_error().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper app_error_set().
 *
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode exam_error(AppError *error, AppErrorCode code)
{ app_error_set(error, code); return code; }

/**
 * @brief Tính hoặc chuyển bài thi SQLite dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * insert_quotas() / repo_insert_exam_draft_tx() / repo_exam_questions_page_tx() → exam_sql().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper database_sqlite_error_code().
 *
 * @param[in] rc Mã trạng thái do SQLite hoặc thao tác ngay trước đó trả về.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode exam_sql(int rc)
{ return rc == SQLITE_DONE ? APP_OK : database_sqlite_error_code(rc); }

/**
 * @brief Kiểm tra bài thi <code>has</code>.
 * @par Luồng gọi
 * repo_exam_questions_page_tx() / repo_exam_find_tx() / repo_attempt_find_tx() → exam_has_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra ServiceContext và kết nối DB tồn tại.
 * Bước 2: Đọc sqlite3_get_autocommit, trả true khi caller đang giữ transaction.
 *
 * @param[in] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server
 *   do bên gọi cung cấp.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
bool exam_has_tx(const ServiceContext *services)
{ return services && services->db && !sqlite3_get_autocommit(services->db); }

/**
 * @brief Tính hoặc chuyển bài thi <code>enum</code> dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * exam_config_parse() / read_question() / repo_exam_find_tx() → exam_enum().
 *
 * @par Các bước xử lý
 * Bước 1: Tìm chuỗi trong danh mục tên.
 * Bước 2: Trả chỉ số khi khớp, hoặc -1 nếu thiếu hay không tìm thấy.
 *
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @param[in] names Chuỗi hoặc dãy byte <code>names</code> do bên gọi cung cấp.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @return Chỉ số khớp trong names, hoặc -1 nếu không tìm thấy.
 */
int exam_enum(const char *text, const char *const *names, size_t count)
{
    if (text)
        for (size_t i = 0; i < count; ++i)
            if (names[i] && strcmp(names[i], text) == 0) return (int)i;
    return -1;
}

/**
 * @brief Tính hoặc chuyển bài thi kiểu dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * exam_config_parse() / read_question() → exam_type().
 *
 * @par Các bước xử lý
 * Bước 1: Đối chiếu mã dạng câu với danh mục enum dùng chung.
 * Bước 2: Trả enum tương ứng hoặc QUESTION_TYPE_NONE khi không nhận diện.
 *
 * @param[in] name Tên của đối tượng đang đọc hoặc ghi trong thao tác này.
 * @return Giá trị kiểu <code>QuestionType</code> tương ứng với kết quả xử lý.
 */
QuestionType exam_type(const char *name)
{
    if (name)
        for (QuestionType type = QUESTION_KANJI_READING; type <= QUESTION_LISTENING_INTEGRATED; ++type)
            if (strcmp(name, question_type_string(type)) == 0) return type;
    return QUESTION_TYPE_NONE;
}

/**
 * @brief Sao chép bài thi.
 * @par Luồng gọi
 * string() / optional_text() → exam_copy().
 *
 * @par Các bước xử lý
 * Bước 1: Cấp phát vùng nhớ sở hữu riêng (malloc).
 *
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @return true khi hoàn thành việc đọc hoặc ghi được yêu cầu; false khi không thể hoàn thành.
 */
bool exam_copy(OwnedString *out, const char *text, size_t length)
{
    if (!text) return false;
    char *value = malloc(length + 1);
    if (!value) return false;
    memcpy(value, text, length);
    value[length] = '\0';
    *out = (OwnedString){value, length};
    return true;
}

/**
 * @brief Tính hoặc chuyển bài thi có thể không có dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * repo_exam_find_tx() / repo_attempt_find_tx() → exam_nullable().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra cột SQLite có NULL hay không.
 * Bước 2: Trả NullableInt gồm cờ hiện diện và giá trị nguyên của cột.
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @return Giá trị kiểu <code>NullableInt</code> tương ứng với kết quả xử lý.
 */
NullableInt exam_nullable(sqlite3_stmt *stmt, int column)
{ return (NullableInt){sqlite3_column_type(stmt, column) != SQLITE_NULL, sqlite3_column_int64(stmt, column)}; }

/**
 * @brief Tính hoặc chuyển chuỗi ở cột SQLite dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * optional_text() / load_quotas() / repo_exam_find_tx() → column_text().
 *
 * @par Các bước xử lý
 * Bước 1: Đọc cột SQLite dưới dạng text mượn từ statement.
 * Bước 2: Bên gọi sao chép trước khi step/reset/finalize statement.
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @return Địa chỉ chuỗi hoặc dãy byte tương ứng với đầu vào.
 */
static const char *column_text(sqlite3_stmt *stmt, int column)
{ return (const char *)sqlite3_column_text(stmt, column); }

/**
 * @brief Kiểm tra tùy chọn đoạn chữ.
 * @par Luồng gọi
 * repo_exam_find_tx() / repo_attempt_result_load_tx() → optional_text().
 *
 * @par Các bước xử lý
 * Bước 1: Sao chép dữ liệu vào OwnedString của kết quả (exam_copy).
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool optional_text(sqlite3_stmt *stmt, int column, OwnedString *out)
{
    if (sqlite3_column_type(stmt, column) == SQLITE_NULL) return true;
    const char *text = column_text(stmt, column);
    return exam_copy(out, text, (size_t)sqlite3_column_bytes(stmt, column));
}

/**
 * @brief Tính hoặc chuyển <code>bound</code> <code>query</code> dùng trong luồng làm và chấm
 *   bài thi.
 * @par Luồng gọi
 * load_quotas() / repo_exam_find_tx() / repo_attempt_find_tx() → bound_query().
 *
 * @par Các bước xử lý
 * Bước 1: Prepare truy vấn và gắn ID vào tham số.
 * Bước 2: Trả mã SQLite để caller quyết định step và finalize.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] sql Chuỗi SQL do bên gọi chọn cho truy vấn này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @return Mã SQLite từ thao tác cuối; bên gọi dùng mã đó để quyết định tiếp tục, thử lại hoặc
 *   báo lỗi.
 */
static int bound_query(sqlite3 *db, const char *sql, int64_t id, sqlite3_stmt **stmt)
{
    int rc = sqlite3_prepare_v2(db, sql, -1, stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*stmt, 1, id);
    return rc;
}

/**
 * @brief Nạp <code>quotas</code>.
 * @par Luồng gọi
 * repo_exam_find_tx() → load_quotas().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in,out] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode load_quotas(sqlite3 *db, int64_t id, ExamConfig *config)
{
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = bound_query(db, "SELECT question_type,difficulty,quantity FROM exam_type_quotas "
                            "WHERE exam_id=?1 ORDER BY question_type,difficulty", id, &stmt);
    const size_t capacity = QUESTION_LISTENING_INTEGRATED * 6u;
    if (rc == SQLITE_OK) {
        config->type_quotas = calloc(capacity, sizeof *config->type_quotas);
        if (!config->type_quotas) rc = SQLITE_NOMEM;
    }
    if (rc == SQLITE_OK)
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            QuestionType type = exam_type(column_text(stmt, 0));
            if (!type || config->type_quota_count == capacity) { rc = SQLITE_ERROR; break; }
            config->type_quotas[config->type_quota_count++] = (TypeQuota){
                type, exam_nullable(stmt, 1), sqlite3_column_int64(stmt, 2)};
        }
    /* Bước 2: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return exam_sql(rc);
}

/**
 * @brief Tìm bài thi.
 * @par Luồng gọi
 * service_get_exam_answers() / service_exam_get_state_tx() / service_exam_require_active_section_tx() → repo_exam_find_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Ô của bên gọi nhận bản ghi bài thi từ SQLite, gồm cấu hình và các mốc thời
 *   gian khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_EXAM_NOT_FOUND khi không
 *   tìm thấy bài; APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi
 *   nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_exam_find_tx(ServiceContext *services, int64_t id, ExamRecord *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!out || id <= 0 || id > NQ_MAX_SAFE_INTEGER) return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = bound_query(services->db, "SELECT owner_id,mode,room_code,exam_format,selection_mode,topic_id,jlpt_level,"
        "duration_seconds,easy_count,level_2_count,medium_count,level_4_count,hard_count,question_count,"
        "created_at,started_at,deadline_at,closed_at FROM exams WHERE id=?1", id, &stmt);
    /* Bước 2: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    ExamRecord result = { .exam_id = id };
    AppErrorCode code = rc == SQLITE_DONE ? APP_EXAM_NOT_FOUND : exam_sql(rc);
    if (rc == SQLITE_ROW) {
        code = APP_OK;
        result.owner_id = sqlite3_column_int64(stmt, 0);
        result.mode = strcmp(column_text(stmt, 1), "room") == 0 ? MODE_ROOM : MODE_PRACTICE;
        if (!optional_text(stmt, 2, &result.room_code)) code = APP_INTERNAL_ERROR;
        result.config.exam_format = strcmp(column_text(stmt, 3), "jlpt") == 0 ? FORMAT_JLPT : FORMAT_CUSTOM;
        result.config.selection_mode = strcmp(column_text(stmt, 4), "by_type") == 0 ? SELECT_BY_TYPE : SELECT_TOTAL;
        result.config.topic_id = exam_nullable(stmt, 5);
        int level = exam_enum(column_text(stmt, 6), exam_levels, 6);
        result.config.jlpt_level = level < 0 ? LEVEL_NONE : (JlptLevel)level;
        result.config.duration_seconds = exam_nullable(stmt, 7);
        for (size_t i = 0; i < 5; ++i) result.config.difficulty_quotas[i] = sqlite3_column_int64(stmt, 8 + (int)i);
        result.question_count = exam_nullable(stmt, 13);
        result.created_at = sqlite3_column_int64(stmt, 14);
        result.started_at = exam_nullable(stmt, 15);
        result.deadline_at = exam_nullable(stmt, 16);
        result.closed_at = exam_nullable(stmt, 17);
        result.status = result.closed_at.has_value ? STATUS_FINISHED : result.started_at.has_value ? STATUS_RUNNING : STATUS_WAITING;
    }
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK && result.config.selection_mode == SELECT_BY_TYPE)
        code = load_quotas(services->db, id, &result.config);
    if (code == APP_OK) *out = result;
    else exam_record_free(&result);
    return exam_error(error, code);
}

/**
 * @brief Tìm lượt làm.
 * @par Luồng gọi
 * service_exam_get_state_tx() / service_exam_require_active_section_tx() / service_exam_require_review_tx() → repo_attempt_find_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] exam_id ID bài thi hoặc phòng được yêu cầu.
 * @param[in] user_id ID tài khoản mà thao tác đang áp dụng.
 * @param[out] out Ô của bên gọi nhận lượt làm của một tài khoản trong một bài khi thao tác có
 *   kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_FORBIDDEN khi người gọi không có quyền; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
AppErrorCode repo_attempt_find_tx(ServiceContext *services, int64_t exam_id, int64_t user_id,
                             AttemptRecord *out, AppError *error)
{
    if (!exam_has_tx(services) || !out) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = bound_query(services->db, "SELECT joined_at,submitted_at,submit_reason,answers_revision,"
        "(SELECT count(*) FROM answers WHERE exam_id=?1 AND user_id=?2) FROM attempts WHERE exam_id=?1 AND user_id=?2", exam_id, &stmt);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user_id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        int reason = exam_enum(column_text(stmt, 2), exam_submit_reasons, 4);
        *out = (AttemptRecord){ .exam_id = exam_id, .user_id = user_id, .state = {
            .joined_at = sqlite3_column_int64(stmt, 0), .submitted_at = exam_nullable(stmt, 1),
            .submit_reason = reason < 0 ? SUBMIT_NONE : (SubmitReason)reason,
            .answers_revision = sqlite3_column_int64(stmt, 3), .answer_count = sqlite3_column_int64(stmt, 4)} };
    }
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return exam_error(error, rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_FORBIDDEN : exam_sql(rc));
}

/**
 * @brief Nạp bài thi <code>sections</code>.
 * @par Luồng gọi
 * repo_exam_questions_page_tx() / service_exam_get_state_tx() / service_exam_require_active_section_tx() → repo_exam_sections_load_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Ô của bên gọi nhận danh sách phần thi và thời lượng từng phần khi thao tác
 *   có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_exam_sections_load_tx(ServiceContext *services, int64_t id, SectionList *out, AppError *error)
{
    if (!exam_has_tx(services) || !out) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = bound_query(services->db, "SELECT position,section_code,duration_seconds,start_offset_seconds "
        "FROM exam_section_payload WHERE exam_id=?1 ORDER BY position", id, &stmt);
    SectionList result = { .items = calloc(3, sizeof *result.items) };
    if (!result.items && rc == SQLITE_OK) rc = SQLITE_NOMEM;
    if (rc == SQLITE_OK)
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            int section = exam_enum(column_text(stmt, 1), exam_section_codes, 5);
            if (section < 0 || result.count == 3) { rc = SQLITE_ERROR; break; }
            result.items[result.count++] = (Section){sqlite3_column_int64(stmt, 0), (SectionCode)section,
                sqlite3_column_int64(stmt, 2), sqlite3_column_int64(stmt, 3)};
        }
    /* Bước 2: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    AppErrorCode code = exam_sql(rc);
    if (code == APP_OK) *out = result;
    else section_list_free(&result);
    return exam_error(error, code);
}

/**
 * @brief Kiểm tra vị trí câu và phương án trong bản đề của người đang làm.
 * @par Luồng gọi
 * save_answer() → repo_exam_answer_target_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] user_id ID tài khoản mà thao tác đang áp dụng.
 * @param[in] section Giá trị phần thi do bên gọi truyền vào.
 * @param[in] position Vị trí của mục cần xử lý trong dữ liệu đang xét.
 * @param[in] option Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_QUESTION_NOT_FOUND khi không tìm thấy câu
 *   trong đề; APP_SECTION_NOT_ACTIVE khi phần thi không mở; APP_INVALID_OPTION khi phương án
 *   không có trong câu; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_exam_answer_target_tx(ServiceContext *services, int64_t id, int64_t user_id, int64_t section,
                                   int64_t position, NullableInt option)
{
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    /* Tra vị trí câu trong attempt_questions bằng cả ID đề và ID người làm. Cùng vị trí câu giữa
     * hai người có thể trỏ tới nội dung khác nhau.
     */
    int rc = bound_query(services->db, "SELECT section_position, EXISTS(SELECT 1 FROM json_each(options_json) "
        "WHERE json_extract(value,'$.position')=?3) FROM attempt_questions WHERE exam_id=?1 AND user_id=?4 AND position=?2", id, &stmt);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, position);
    if (rc == SQLITE_OK && option.has_value) rc = sqlite3_bind_int64(stmt, 3, option.value);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, user_id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_DONE ? APP_QUESTION_NOT_FOUND : exam_sql(rc);
    /* Nếu tìm thấy câu, kiểm nó thuộc phần đang mở. Với yêu cầu đổi đáp án, còn phải tìm vị trí
     * phương án trong options_json. Yêu cầu xóa không có phương án để kiểm.
     */
    if (rc == SQLITE_ROW) {
        code = APP_OK;
        if (sqlite3_column_int64(stmt, 0) != section) code = APP_SECTION_NOT_ACTIVE;
        else if (option.has_value && !sqlite3_column_int(stmt, 1)) code = APP_INVALID_OPTION;
    }
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return code;
}

/**
 * @brief Tính hoặc chuyển <code>mutate</code> đáp án dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * repo_answer_upsert_tx() / repo_answer_delete_tx() → mutate_answer().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] position Vị trí của mục cần xử lý trong dữ liệu đang xét.
 * @param[in] option Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode mutate_answer(ServiceContext *services, int64_t user, int64_t id,
                                  int64_t position, NullableInt option, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    /* Có lựa chọn thì INSERT hoặc UPDATE theo khóa bài, người và câu. Nếu bấm lại cùng phương án
     * thì WHERE bỏ qua cập nhật, nên không tăng revision. Không có lựa chọn thì DELETE.
     */
    int rc = bound_query(services->db, option.has_value
        ? "INSERT INTO answers VALUES(?1,?2,?3,?4) ON CONFLICT(exam_id,user_id,position) "
          "DO UPDATE SET selected_option_position=excluded.selected_option_position "
          "WHERE selected_option_position<>excluded.selected_option_position"
        : "DELETE FROM answers WHERE exam_id=?1 AND user_id=?2 AND position=?3", id, &stmt);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, position);
    if (rc == SQLITE_OK && option.has_value) rc = sqlite3_bind_int64(stmt, 4, option.value);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return exam_error(error, exam_sql(rc));
}

/**
 * @brief Tính hoặc chuyển đáp án <code>upsert</code> dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * save_answer() → repo_answer_upsert_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] in ID bài, vị trí câu và phương án cần lưu do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_answer_upsert_tx(ServiceContext *services, int64_t user, const AnswerUpdateInput *in, AppError *error)
{
    if (!in) return exam_error(error, APP_INVALID_PAYLOAD);
    return mutate_answer(services, user, in->exam_id, in->position, (NullableInt){true, in->selected_option_position}, error);
}

/**
 * @brief Xóa đáp án.
 * @par Luồng gọi
 * save_answer() → repo_answer_delete_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] in ID bài và vị trí câu cần bỏ lựa chọn do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_answer_delete_tx(ServiceContext *services, int64_t user, const AnswerClearInput *in, AppError *error)
{
    if (!in) return exam_error(error, APP_INVALID_PAYLOAD);
    return mutate_answer(services, user, in->exam_id, in->position, (NullableInt){0}, error);
}

/**
 * @brief Tính hoặc chuyển lượt làm <code>submit</code> dùng trong luồng làm và chấm bài thi.
 * @par Luồng gọi
 * service_exam_submit() → repo_attempt_submit_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 * Bước 2: Chạy statement SQLite đã bind (sqlite3_step).
 * Bước 3: Giải phóng statement SQLite (sqlite3_finalize).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] reason Giá trị lý do do bên gọi truyền vào.
 * @param[in] at Giá trị <code>at</code> do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_ATTEMPT_SUBMITTED khi
 *   lượt đã nộp; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_attempt_submit_tx(ServiceContext *services, int64_t id, int64_t user,
                                SubmitReason reason, int64_t at, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (reason <= SUBMIT_NONE || reason > SUBMIT_ROOM_CLOSED) return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Chỉ UPDATE lượt của đúng người khi submitted_at còn NULL. Nộp lặp sẽ không ghi đè thời điểm
     * hoặc lý do nộp đã chốt.
     */
    int rc = bound_query(services->db, "UPDATE attempts SET submitted_at=?3,submit_reason=?4 "
        "WHERE exam_id=?1 AND user_id=?2 AND submitted_at IS NULL", id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, at);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 4, exam_submit_reasons[reason], -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    /* SQLITE_DONE báo câu UPDATE chạy xong. sqlite3_changes bằng 0 nghĩa là không có lượt mở nào
     * được cập nhật, nên trả APP_ATTEMPT_SUBMITTED.
     */
    return exam_error(error, rc == SQLITE_DONE && !sqlite3_changes(services->db) ? APP_ATTEMPT_SUBMITTED : exam_sql(rc));
}

/**
 * @brief Đọc kết quả của một người từ view tính điểm theo bản đề đã phát.
 * @par Luồng gọi
 * service_exam_get_state_tx() / service_exam_submit() / service_exam_emit_result_tx() → repo_attempt_result_load_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận số câu đúng, tổng số câu và thời điểm chốt của một lượt
 *   khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu
 *   lỗi phát sinh ở đó.
 */
AppErrorCode repo_attempt_result_load_tx(ServiceContext *services, int64_t id, int64_t user, Result *out, AppError *error)
{
    if (!exam_has_tx(services) || !out) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    /* Đọc điểm từ view attempt_history bằng cả ID bài và ID người làm. Điểm phải đi với bản đề
     * của người đó, kể cả trong phòng bốc đề riêng.
     */
    int rc = bound_query(services->db, "SELECT mode,room_code,started_at,submitted_at,submit_reason,correct_count,question_count "
        "FROM attempt_history WHERE exam_id=?1 AND user_id=?2", id, &stmt);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_DONE ? APP_INVALID_STATE : exam_sql(rc);
    /* Chỉ dựng kết quả khi có dòng. Chuỗi mã phòng được sao chép trước khi finalize để không giữ
     * địa chỉ dữ liệu của SQLite.
     */
    if (rc == SQLITE_ROW) {
        Result result = {.exam_id=id,.user_id=user,
            .mode=strcmp(column_text(stmt, 0), "room") == 0 ? MODE_ROOM : MODE_PRACTICE,
            .started_at=sqlite3_column_int64(stmt, 2),.submitted_at=sqlite3_column_int64(stmt, 3),
            .submit_reason=(SubmitReason)exam_enum(column_text(stmt, 4), exam_submit_reasons, 4),
            .correct_count=sqlite3_column_int64(stmt, 5),.question_count=sqlite3_column_int64(stmt, 6)};
        code = optional_text(stmt, 1, &result.room_code) ? APP_OK : APP_INTERNAL_ERROR;
        if (code == APP_OK) *out = result;
    }
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return exam_error(error, code);
}

/**
 * @brief Đóng bài thi.
 * @par Luồng gọi
 * service_exam_submit() / service_exam_close_with_events_tx() → repo_exam_close_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 * Bước 2: Chạy statement SQLite đã bind (sqlite3_step).
 * Bước 3: Giải phóng statement SQLite (sqlite3_finalize).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] closed_at Giá trị <code>closed</code> <code>at</code> do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_exam_close_tx(ServiceContext *services, int64_t id, int64_t closed_at, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    /* Chỉ ghi giờ đóng cho bài đã bắt đầu và còn mở. Trigger exams_finalize_remaining sẽ chốt các
     * lượt chưa nộp trong cùng thao tác SQL.
     */
    int rc = bound_query(services->db, "UPDATE exams SET closed_at=?2 WHERE id=?1 AND started_at IS NOT NULL "
                                     "AND closed_at IS NULL", id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, closed_at);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    /* SQLITE_DONE kèm 0 dòng thay đổi báo trạng thái không cho phép đóng trong lời gọi này. */
    return exam_error(error, rc == SQLITE_DONE && !sqlite3_changes(services->db) ? APP_INVALID_STATE : exam_sql(rc));
}
