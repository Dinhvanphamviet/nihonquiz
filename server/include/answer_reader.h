/*
 * Tệp: answer_reader.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: API đọc các lựa chọn đã lưu của người làm bài theo trang và answers_revision.
 * Phục vụ khôi phục trạng thái và lịch sử; không xử lý ghi đáp án, nộp hoặc chấm bài.
 */

#ifndef NIHONQUIZ_ANSWER_READER_H
#define NIHONQUIZ_ANSWER_READER_H
#include <sqlite3.h>
#include "models.h"
#include "events.h"
typedef struct { int64_t exam_id, answers_revision, after_position, limit; } AnswerPageInput;

AppErrorCode exam_get_answers(ServiceContext *, const RequestContext *, const AnswerPageInput *,
                              int64_t now, AnswerPage *out, EventBatch *events, AppError *);
AppErrorCode answers_page_tx(sqlite3 *, int64_t trusted_user_id, const AnswerPageInput *,
                             AnswerPage *out, AppError *);
#endif
