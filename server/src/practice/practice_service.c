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
AppErrorCode service_start_practice(ServiceContext *services, const RequestContext *context, const ExamConfig *input,
                            int64_t now, ExamState *out, EventBatch *events, AppError *error)
{
    if (!services || !services->db || !context || !input || !out || !exam_events_ready(events) ||
        now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return exam_error(error, APP_INVALID_PAYLOAD);
    /* BEGIN thất bại không được rollback giao dịch đang thuộc bên gọi. */
    /* Bước 1: Kiểm tra trạng thái hoặc quyền đầu vào trước khi thao tác ở bước sau. */
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return exam_error(error, code);
    User user = {0};
    ExamConfig config = {0};
    ExamPlan plan = {0};
    ExamState result = {0};
    EventBatch pending = {0};
    int64_t id = 0;
    code = require_authenticated_tx(services, context, now, &user, NULL);
    if (code == APP_OK) code = service_exam_config_validate_tx(services, input, &config, NULL);
    /* Bước 2: Gọi bộ ghép đề dùng chung theo cấu hình đã kiểm tra, rồi lưu snapshot và khởi động lượt luyện tập. */
    if (code == APP_OK) code = service_exam_plan_build_tx(services, &config, &plan, NULL);
    if (code == APP_OK) code = repo_start_practice_insert_exam_tx(services->db, user.id, &config, now, &id, NULL);
    if (code == APP_OK) code = repo_exam_plan_store_tx(services, id, &plan, NULL);
    if (code == APP_OK) code = service_exam_start_tx(services, id, now, &pending, NULL);
    if (code == APP_OK) code = service_exam_get_state_tx(services, user.id, id, now, &result, NULL);
    if (code == APP_OK) code = exam_started_response_fits(&result, "START_PRACTICE");
    user_free(&user);
    exam_config_free(&config);
    exam_plan_free(&plan);
    /* Bước 3: Kết thúc giao dịch theo mã xử lý hiện tại rồi chuyển kết quả về bên gọi. */
    /* Nếu ghép đề, lưu đề hoặc bắt đầu thi lỗi, service_exam_finish hoàn tác cả lượt và loại các sự kiện tạm. */
    code = service_exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else exam_state_free(&result);
    return code;
}
