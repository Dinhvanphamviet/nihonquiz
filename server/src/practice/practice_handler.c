/** @file practice_handler.c
 * @brief Xử lý action START_PRACTICE bằng validator và serializer dùng chung.
 */
#include "practice.h"
#include "router.h"
#include "../exam/exam_internal.h"

/**
 * @brief Kiểm tra request, tạo lượt luyện tập và dựng phản hồi trạng thái.
 * @param services Ngữ cảnh dịch vụ được mượn.
 * @param context Phiên và kết nối của người gọi, được service xác minh lại.
 * @param request Request START_PRACTICE chứa cấu hình theo giao thức hiện có.
 * @param now Thời gian server theo giây Unix.
 * @param out Nhận phản hồi thành công; giải phóng bằng protocol_response_free.
 * @param events Danh sách sự kiện rỗng; bên gọi luôn xử lý/giải phóng kể cả khi dựng phản hồi lỗi.
 * @param error Nhận mã lỗi, có thể NULL.
 * @return APP_OK hoặc lỗi kiểm tra payload, nghiệp vụ, DB hay dựng phản hồi.
 * @note Lỗi dựng phản hồi sau COMMIT không hủy bài đã tạo; không tự gửi lại thao tác tạo bài.
 */
AppErrorCode handle_start_practice(ServiceContext *services, const RequestContext *context,
                                   const ProtocolRequest *request, int64_t now,
                                   ProtocolResponse *out, EventBatch *events, AppError *error)
{
    if (!request || !out || request->action != ACTION_START_PRACTICE)
        return exam_error(error, APP_INVALID_PAYLOAD);
    /* Dùng lại validator T03 cho kiểu dữ liệu, miền giá trị và trường mở rộng, kể cả khi gọi ngoài tầng mạng. */
    AppErrorCode code = protocol_validate_request_payload(request->action, request->payload);
    ExamConfig config = {0};
    ExamState state = {0};
    if (code == APP_OK) code = exam_config_parse(json_object_get(request->payload, "config"), &config);
    if (code == APP_OK) code = practice_start(services, context, &config, now, &state, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:o}", "exam", exam_state_json(&state)), now, out, error);
    exam_config_free(&config);
    exam_state_free(&state);
    return exam_error(error, code);
}
