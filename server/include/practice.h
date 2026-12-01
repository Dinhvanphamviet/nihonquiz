/*
 * Tệp: practice.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: API tạo và điều phối lượt luyện tập cá nhân.
 * Gọi bộ ghép đề và lõi làm bài của Quân để chuẩn bị đề, bắt đầu, lưu đáp án và nộp/chấm.
 */

#ifndef NIHONQUIZ_PRACTICE_H
#define NIHONQUIZ_PRACTICE_H
#include "events.h"
#include <sqlite3.h>

AppErrorCode practice_exam_insert_tx(sqlite3 *, int64_t user_id, const ExamConfig *,
                                      int64_t *out_id, AppError *);

AppErrorCode practice_start(ServiceContext *, const RequestContext *, const ExamConfig *,
                            int64_t now, ExamState *out, EventBatch *events, AppError *);
#endif
