/*
 * Tệp: history.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: Kiểu phân trang và API đọc danh sách lượt làm bài, lịch sử kết quả cá nhân.
 * Cung cấp dữ liệu cho phục hồi bài, màn hình lịch sử và biểu đồ.
 */

#ifndef NIHONQUIZ_HISTORY_H
#define NIHONQUIZ_HISTORY_H
#include <sqlite3.h>
#include "models.h"
#include "events.h"

typedef struct {
    int64_t exam_id; ExamMode mode; OwnedString room_code; ExamStatus status;
    NullableInt started_at, deadline_at, submitted_at;
} MyExamSummary;
typedef struct { MyExamSummary *items; size_t count; Pagination page; bool has_more; } MyExamPage;
typedef struct { Result *items; size_t count; Pagination page; bool has_more; } HistoryPage;
typedef struct { Pagination page; bool has_status; ExamStatus status; } MyExamsFilter;
typedef struct { Pagination page; bool has_mode; ExamMode mode; } HistoryFilter;

AppErrorCode history_list_my_exams(ServiceContext *, const RequestContext *, const MyExamsFilter *,
                                   int64_t now, MyExamPage *out, EventBatch *events, AppError *);
AppErrorCode history_get(ServiceContext *, const RequestContext *, const HistoryFilter *,
                         int64_t now, HistoryPage *out, EventBatch *events, AppError *);
AppErrorCode my_exams_page_tx(sqlite3 *, int64_t user_id, const MyExamsFilter *, MyExamPage *out, AppError *);
AppErrorCode history_page_tx(sqlite3 *, int64_t user_id, const HistoryFilter *, HistoryPage *out, AppError *);
void my_exam_page_free(MyExamPage *value);
void history_page_free(HistoryPage *value);
#endif
