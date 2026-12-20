/*
 * Tệp: answer_reader_repository.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Đọc revision, tổng số lựa chọn và trang lựa chọn của một người trong cùng snapshot DB.
 */
#include "answer_reader_internal.h"
#include <stdlib.h>

/** Kiểm miền các trường đã áp mặc định, không ép giá trị sai thành mặc định. */
bool answer_reader_input_valid(const AnswerPageInput *input)
{
    return input && input->exam_id > 0 && input->exam_id <= NQ_MAX_SAFE_INTEGER
        && input->answers_revision >= 0 && input->answers_revision <= NQ_MAX_SAFE_INTEGER
        && input->after_position >= 0 && input->after_position <= NQ_MAX_SAFE_INTEGER
        && input->limit >= 1 && input->limit <= 100;
}

/** Chuẩn bị truy vấn chỉ theo cặp exam/user đã xác minh; không tự mở hoặc kết thúc transaction. */
static int prepare(sqlite3 *db, const char *query, int64_t exam, int64_t user, sqlite3_stmt **out)
{
    int rc = sqlite3_prepare_v2(db, query, -1, out, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 1, exam);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 2, user);
    return rc;
}

/** Lấy revision và phân biệt đề thiếu với người không có attempt, không đọc dữ liệu người khác. */
static AppErrorCode load_revision(sqlite3 *db, int64_t exam, int64_t user, int64_t *out)
{
    sqlite3_stmt *stmt = NULL;
    int rc = prepare(db, "SELECT a.answers_revision FROM exams e LEFT JOIN attempts a "
        "ON a.exam_id=e.id AND a.user_id=?2 WHERE e.id=?1", exam, user, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_DONE ? APP_EXAM_NOT_FOUND : rc == SQLITE_ROW ? APP_OK : database_sqlite_error_code(rc);
    if (code == APP_OK && sqlite3_column_type(stmt, 0) == SQLITE_NULL) code = APP_FORBIDDEN;
    if (code == APP_OK) {
        int64_t revision = sqlite3_column_int64(stmt, 0);
        if (revision < 0 || revision > NQ_MAX_SAFE_INTEGER) code = APP_INTERNAL_ERROR;
        else *out = revision;
    }
    sqlite3_finalize(stmt); return code;
}

/** COUNT chỉ trên primary key của đúng bài/người, không quét snapshot hoặc đáp án người khác. */
static AppErrorCode load_count(sqlite3 *db, int64_t exam, int64_t user, int64_t *out)
{
    sqlite3_stmt *stmt = NULL;
    int rc = prepare(db, "SELECT count(*) FROM answers WHERE exam_id=?1 AND user_id=?2", exam, user, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_INTERNAL_ERROR : database_sqlite_error_code(rc);
    if (code == APP_OK) {
        int64_t count = sqlite3_column_int64(stmt, 0);
        if (count < 0 || count > NQ_MAX_SAFE_INTEGER) code = APP_INTERNAL_ERROR;
        else *out = count;
    }
    sqlite3_finalize(stmt); return code;
}

/** Đọc trang trong transaction caller; contract/ownership đầy đủ tại answer_reader.h. */
AppErrorCode answers_page_tx(sqlite3 *db, int64_t user, const AnswerPageInput *input,
                            AnswerPage *out, AppError *error)
{
    if (!db || sqlite3_get_autocommit(db)) return answer_reader_error(error, APP_INVALID_STATE);
    if (!out || user < 1 || user > NQ_MAX_SAFE_INTEGER || !answer_reader_input_valid(input))
        return answer_reader_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: đọc revision trước, lỗi stale không cấp phát trang và vẫn giữ revision hiện tại trong AppError. */
    AnswerPage result = {.exam_id = input->exam_id};
    AppErrorCode code = load_revision(db, input->exam_id, user, &result.answers_revision);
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
