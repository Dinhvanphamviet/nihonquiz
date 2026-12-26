/*
 * Tệp: answer_reader_repository.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Đọc revision, tổng số lựa chọn và trang lựa chọn của một người trong cùng snapshot DB.
 */
#include "answer_reader_internal.h"
#include <stdlib.h>

/**
 * @brief Kiểm miền các trường đã áp mặc định, không ép giá trị sai thành mặc định.
 * @param[in] input ID bài, cursor và phiên bản đáp án cần đọc do bên gọi cung cấp.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
bool answer_reader_input_valid(const AnswerPageInput *input)
{
    /*
     * Bước 1: Kiểm tra input tồn tại, exam_id dương, revision và cursor không âm trong miền số an
     * toàn.
     * Bước 2: Chỉ chấp nhận limit từ 1 đến 100 và trả kết quả kết hợp của toàn bộ điều kiện.
     */
    return input && input->exam_id > 0 && input->exam_id <= NQ_MAX_SAFE_INTEGER
        && input->answers_revision >= 0 && input->answers_revision <= NQ_MAX_SAFE_INTEGER
        && input->after_position >= 0 && input->after_position <= NQ_MAX_SAFE_INTEGER
        && input->limit >= 1 && input->limit <= 100;
}

/**
 * @brief Chuẩn bị truy vấn chỉ theo cặp exam/user đã xác minh; không tự mở hoặc kết thúc
 *   transaction.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @param[in] exam Giá trị bài thi do bên gọi truyền vào.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận câu lệnh SQLite đã được chuẩn bị khi thao tác có kết
 *   quả.
 * @return Mã SQLite từ thao tác cuối; bên gọi dùng mã đó để quyết định tiếp tục, thử lại hoặc
 *   báo lỗi.
 */
static int prepare(sqlite3 *db, const char *query, int64_t exam, int64_t user, sqlite3_stmt **out)
{
    /*
     * Bước 1: Prepare câu truy vấn và dừng chuỗi thao tác nếu SQLite báo lỗi.
     * Bước 2: Bind exam vào tham số 1, user vào tham số 2 rồi trả mã SQLite cuối cùng.
     */
    int rc = sqlite3_prepare_v2(db, query, -1, out, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 1, exam);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 2, user);
    return rc;
}

/**
 * @brief Lấy revision và phân biệt đề thiếu với người không có attempt, không đọc dữ liệu
 *   người khác.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] exam Giá trị bài thi do bên gọi truyền vào.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_EXAM_NOT_FOUND khi không tìm thấy bài;
 *   APP_FORBIDDEN khi người gọi không có quyền; APP_INTERNAL_ERROR khi không hoàn tất được
 *   bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode load_revision(sqlite3 *db, int64_t exam, int64_t user, int64_t *out)
{
    /*
     * Bước 1: Truy vấn exam và LEFT JOIN attempt của user; phân biệt không có exam, thiếu attempt và
     * lỗi DB.
     * Bước 2: Đọc answers_revision, kiểm tra miền số an toàn rồi mới ghi out.
     * Bước 3: Finalize statement ở mọi kết quả và trả mã lỗi đã phân loại.
     */
    sqlite3_stmt *stmt = NULL;
    int rc = prepare(db, "SELECT a.answers_revision FROM exams e LEFT JOIN attempts a "
        "ON a.exam_id=e.id AND a.user_id=?2 WHERE e.id=?1", exam, user, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* Phân biệt đề không tồn tại với đề có thật nhưng người dùng không có lượt làm bài. */
    AppErrorCode code = rc == SQLITE_DONE ? APP_EXAM_NOT_FOUND : rc == SQLITE_ROW ? APP_OK : database_sqlite_error_code(rc);
    /* LEFT JOIN để lại revision NULL khi người dùng không có lượt làm bài. Trường hợp này trả APP_FORBIDDEN. */
    if (code == APP_OK && sqlite3_column_type(stmt, 0) == SQLITE_NULL) code = APP_FORBIDDEN;
    if (code == APP_OK) {
        int64_t revision = sqlite3_column_int64(stmt, 0);
        /* Revision ngoài miền số nguyên an toàn không thể gửi cho client làm mốc phân trang. */
        if (revision < 0 || revision > NQ_MAX_SAFE_INTEGER) code = APP_INTERNAL_ERROR;
        else *out = revision;
    }
    sqlite3_finalize(stmt); return code;
}

/**
 * @brief COUNT chỉ trên primary key của đúng bài/người, không quét snapshot hoặc đáp án người
 *   khác.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] exam Giá trị bài thi do bên gọi truyền vào.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode load_count(sqlite3 *db, int64_t exam, int64_t user, int64_t *out)
{
    /*
     * Bước 1: Prepare và chạy COUNT đáp án theo exam/user.
     * Bước 2: Kiểm tra số đếm không âm, trong miền an toàn rồi ghi out; thiếu dòng COUNT là lỗi nội
     * bộ.
     * Bước 3: Finalize statement và trả mã kết quả.
     */
    sqlite3_stmt *stmt = NULL;
    int rc = prepare(db, "SELECT count(*) FROM answers WHERE exam_id=?1 AND user_id=?2", exam, user, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_INTERNAL_ERROR : database_sqlite_error_code(rc);
    if (code == APP_OK) {
        int64_t count = sqlite3_column_int64(stmt, 0);
        /* Không trả số lượng âm hoặc vượt miền số nguyên chính xác của client. */
        if (count < 0 || count > NQ_MAX_SAFE_INTEGER) code = APP_INTERNAL_ERROR;
        else *out = count;
    }
    sqlite3_finalize(stmt); return code;
}

/**
 * @brief Đọc trang trong transaction bên gọi; contract/ownership đầy đủ tại answer_reader.h.
 *
 * @par Luồng Client → Server — getExamAnswers() → sendExamRequest() → GET_EXAM_ANSWERS → handle_get_exam_answers() → service_get_exam_answers() → repo_get_exam_answers_tx()
 *
 * Nếu quá hạn, service gọi exam_finalize_due_tx() rồi đọc lại trong giao dịch mới.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] input ID bài, cursor và phiên bản đáp án cần đọc do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận trang đáp án đã lưu và mốc đọc tiếp khi thao tác có kết
 *   quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_get_exam_answers_tx(sqlite3 *db, int64_t user, const AnswerPageInput *input,
                            AnswerPage *out, AppError *error)
{
    if (!db || sqlite3_get_autocommit(db)) return answer_reader_error(error, APP_INVALID_STATE);
    if (!out || user < 1 || user > NQ_MAX_SAFE_INTEGER || !answer_reader_input_valid(input))
        return answer_reader_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: đọc revision trước, lỗi stale không cấp phát trang và vẫn giữ revision hiện tại trong AppError. */
    AnswerPage result = {.exam_id = input->exam_id};
    AppErrorCode code = load_revision(db, input->exam_id, user, &result.answers_revision);
    /* Nếu revision đã đổi, trả phiên bản hiện tại để client không ghép các trang thuộc hai lần chỉnh sửa. */
    if (code == APP_OK && result.answers_revision != input->answers_revision) {
        answer_reader_error(error, APP_ANSWERS_CHANGED);
        if (error) { error->has_answers_revision = 1; error->answers_revision = result.answers_revision; }
        return APP_ANSWERS_CHANGED;
    }
    if (code == APP_OK) code = load_count(db, input->exam_id, user, &result.answer_count);
    sqlite3_stmt *stmt = NULL;
    int rc = SQLITE_DONE;
    if (code == APP_OK && result.answer_count) {
        result.items = calloc((size_t)input->limit, sizeof *result.items);
        /* Thiếu bộ nhớ thì dừng trước khi đọc từng đáp án và để nhánh cuối dọn trang tạm. */
        if (!result.items) code = APP_INTERNAL_ERROR;
        if (code == APP_OK) {
            rc = prepare(db, "SELECT position,selected_option_position FROM answers WHERE exam_id=?1 AND user_id=?2 "
                "AND position>?3 ORDER BY position LIMIT ?4", input->exam_id, user, &stmt);
            if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, input->after_position);
            if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, input->limit + 1);
            if (rc != SQLITE_OK) code = database_sqlite_error_code(rc);
        }
        /* Bước 2: limit+1 xác định cursor; không tạo bản ghi cho câu chưa có lựa chọn. */
        int64_t previous = input->after_position;
        while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            int64_t position = sqlite3_column_int64(stmt, 0), option = sqlite3_column_int64(stmt, 1);
            if (position <= previous || position > NQ_MAX_SAFE_INTEGER || option < 1 || option > NQ_MAX_SAFE_INTEGER) {
                code = APP_INTERNAL_ERROR; break;
            }
            if (result.count == (size_t)input->limit) {
                result.next_after_position = (NullableInt){true, previous}; break;
            }
            result.items[result.count++] = (SavedAnswer){position, option}; previous = position;
        }
        /* Dừng ở dòng dư để xác định trang tiếp theo là hợp lệ. Chỉ chuyển lỗi SQLite thật thành lỗi yêu cầu. */
        if (code == APP_OK && rc != SQLITE_DONE && rc != SQLITE_ROW) code = database_sqlite_error_code(rc);
    }
    /* Bước 3: statement không sống qua lời gọi; caller vẫn sở hữu snapshot cho tới COMMIT/ROLLBACK. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) {
        if (!result.count) { free(result.items); result.items = NULL; }
        *out = result;
    } else answer_page_free(&result);
    return answer_reader_error(error, code);
}
