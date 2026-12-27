/*
 * Tệp: exam.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: Kiểu dữ liệu và API lõi làm bài dùng chung cho thi phòng và luyện tập.
 * Bao gồm trạng thái đề/phần thi, lưu/xóa đáp án, nộp/chấm và xử lý quá hạn.
 */

#ifndef NIHONQUIZ_EXAM_H
#define NIHONQUIZ_EXAM_H
#include "content.h"
#include "events.h"
#include "questions.h"

typedef struct {
    int64_t exam_id, owner_id; ExamMode mode; ExamStatus status;
    OwnedString room_code; ExamConfig config;
    NullableInt question_count, started_at, deadline_at, closed_at;
    int64_t created_at;
} ExamRecord;
typedef struct { int64_t exam_id, user_id; AttemptState state; } AttemptRecord;
typedef struct { Section section; int64_t started_at, deadline_at; } SectionWindow;
typedef struct { int64_t exam_id, position, selected_option_position; } AnswerUpdateInput;
typedef struct { int64_t exam_id, position; } AnswerClearInput;
typedef struct {
    int64_t exam_id, position; NullableInt selected_option_position; int64_t answers_revision;
} AnswerMutation;
void exam_record_free(ExamRecord *value);

AppErrorCode exam_find_tx(ServiceContext *, int64_t exam_id, ExamRecord *out, AppError *);
AppErrorCode attempt_find_tx(ServiceContext *, int64_t exam_id, int64_t user_id, AttemptRecord *out, AppError *);
AppErrorCode exam_sections_load_tx(ServiceContext *, int64_t exam_id, SectionList *out, AppError *);

/** @brief Đọc từng câu theo bản đề đã lưu của user_id; bên gọi kiểm quyền trước khi đọc. */
AppErrorCode exam_questions_page_tx(ServiceContext *, int64_t user_id, const QuestionPageInput *, QuestionPage *out, AppError *);
AppErrorCode answer_upsert_tx(ServiceContext *, int64_t user_id, const AnswerUpdateInput *, AppError *);
AppErrorCode answer_delete_tx(ServiceContext *, int64_t user_id, const AnswerClearInput *, AppError *);
AppErrorCode attempt_submit_tx(ServiceContext *, int64_t exam_id, int64_t user_id,
                                SubmitReason, int64_t submitted_at, AppError *);
AppErrorCode attempt_result_load_tx(ServiceContext *, int64_t exam_id, int64_t user_id, Result *out, AppError *);
AppErrorCode exam_close_tx(ServiceContext *, int64_t exam_id, int64_t closed_at, AppError *);

AppErrorCode exam_current_section(const ExamRecord *, const SectionList *, int64_t now,
                                   SectionWindow *out, AppError *);

/** Gọi sau khi lưu snapshot. Caller rollback khi lỗi và chỉ phát event sau commit. */
AppErrorCode exam_start_tx(ServiceContext *, int64_t exam_id, int64_t now, EventBatch *out, AppError *);
/** Đóng đề đã tới hạn trong transaction ghi của caller; thêm event nếu thực sự đóng. */
AppErrorCode exam_finalize_due_tx(ServiceContext *, int64_t exam_id, int64_t now, EventBatch *out, AppError *);

AppErrorCode exam_get_state_tx(ServiceContext *, int64_t user_id, int64_t exam_id,
                                int64_t now, ExamState *out, AppError *);
AppErrorCode exam_require_active_section_tx(ServiceContext *, int64_t user_id, int64_t exam_id,
                                             int64_t now, SectionWindow *out, AppError *);

AppErrorCode exam_get_state(ServiceContext *, const RequestContext *, int64_t exam_id,
                             int64_t now, ExamState *out, EventBatch *events, AppError *);
AppErrorCode exam_get_section(ServiceContext *, const RequestContext *, const QuestionPageInput *,
                               int64_t now, QuestionPage *out, EventBatch *events, AppError *);
AppErrorCode exam_update_answer(ServiceContext *, const RequestContext *, const AnswerUpdateInput *,
                                 int64_t now, AnswerMutation *out, EventBatch *events, AppError *);
AppErrorCode exam_clear_answer(ServiceContext *, const RequestContext *, const AnswerClearInput *,
                                int64_t now, AnswerMutation *out, EventBatch *events, AppError *);
AppErrorCode exam_submit(ServiceContext *, const RequestContext *, int64_t exam_id,
                          int64_t now, Result *out, EventBatch *events, AppError *);

AppErrorCode exam_timer_tick(ServiceContext *, int64_t now, EventBatch *out_committed, AppError *);
#endif
