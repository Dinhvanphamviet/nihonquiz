/*
 * Tệp: answer_reader_service.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Xác minh quyền đọc lựa chọn, gọi helper quá hạn và bàn giao trang/sự kiện đã commit.
 */
#include "answer_reader_internal.h"
#include "exam.h"

/** Xác minh phiên và attempt trong transaction hiện tại; identity từ registry/DB, không từ payload. */
static AppErrorCode authorize_tx(ServiceContext *services, const RequestContext *context,
                                const AnswerPageInput *input, int64_t now, int64_t *user_id, AppError *error)
{
    User user = {0};
    AppErrorCode code = require_authenticated_tx(services, context, now, &user, error);
    if (code == APP_OK && !answer_reader_input_valid(input)) code = answer_reader_error(error, APP_INVALID_PAYLOAD);
    if (code == APP_OK) code = require_attempt_owner_tx(services->db, user.id, input->exam_id, error);
    if (code == APP_OK) *user_id = user.id;
    user_free(&user); return code;
}

/** Kết thúc transaction mà không xóa details.answers_revision của lỗi ANSWERS_CHANGED. */
static AppErrorCode finish(sqlite3 *db, AppErrorCode code, AppError *error)
{
    if (code == APP_OK) {
        code = database_commit(db);
        if (code != APP_OK) answer_reader_error(error, code);
    }
    if (code != APP_OK) database_rollback(db);
    return code;
}

/** Chỉ mở transaction đọc; lỗi BEGIN không đụng transaction caller đang tồn tại. */
static AppErrorCode begin_read(sqlite3 *db, AppError *error)
{ return answer_reader_error(error, database_begin_read(db)); }

/** Đọc lựa chọn cá nhân theo revision; dùng API public của Quân để hoàn tất quá hạn, xem answer_reader.h. */
AppErrorCode exam_get_answers(ServiceContext *services, const RequestContext *context, const AnswerPageInput *input,
    int64_t now, AnswerPage *out, EventBatch *events, AppError *error)
{
    if (!services || !services->db || !services->sessions || !context) return answer_reader_error(error, APP_INVALID_STATE);
    if (!out || !events || events->items || events->count || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return answer_reader_error(error, APP_INVALID_PAYLOAD);
    AppError failure = {0}; AnswerPage result = {0}; ExamRecord exam = {0};
    int64_t user = 0;
    /* Bước 1: xác minh và kiểm quá hạn trong snapshot đọc, luồng bình thường không lấy khóa ghi. */
    AppErrorCode code = begin_read(services->db, &failure);
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, input, now, &user, &failure);
    if (code == APP_OK) code = exam_find_tx(services, input->exam_id, &exam, &failure);
    bool due = code == APP_OK && exam.status == STATUS_RUNNING && exam.deadline_at.has_value && now >= exam.deadline_at.value;
    exam_record_free(&exam);
    if (code == APP_OK && !due) code = answers_page_tx(services->db, user, input, &result, &failure);
    code = finish(services->db, code, &failure);
    if (code != APP_OK || !due) goto done;

    /* Bước 2: đóng quá hạn trong transaction ghi riêng, kiểm quyền lại sau khi đã bỏ snapshot cũ. */
    EventBatch pending = {0};
    code = answer_reader_error(&failure, database_begin_immediate(services->db));
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, input, now, &user, &failure);
    if (code == APP_OK) code = exam_finalize_due_tx(services, input->exam_id, now, &pending, &failure);
    code = finish(services->db, code, &failure);
    if (code != APP_OK) { event_batch_free(&pending); goto done; }
    *events = pending;

    /* Bước 3: đọc lại bằng snapshot mới. Lỗi đọc/stale không thu hồi sự kiện timeout đã COMMIT. */
    code = begin_read(services->db, &failure);
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, input, now, &user, &failure);
    if (code == APP_OK) code = answers_page_tx(services->db, user, input, &result, &failure);
    code = finish(services->db, code, &failure);
done:
    if (code == APP_OK) *out = result;
    else answer_page_free(&result);
    if (error) *error = failure;
    return code;
}
