/**
 * @file exam_internal.h
 * @author Nguyễn Minh Quân
 * @brief Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 */

#ifndef NIHONQUIZ_EXAM_INTERNAL_H
#define NIHONQUIZ_EXAM_INTERNAL_H
#include "exam.h"
#include "assets.h"
#include "database.h"
#include "protocol.h"
#include "service_context.h"

extern const char *const exam_levels[6], *const exam_section_codes[5], *const exam_submit_reasons[4];
AppErrorCode exam_error(AppError *, AppErrorCode);
AppErrorCode exam_sql(int rc);
bool exam_has_tx(const ServiceContext *);
int exam_enum(const char *, const char *const *, size_t);
QuestionType exam_type(const char *);
bool exam_copy(OwnedString *, const char *, size_t);
NullableInt exam_nullable(sqlite3_stmt *, int);
/* Đường làm bài kiểm phần đang mở theo giờ server. Đường xem lại có điều kiện riêng và chỉ khi đủ
 * quyền mới đọc được đáp án đúng.
 */
AppErrorCode service_exam_require_review_tx(ServiceContext *, int64_t user, int64_t exam_id);
AppErrorCode repo_exam_answer_target_tx(ServiceContext *, int64_t exam_id, int64_t user_id, int64_t section,
                                   int64_t position, NullableInt option);
/* Cặp mở và kết thúc giao dịch dùng chung cho hai chế độ. Mở giao dịch xác thực chủ lượt, kết
 * thúc giao dịch chuyển sự kiện cho tầng mạng sau commit.
 */
AppErrorCode service_exam_begin_owned(ServiceContext *, const RequestContext *, int64_t exam_id,
                               int64_t now, int64_t *user_id, EventBatch *events);
AppErrorCode service_exam_finish(ServiceContext *, AppErrorCode, EventBatch *pending,
                          EventBatch *out, AppError *);
AppErrorCode service_exam_finish_request(ServiceContext *, int64_t exam_id, int64_t now, AppErrorCode,
                                  EventBatch *pending, EventBatch *out, AppError *);
AppErrorCode exam_add_event(EventBatch *, DomainEvent);
bool exam_events_ready(const EventBatch *);
AppErrorCode service_exam_emit_result_tx(ServiceContext *, int64_t exam_id, int64_t user_id, EventBatch *);
AppErrorCode exam_emit_practice_closed(const ExamRecord *, int64_t, EventBatch *);
/* Các hàm có hậu tố _tx chạy trong giao dịch của bên gọi. Bên gọi quyết định commit hay rollback
 * cả dữ liệu và sự kiện.
 */
AppErrorCode service_exam_close_with_events_tx(ServiceContext *, const ExamRecord *, int64_t, CloseReason, EventBatch *);
AppErrorCode service_exam_finalize_overdue_tx(ServiceContext *, int64_t now, bool rooms_only, EventBatch *);
void exam_coalesce_room_list_events(EventBatch *);
/**
 * @brief Đọc cấu hình JSON bằng parser dùng chung cho tạo phòng và luyện tập.
 * @param source Cấu hình đã qua kiểm tra payload của giao thức.
 * @param out Cấu hình đích khởi tạo bằng 0; giải phóng bằng exam_config_free sau khi dùng.
 * @return APP_OK, APP_INVALID_PAYLOAD hoặc APP_INTERNAL_ERROR khi cấp phát thất bại.
 */
AppErrorCode exam_config_parse(const json_t *source, ExamConfig *out);
/**
 * @brief Ghi đề nháp và quota bằng cùng một đường SQL cho phòng thi và luyện tập.
 * @param db Kết nối SQLite trong giao dịch của bên gọi.
 * @param mode Chế độ phòng hoặc luyện tập.
 * @param owner Mã chủ sở hữu đã được xác thực.
 * @param room_code Mã phòng được mượn; phải rỗng với luyện tập.
 * @param config Cấu hình đã chuẩn hóa, được mượn trong thời gian gọi.
 * @param created_at Thời điểm tạo tùy chọn; nếu không có thì dùng đồng hồ của DB.
 * @param out Nhận mã đề chỉ khi thành công.
 * @param error Nhận mã lỗi, có thể NULL.
 * @return APP_OK hoặc lỗi đầu vào, trạng thái giao dịch hay cơ sở dữ liệu.
 * @note Trigger DB tự tạo lượt làm của chủ sở hữu đề. Bên gọi chịu trách nhiệm rollback nếu lỗi.
 */
AppErrorCode repo_insert_exam_draft_tx(sqlite3 *db, ExamMode mode, int64_t owner, StringView room_code,
                                    const ExamConfig *config, NullableInt created_at, int64_t *out, AppError *error);
/**
 * @brief Kiểm tra payload có vừa frame với envelope hợp lệ lớn nhất hay không.
 * @param payload JSON được chuyển quyền sở hữu; hàm giải phóng cả khi thất bại.
 * @param action Tên action cố định của bên gọi, nằm trong giới hạn giao thức.
 * @return APP_OK nếu vừa frame; nếu không trả lỗi cấp phát hoặc mã lỗi của codec.
 */
AppErrorCode exam_response_fits(json_t *payload, const char *action);
/**
 * @brief Kiểm tra kích thước phản hồi bắt đầu đề trước khi COMMIT.
 * @param state Trạng thái đề được mượn, tuần tự hóa bằng exam_state_json hiện có.
 * @param action START_ROOM hoặc START_PRACTICE, dùng để tính đúng kích thước envelope.
 * @return APP_OK nếu phản hồi vừa frame; nếu không trả lỗi cấp phát hoặc mã lỗi của codec.
 */
AppErrorCode exam_started_response_fits(const ExamState *state, const char *action);
json_t *exam_config_json(const ExamConfig *);
json_t *exam_state_json(const ExamState *);
AppErrorCode repo_asset_find_for_section_tx(ServiceContext *, int64_t exam_id, int64_t user_id, int64_t section,
                                      StringView asset_id, AssetAccess *);
AppErrorCode exam_respond(const ProtocolRequest *, json_t *payload, int64_t now,
                          ProtocolResponse *, AppError *);
#endif
