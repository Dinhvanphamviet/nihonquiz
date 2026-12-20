/*
 * Tệp: history_service.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Xác minh phiên, dùng helper quá hạn của Quân rồi đọc trang cá nhân.
 */
#include "history_internal.h"
#include "exam.h"
#include <stdlib.h>

/** Lấy user hiện hành trong DB; role admin không thay đổi phạm vi cá nhân. */
static AppErrorCode authorize_tx(ServiceContext *services, const RequestContext *context,
                                 int64_t now, int64_t *id, AppError *error)
{
    User user = {0};
    AppErrorCode code = require_authenticated_tx(services, context, now, &user, error);
    if (code == APP_OK) *id = user.id;
    user_free(&user); return code;
}

/** COMMIT transaction do service mở; khi lỗi chỉ rollback transaction đang sở hữu. */
static AppErrorCode finish(sqlite3 *db, AppErrorCode code, AppError *error)
{
    if (code == APP_OK) code = history_error(error, database_commit(db));
    if (code != APP_OK) database_rollback(db);
    return code;
}

/** Tìm lượt quá hạn của đúng user, không giới hạn theo trang/filter đang yêu cầu. */
static int due_query(sqlite3 *db, int64_t user, int64_t now, sqlite3_stmt **out)
{
    int rc = sqlite3_prepare_v2(db, "SELECT e.id FROM attempts a JOIN exams e ON e.id=a.exam_id "
        "WHERE a.user_id=?1 AND e.started_at IS NOT NULL AND e.closed_at IS NULL AND e.deadline_at<=?2 "
        "ORDER BY e.id", -1, out, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 1, user);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 2, now);
    return rc;
}

/** Kiểm tra có cần ghi hay không; luồng đọc bình thường không lấy khóa ghi SQLite. */
static AppErrorCode has_due_tx(sqlite3 *db, int64_t user, int64_t now, bool *due)
{
    sqlite3_stmt *stmt = NULL; int rc = due_query(db, user, now, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_ROW || rc == SQLITE_DONE ? APP_OK : database_sqlite_error_code(rc);
    *due = rc == SQLITE_ROW; sqlite3_finalize(stmt); return code;
}

/** Chốt danh sách ID trước khi cập nhật, tránh thay dữ liệu trong cursor đang duyệt. */
static AppErrorCode finalize_due_tx(ServiceContext *services, int64_t user, int64_t now,
                                    EventBatch *events, AppError *error)
{
    sqlite3_stmt *stmt = NULL; int64_t *ids = NULL; size_t count = 0, capacity = 0;
    int rc = due_query(services->db, user, now, &stmt);
    AppErrorCode code = database_sqlite_error_code(rc);
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (count == capacity) {
            size_t next = capacity ? capacity * 2 : 16;
            if (next < capacity || next > SIZE_MAX / sizeof *ids) { code = APP_INTERNAL_ERROR; break; }
            int64_t *grown = realloc(ids, next * sizeof *ids);
            if (!grown) { code = APP_INTERNAL_ERROR; break; }
            ids = grown; capacity = next;
        }
        int64_t id = sqlite3_column_int64(stmt, 0);
        if (id < 1 || id > NQ_MAX_SAFE_INTEGER) { code = APP_INTERNAL_ERROR; break; }
        ids[count++] = id;
    }
    if (code == APP_OK && rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    for (size_t i = 0; code == APP_OK && i < count; ++i)
        code = exam_finalize_due_tx(services, ids[i], now, events, error);
    free(ids); return history_error(error, code);
}

/** Gọi đúng repository theo kiểu trang; bộ lọc đã được xác minh sau quyền phiên. */
static AppErrorCode read_page(sqlite3 *db, int64_t user, bool history, const void *filter,
                               void *out, AppError *error)
{ return history ? history_page_tx(db, user, filter, out, error) : my_exams_page_tx(db, user, filter, out, error); }

/** Điều phối transaction; batch timeout đã COMMIT vẫn trả cho caller nếu đọc trang sau đó lỗi. */
static AppErrorCode list_personal(ServiceContext *services, const RequestContext *context, const void *filter,
                                  bool history, int64_t now, void *out, EventBatch *events, AppError *error)
{
    if (!services || !services->db || !services->sessions || !context) return history_error(error, APP_INVALID_STATE);
    if (!out || !events || events->items || events->count || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return history_error(error, APP_INVALID_PAYLOAD);
    union { MyExamPage exams; HistoryPage history; } page = {0};
    AppError failure = {0}; int64_t user = 0; bool due = false;
    /* Bước 1: xác minh phiên/filter và đọc ngay trong snapshot đọc nếu không có bài quá hạn. */
    AppErrorCode code = history_error(&failure, database_begin_read(services->db));
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, now, &user, &failure);
    if (code == APP_OK && !(history ? history_filter_valid(filter) : my_exams_filter_valid(filter)))
        code = history_error(&failure, APP_INVALID_PAYLOAD);
    if (code == APP_OK) code = history_error(&failure, has_due_tx(services->db, user, now, &due));
    if (code == APP_OK && !due) code = read_page(services->db, user, history, filter,
        history ? (void *)&page.history : (void *)&page.exams, &failure);
    code = finish(services->db, code, &failure);
    if (code != APP_OK || !due) goto done;

    /* Bước 2: quyền được kiểm lại sau khi đổi snapshot; helper public của Quân đóng/chấm và tạo event. */
    EventBatch pending = {0};
    code = history_error(&failure, database_begin_immediate(services->db));
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, now, &user, &failure);
    if (code == APP_OK) code = finalize_due_tx(services, user, now, &pending, &failure);
    code = finish(services->db, code, &failure);
    if (code != APP_OK) { event_batch_free(&pending); goto done; }
    *events = pending;

    /* Bước 3: đọc trang bằng snapshot mới; lỗi đọc/encode không thu hồi sự kiện đã commit ở bước 2. */
    code = history_error(&failure, database_begin_read(services->db));
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, now, &user, &failure);
    if (code == APP_OK) code = read_page(services->db, user, history, filter,
        history ? (void *)&page.history : (void *)&page.exams, &failure);
    code = finish(services->db, code, &failure);
done:
    if (code == APP_OK) { if (history) *(HistoryPage *)out = page.history; else *(MyExamPage *)out = page.exams; }
    else if (history) history_page_free(&page.history);
    else my_exam_page_free(&page.exams);
    if (error) *error = failure;
    return code;
}

/** Đọc lượt cá nhân, không trả lượt của người khác; ownership/transaction xem history.h. */
AppErrorCode history_list_my_exams(ServiceContext *services, const RequestContext *context, const MyExamsFilter *filter,
                                  int64_t now, MyExamPage *out, EventBatch *events, AppError *error)
{ return list_personal(services, context, filter, false, now, out, events, error); }

/** Đọc kết quả đã nộp của cá nhân, không thay đổi lý do/thời điểm nộp sớm. */
AppErrorCode history_get(ServiceContext *services, const RequestContext *context, const HistoryFilter *filter,
                          int64_t now, HistoryPage *out, EventBatch *events, AppError *error)
{ return list_personal(services, context, filter, true, now, out, events, error); }
