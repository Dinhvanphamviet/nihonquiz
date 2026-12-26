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
#include "protocol.h"

typedef struct {
    int64_t exam_id; ExamMode mode; OwnedString room_code; ExamStatus status;
    NullableInt started_at, deadline_at, submitted_at;
} MyExamSummary;
typedef struct { MyExamSummary *items; size_t count; Pagination page; bool has_more; } MyExamPage;
typedef struct { Result *items; size_t count; Pagination page; bool has_more; } HistoryPage;
typedef struct { Pagination page; bool has_status; ExamStatus status; } MyExamsFilter;
typedef struct { Pagination page; bool has_mode; ExamMode mode; } HistoryFilter;

/**
 * Đọc các lượt của chính người có phiên, gồm chờ/đang thi/đã kết thúc.
 * @param services DB/registry phiên mượn. @param context Không nhận user_id từ payload.
 * @param filter Phân trang đã áp mặc định, status tùy chọn của toàn đề.
 * @param now Unix giây. @param out Trang sở hữu sau thành công; khởi tạo 0, dọn bằng my_exam_page_free.
 * @param events Batch rỗng đầu vào. Timeout dùng helper public của Quân, COMMIT riêng;
 * caller phải xử lý/free batch đã commit ngay cả khi bước đọc/encode sau đó trả lỗi.
 * @param error Lỗi tĩnh an toàn. @return APP_OK hoặc lỗi phiên/input/DB/cấp phát.
 * Không giữ transaction xuyên các trang; BEGIN lỗi không rollback transaction caller.
 */
AppErrorCode service_list_my_exams(ServiceContext *, const RequestContext *, const MyExamsFilter *,
                                   int64_t now, MyExamPage *out, EventBatch *events, AppError *);
/**
 * Đọc kết quả đã nộp từ attempt_history của chính người có phiên, kể cả nộp sớm trong phòng running.
 * @param services DB/registry mượn. @param context Phiên phải còn hiệu lực trong DB.
 * @param filter Phân trang và mode room/practice tùy chọn. @param now Unix giây.
 * @param out Trang sở hữu khi APP_OK, khởi tạo 0 và dọn bằng history_page_free.
 * @param events Sự kiện timeout đã commit vẫn được trả khi lần đọc sau lỗi; caller luôn xử lý/free.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi phiên/input/DB/cấp phát; out không đổi khi lỗi.
 */
AppErrorCode service_get_history(ServiceContext *, const RequestContext *, const HistoryFilter *,
                         int64_t now, HistoryPage *out, EventBatch *events, AppError *);
/**
 * Đọc snapshot của caller theo exam_id DESC, limit+1 để xác định has_more.
 * @param db Transaction đang mở, không tự BEGIN/COMMIT/ROLLBACK. @param user_id Danh tính đã xác minh.
 * @param filter limit 1..100, offset 0..MAX_SAFE_INTEGER; status tùy chọn.
 * @param out Trang sở hữu, chỉ gán khi thành công. @param error Lỗi tĩnh.
 * @return APP_OK, APP_INVALID_STATE, APP_INVALID_PAYLOAD hoặc lỗi DB/cấp phát/dữ liệu cũ hỏng.
 */
AppErrorCode repo_list_my_exams_tx(sqlite3 *, int64_t user_id, const MyExamsFilter *, MyExamPage *out, AppError *);
/**
 * Đọc view snapshot theo submitted_at DESC, exam_id DESC; không đọc đáp án từ ngân hàng hiện tại.
 * @param db Transaction caller. @param user_id Danh tính đã xác minh, không lấy từ request.
 * @param filter Phân trang hợp lệ và mode tùy chọn. @param out Trang sở hữu sau thành công.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi trạng thái/input/DB/cấp phát; lỗi không bàn giao trang dở.
 */
AppErrorCode repo_get_history_tx(sqlite3 *, int64_t user_id, const HistoryFilter *, HistoryPage *out, AppError *);
/** Giải phóng mã phòng/mảng và đặt trang về 0; NULL hoặc gọi lặp an toàn. @param value Trang sở hữu. */
void my_exam_page_free(MyExamPage *value);
/** Giải phóng từng Result và mảng, đặt trang về 0. @param value Trang sở hữu hoặc NULL. */
void history_page_free(HistoryPage *value);

/**
 * Adapter LIST_MY_EXAMS; chỉ omit mới dùng limit=20/offset=0; kiểm toàn envelope trong trần 1 MiB.
 * @param services DB/phiên mượn. @param context Phiên hiện hành. @param request Envelope đã parse.
 * @param now Unix giây. @param out Response sở hữu, dọn protocol_response_free kể cả lỗi.
 * @param events Batch đã commit, caller luôn xử lý/free. @param error Lỗi tĩnh an toàn.
 * @return APP_OK hoặc lỗi service/encode/frame. Router/net được bàn giao cho Quân tích hợp.
 */
AppErrorCode handle_list_my_exams(ServiceContext *, const RequestContext *, const ProtocolRequest *, int64_t now,
                                  ProtocolResponse *out, EventBatch *events, AppError *);
/**
 * Adapter GET_HISTORY chỉ xuất Result cá nhân, không có đáp án đúng/transcript/storage_key.
 * @param services DB/phiên mượn. @param context Phiên hiện hành. @param request Envelope đã parse.
 * @param now Unix giây. @param out Response độc lập với request/trang, caller sở hữu.
 * @param events Sự kiện đã commit vẫn còn khi lỗi encode. @param error Lỗi tĩnh.
 * @return APP_OK hoặc lỗi service/encode/frame; chưa đăng ký router trong module này.
 */
AppErrorCode handle_get_history(ServiceContext *, const RequestContext *, const ProtocolRequest *, int64_t now,
                                 ProtocolResponse *out, EventBatch *events, AppError *);
#endif
