/*
 * Tệp: history_repository.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Đọc các lượt và kết quả cá nhân trong snapshot DB của caller.
 */
#include "history_internal.h"
#include <stdlib.h>
#include <string.h>

const char *const history_modes[] = {"room", "practice"};
const char *const history_statuses[] = {"waiting", "running", "finished"};
const char *const history_reasons[] = {"", "manual", "timeout", "room_closed"};

/** Kiểm phân trang đã áp mặc định; không sửa giá trị sai hoặc cộng offset gây tràn. */
static bool page_valid(Pagination page)
{ return page.limit >= 1 && page.limit <= 100 && page.offset >= 0 && page.offset <= NQ_MAX_SAFE_INTEGER; }

/** Kiểm bộ lọc lượt trước khi dùng enum để truy cập bảng tên. */
bool my_exams_filter_valid(const MyExamsFilter *filter)
{ return filter && page_valid(filter->page) && (!filter->has_status || (unsigned)filter->status <= STATUS_FINISHED); }

/** Kiểm bộ lọc lịch sử; chỉ room/practice là mode V1. */
bool history_filter_valid(const HistoryFilter *filter)
{ return filter && page_valid(filter->page) && (!filter->has_mode || (unsigned)filter->mode <= MODE_PRACTICE); }

/** Đọc số nguyên an toàn cho wire, không ép NULL/text thành 0. */
static bool integer_column(sqlite3_stmt *stmt, int column, int64_t minimum, int64_t *out)
{
    if (sqlite3_column_type(stmt, column) != SQLITE_INTEGER) return false;
    int64_t value = sqlite3_column_int64(stmt, column);
    if (value < minimum || value > NQ_MAX_SAFE_INTEGER) return false;
    *out = value; return true;
}

/** Giữ nguyên NULL của timestamp chưa có giá trị. */
static bool nullable_column(sqlite3_stmt *stmt, int column, NullableInt *out)
{
    *out = (NullableInt){0};
    if (sqlite3_column_type(stmt, column) == SQLITE_NULL) return true;
    out->has_value = true; return integer_column(stmt, column, 0, &out->value);
}

/** Đọc enum đúng tên DB; giá trị cũ bị hỏng là lỗi nội bộ, không phải lỗi request. */
static int enum_column(sqlite3_stmt *stmt, int column, const char *const *names, int count)
{
    const char *value = (const char *)sqlite3_column_text(stmt, column);
    int length = sqlite3_column_bytes(stmt, column);
    for (int i = 0; value && i < count; ++i)
        if (strlen(names[i]) == (size_t)length && memcmp(value, names[i], (size_t)length) == 0) return i;
    return -1;
}

/** Sao chép mã phòng sở hữu; practice phải NULL, không dùng chuỗi rỗng thay NULL. */
static AppErrorCode room_code_column(sqlite3_stmt *stmt, int column, ExamMode mode, OwnedString *out)
{
    if (mode == MODE_PRACTICE) return sqlite3_column_type(stmt, column) == SQLITE_NULL ? APP_OK : APP_INTERNAL_ERROR;
    if (sqlite3_column_type(stmt, column) != SQLITE_TEXT) return APP_INTERNAL_ERROR;
    const char *text = (const char *)sqlite3_column_text(stmt, column);
    size_t length = (size_t)sqlite3_column_bytes(stmt, column);
    if (!text || !length || memchr(text, 0, length)) return APP_INTERNAL_ERROR;
    char *copy = malloc(length + 1);
    if (!copy) return APP_INTERNAL_ERROR;
    memcpy(copy, text, length); copy[length] = 0; *out = (OwnedString){copy, length}; return APP_OK;
}

/** Chuẩn bị query chỉ theo user_id đã xác minh, enum tùy chọn, limit+1 và offset. */
static int prepare_page(sqlite3 *db, const char *query, int64_t user, const char *filter,
                        Pagination page, sqlite3_stmt **out)
{
    int rc = sqlite3_prepare_v2(db, query, -1, out, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 1, user);
    if (rc == SQLITE_OK) rc = filter ? sqlite3_bind_text(*out, 2, filter, -1, SQLITE_STATIC) : sqlite3_bind_null(*out, 2);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 3, page.limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 4, page.offset);
    return rc;
}

/** Đọc trang lượt sở hữu mới; không tự mở/kết thúc transaction, xem history.h. */
AppErrorCode my_exams_page_tx(sqlite3 *db, int64_t user, const MyExamsFilter *filter, MyExamPage *out, AppError *error)
{
    if (!db || sqlite3_get_autocommit(db)) return history_error(error, APP_INVALID_STATE);
    if (!out || user < 1 || user > NQ_MAX_SAFE_INTEGER || !my_exams_filter_valid(filter))
        return history_error(error, APP_INVALID_PAYLOAD);
    MyExamPage page = {.page = filter->page}; sqlite3_stmt *stmt = NULL;
    /* Bước 1: trạng thái thuộc toàn đề, không đổi thành finished chỉ vì cá nhân đã nộp sớm. */
    int rc = prepare_page(db, "SELECT e.id,e.mode,e.room_code,CASE WHEN e.closed_at IS NOT NULL THEN 'finished' "
        "WHEN e.started_at IS NOT NULL THEN 'running' ELSE 'waiting' END AS status,"
        "e.started_at,e.deadline_at,a.submitted_at FROM attempts a JOIN exams e ON e.id=a.exam_id "
        "WHERE a.user_id=?1 AND (?2 IS NULL OR status=?2) ORDER BY e.id DESC LIMIT ?3 OFFSET ?4",
        user, filter->has_status ? history_statuses[filter->status] : NULL, filter->page, &stmt);
    AppErrorCode code = database_sqlite_error_code(rc);
    if (code == APP_OK) { page.items = calloc((size_t)filter->page.limit, sizeof *page.items); if (!page.items) code = APP_INTERNAL_ERROR; }
    /* Bước 2: dòng lookahead chỉ xác định has_more; không cấp phát chuỗi cho dòng ngoài trang. */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (page.count == (size_t)filter->page.limit) { page.has_more = true; break; }
        MyExamSummary *item = &page.items[page.count++];
        int mode = enum_column(stmt, 1, history_modes, 2), status = enum_column(stmt, 3, history_statuses, 3);
        if (mode < 0 || status < 0 || !integer_column(stmt, 0, 1, &item->exam_id)
            || !nullable_column(stmt, 4, &item->started_at) || !nullable_column(stmt, 5, &item->deadline_at)
            || !nullable_column(stmt, 6, &item->submitted_at)) { code = APP_INTERNAL_ERROR; break; }
        item->mode = (ExamMode)mode; item->status = (ExamStatus)status;
        code = room_code_column(stmt, 2, item->mode, &item->room_code);
    }
    if (code == APP_OK && rc != SQLITE_DONE && rc != SQLITE_ROW) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    /* Bước 3: chỉ bàn giao trang đầy đủ; lỗi dọn toàn bộ chuỗi và giữ nguyên out. */
    if (code == APP_OK) { if (!page.count) { free(page.items); page.items = NULL; } *out = page; }
    else my_exam_page_free(&page);
    return history_error(error, code);
}

/** Đọc kết quả từ view snapshot hiện có; không chấm lại theo ngân hàng câu hỏi đang biên tập. */
AppErrorCode history_page_tx(sqlite3 *db, int64_t user, const HistoryFilter *filter, HistoryPage *out, AppError *error)
{
    if (!db || sqlite3_get_autocommit(db)) return history_error(error, APP_INVALID_STATE);
    if (!out || user < 1 || user > NQ_MAX_SAFE_INTEGER || !history_filter_valid(filter))
        return history_error(error, APP_INVALID_PAYLOAD);
    HistoryPage page = {.page = filter->page}; sqlite3_stmt *stmt = NULL;
    /* Bước 1: lọc user trước phân trang; nộp sớm cũng có lịch sử dù phòng vẫn đang chạy. */
    int rc = prepare_page(db, "SELECT exam_id,user_id,mode,room_code,started_at,submitted_at,submit_reason,correct_count,question_count "
        "FROM attempt_history WHERE user_id=?1 AND (?2 IS NULL OR mode=?2) "
        "ORDER BY submitted_at DESC,exam_id DESC LIMIT ?3 OFFSET ?4", user,
        filter->has_mode ? history_modes[filter->mode] : NULL, filter->page, &stmt);
    AppErrorCode code = database_sqlite_error_code(rc);
    if (code == APP_OK) { page.items = calloc((size_t)filter->page.limit, sizeof *page.items); if (!page.items) code = APP_INTERNAL_ERROR; }
    /* Bước 2: chỉ dựng DTO cho limit dòng, giữ đúng thứ tự khi timestamp bằng nhau. */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (page.count == (size_t)filter->page.limit) { page.has_more = true; break; }
        Result *item = &page.items[page.count++];
        int mode = enum_column(stmt, 2, history_modes, 2), reason = enum_column(stmt, 6, history_reasons, 4);
        if (mode < 0 || reason < 1 || !integer_column(stmt, 0, 1, &item->exam_id)
            || !integer_column(stmt, 1, 1, &item->user_id) || !integer_column(stmt, 4, 0, &item->started_at)
            || !integer_column(stmt, 5, 0, &item->submitted_at) || !integer_column(stmt, 7, 0, &item->correct_count)
            || !integer_column(stmt, 8, 1, &item->question_count) || item->correct_count > item->question_count) {
            code = APP_INTERNAL_ERROR; break;
        }
        item->mode = (ExamMode)mode; item->submit_reason = (SubmitReason)reason;
        code = room_code_column(stmt, 3, item->mode, &item->room_code);
    }
    if (code == APP_OK && rc != SQLITE_DONE && rc != SQLITE_ROW) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    /* Bước 3: lỗi không để lọt trang dở và statement không sống qua lời gọi. */
    if (code == APP_OK) { if (!page.count) { free(page.items); page.items = NULL; } *out = page; }
    else history_page_free(&page);
    return history_error(error, code);
}
