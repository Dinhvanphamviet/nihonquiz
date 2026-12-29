/** @file practice_service.c
 * @brief Điều phối giao dịch tạo và bắt đầu lượt luyện tập.
 */
#include "practice_internal.h"
#include "exam_plan.h"
#include "permissions.h"
#include "../exam/exam_internal.h"

/**
 * @brief Tạo và bắt đầu luyện tập trong một giao dịch bằng các helper hiện có.
 *
 * @par Luồng Client → Server — startPractice() → sendTimedExamRequest() → sendExamRequest() → START_PRACTICE → handle_start_practice() → service_start_practice() → repo_start_practice_insert_exam_tx() → repo_insert_exam_draft_tx()
 *
 * Sau khi tạo đề nháp, service gọi repo_exam_plan_store_tx() rồi service_exam_start_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] input Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi cung
 *   cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận trạng thái bài thi, phần thi và lượt của người đang làm
 *   khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
/* Điều phối tạo và bắt đầu bài luyện tập. */
AppErrorCode service_start_practice(
    ServiceContext *services, const RequestContext *context,
    const ExamConfig *input, int64_t now,
    ExamState *out, EventBatch *events, AppError *error)
{
    /* Kiểm tra đủ tham số, DB, bộ chứa sự kiện và thời gian hợp lệ.
     * exam_events_ready(), exam_error(): helper lõi exam của Quân. */
    if (!services || !services->db || !context || !input || !out ||
        !exam_events_ready(events) || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return exam_error(error, APP_INVALID_PAYLOAD);

    /* Mở transaction.
     * Nếu không mở được thì trả lỗi ngay, không rollback transaction của bên gọi. */
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return exam_error(error, code);

    /* Chuẩn bị các biến nhận dữ liệu trong quá trình xử lý. */
    User user = {0};           /* Người dùng đã xác thực. */
    ExamConfig config = {0};   /* Cấu hình sau khi chuẩn hóa. */
    ExamPlan plan = {0};       /* Đề được ghép trong bộ nhớ. */
    ExamState result = {0};    /* Trạng thái bài để trả về handler. */
    EventBatch pending = {0};  /* Sự kiện tạm, chỉ bàn giao sau commit. */
    int64_t id = 0;            /* ID bài luyện tập được tạo. */

    /* GỌI XÁC THỰC CHUNG: xác minh session và lấy người dùng hiện tại. */
    code = require_authenticated_tx(services, context, now, &user, NULL);

    /* GỌI LẠI CỦA QUÂN: kiểm tra và chuẩn hóa cấu hình. */
    if (code == APP_OK)
        code = service_exam_config_validate_tx(
            services, input, &config, NULL);

    /* GỌI LẠI CỦA QUÂN: chọn câu hỏi và dựng đề trong bộ nhớ. */
    if (code == APP_OK)
        code = service_exam_plan_build_tx(
            services, &config, &plan, NULL);

    /* Bọc helper tạo đề dùng chung của Quân, truyền MODE_PRACTICE, không có mã phòng; nhận ID qua &id.
     * Trigger DB tự tạo lượt làm cho chủ bài. */
    if (code == APP_OK)
        code = repo_start_practice_insert_exam_tx(
            services->db, user.id, &config, now, &id, NULL);

    /* GỌI LẠI CỦA QUÂN: lưu đề và snapshot câu hỏi vào DB. */
    if (code == APP_OK)
        code = repo_exam_plan_store_tx(services, id, &plan, NULL);

    /* GỌI LẠI CỦA QUÂN: bắt đầu bài theo thời gian server.
     * Các sự kiện phát sinh được giữ tạm trong pending. */
    if (code == APP_OK)
        code = service_exam_start_tx(
            services, id, now, &pending, NULL);

    /* GỌI LẠI CỦA QUÂN: đọc trạng thái bài và lượt làm của người dùng. */
    if (code == APP_OK)
        code = service_exam_get_state_tx(
            services, user.id, id, now, &result, NULL);

    /* HELPER TÁCH TỪ ROOM ĐỂ DÙNG CHUNG:
     * kiểm tra kích thước phản hồi trước khi commit. */
    if (code == APP_OK)
        code = exam_started_response_fits(&result, "START_PRACTICE");

    /* GỌI HÀM DỌN DỮ LIỆU CHUNG: giải phóng các biến tạm đã dùng xong. */
    user_free(&user);
    exam_config_free(&config);
    exam_plan_free(&plan);

    /* GỌI LẠI CỦA QUÂN:
     * - Thành công: commit và bàn giao sự kiện.
     * - Có lỗi: rollback và hủy sự kiện tạm. */
    code = service_exam_finish(
        services, code, &pending, events, error);

    /* Chỉ bàn giao trạng thái cho handler khi commit thành công.
     * Nếu thất bại thì giải phóng kết quả tạm. */
    if (code == APP_OK) *out = result;
    else exam_state_free(&result);

    return code;
}
