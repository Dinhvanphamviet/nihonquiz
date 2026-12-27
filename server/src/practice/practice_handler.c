/** @file practice_handler.c
 * @brief Xử lý action START_PRACTICE bằng validator và serializer dùng chung.
 */
#include "practice.h"
#include "router.h"
#include "../exam/exam_internal.h"

/**
 * @brief Kiểm tra request, tạo lượt luyện tập và dựng phản hồi trạng thái.
 *
 * @par Luồng Client → Server — startPractice() → sendTimedExamRequest() → sendExamRequest() → START_PRACTICE → handle_start_practice() → service_start_practice() → repo_start_practice_insert_exam_tx() → repo_insert_exam_draft_tx()
 *
 * Sau khi tạo đề nháp, service gọi repo_exam_plan_store_tx() rồi service_exam_start_tx().
 *
 * @param[in,out] services Ngữ cảnh dịch vụ được mượn.
 * @param[in] context Phiên và kết nối của người gọi, được service xác minh lại.
 * @param[in] request Request START_PRACTICE chứa cấu hình theo giao thức hiện có.
 * @param[in] now Thời gian server theo giây Unix.
 * @param[out] out Nhận phản hồi thành công; giải phóng bằng protocol_response_free.
 * @param[in,out] events Danh sách sự kiện rỗng; bên gọi luôn xử lý/giải phóng kể cả khi dựng
 *   phản hồi lỗi.
 * @param[out] error Nhận mã lỗi, có thể NULL.
 * @return APP_OK hoặc lỗi kiểm tra payload, nghiệp vụ, DB hay dựng phản hồi.
 */
AppErrorCode handle_start_practice(ServiceContext *services, const RequestContext *context,
                                   const ProtocolRequest *request, int64_t now,
                                   ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Bước 1: Kiểm tra request/out/action, rồi dùng validator giao thức kiểm tra payload. */
    if (!request || !out || request->action != ACTION_START_PRACTICE)
        return exam_error(error, APP_INVALID_PAYLOAD);
    /* Dùng lại validator T03 cho kiểu dữ liệu, miền giá trị và trường mở rộng, kể cả khi gọi ngoài tầng mạng. */
    AppErrorCode code = protocol_validate_request_payload(request->action, request->payload);
    /* Bước 2: Parse cấu hình đề và gọi service_start_practice để tạo, chọn đề và bắt đầu lượt luyện tập. */
    ExamConfig config = {0};
    ExamState state = {0};
    /* Chỉ phân tích cấu hình đã qua kiểm tra. Nếu bước nào lỗi thì bỏ qua bước sau và dọn cả hai cấu trúc tạm. */
    if (code == APP_OK) code = exam_config_parse(json_object_get(request->payload, "config"), &config);
    if (code == APP_OK) code = service_start_practice(services, context, &config, now, &state, events, error);
    /* Bước 3: Dựng response trạng thái khi thành công; luôn dọn config/state tạm rồi trả mã xử lý. */
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:o}", "exam", exam_state_json(&state)), now, out, error);
    exam_config_free(&config);
    exam_state_free(&state);
    return exam_error(error, code);
}
