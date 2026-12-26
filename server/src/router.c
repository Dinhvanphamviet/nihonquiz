#include "router.h"
#include "question_bank.h"
#include "service_context.h"

/**
 * @brief Xác định action có đòi người dùng đã đăng nhập không.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
bool router_requires_session(ProtocolAction action)
{
    /* Những thao tác mở giao thức và tạo hoặc khôi phục phiên có thể đi trước đăng nhập. Các
     * action khác vào nhánh mặc định, cần có phiên.
     */
    switch (action) {
    case ACTION_UNKNOWN:
    case ACTION_HELLO:
    case ACTION_PING:
    case ACTION_REGISTER:
    case ACTION_LOGIN:
    case ACTION_RESUME_SESSION:
        return false;
    default:
        return true;
    }
}

/**
 * @brief Kiểm tra điều kiện chung của request trước khi gọi handler.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_AUTH_REQUIRED khi chưa có phiên đăng nhập; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
AppErrorCode router_rejection(const RequestContext *context, const ProtocolRequest *request)
{
    /* Kiểm theo thứ tự giao thức rồi mới đến phiên. Trước HELLO chỉ nhận HELLO. Sau HELLO, nghiệp
     * vụ cần đăng nhập sẽ bị chặn nếu socket chưa gắn phiên.
     */
    if (!context->hello_complete && request->action != ACTION_HELLO) return APP_HANDSHAKE_REQUIRED;
    if (request->action == ACTION_UNKNOWN) return APP_UNKNOWN_ACTION;
    if (request->action == ACTION_HELLO && context->hello_complete) return APP_INVALID_STATE;
    if (router_requires_session(request->action) && !context->has_session) return APP_AUTH_REQUIRED;
    return APP_OK;
}

/**
 * @brief Chọn handler theo action đã giải mã rồi chuyển dữ liệu đến chức năng tương ứng.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode router_dispatch(ServiceContext *services, const RequestContext *context,
                             const ProtocolRequest *request, int64_t now,
                             ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Bước 1: Chặn yêu cầu chưa đủ điều kiện ngay ở đầu vào của router. */
    AppErrorCode code = router_rejection(context, request);
    if (code == APP_OK) {
        /* Bước 2: Dùng mã action làm chỉ số bảng. Ví dụ LIST_ROOMS trỏ tới handle_list_rooms, rồi
         * handler gọi nghiệp vụ phòng.
         */
        static const ProtocolHandler handlers[] = {
            [ACTION_HELLO] = handle_hello,
            [ACTION_PING] = handle_ping,
            [ACTION_REGISTER] = handle_register,
            [ACTION_LOGIN] = handle_login,
            [ACTION_RESUME_SESSION] = handle_resume_session,
            [ACTION_LOGOUT] = handle_logout,
            [ACTION_GET_PROFILE] = handle_get_profile,
            [ACTION_UPDATE_PROFILE] = handle_update_profile,
            [ACTION_LIST_TOPICS] = handle_list_topics,
            [ACTION_LIST_QUESTION_TYPES] = handle_list_question_types,
            [ACTION_CREATE_ROOM] = handle_create_room,
            [ACTION_LIST_ROOMS] = handle_list_rooms,
            [ACTION_JOIN_ROOM] = handle_join_room,
            [ACTION_GET_ROOM] = handle_get_room,
            [ACTION_LIST_ROOM_MEMBERS] = handle_list_room_members,
            [ACTION_LEAVE_ROOM] = handle_leave_room,
            [ACTION_START_ROOM] = handle_start_room,
            [ACTION_CLOSE_ROOM] = handle_close_room,
            [ACTION_START_PRACTICE] = handle_start_practice,
            [ACTION_GET_ROOM_RESULTS] = handle_get_room_results,
            [ACTION_GET_EXAM] = handle_get_exam,
            [ACTION_GET_EXAM_ANSWERS] = handle_get_exam_answers,
            [ACTION_GET_EXAM_SECTION] = handle_get_exam_section,
            [ACTION_GET_ASSET] = handle_get_asset,
            [ACTION_UPDATE_ANSWER] = handle_update_answer,
            [ACTION_CLEAR_ANSWER] = handle_clear_answer,
            [ACTION_SUBMIT_EXAM] = handle_submit_exam,
            [ACTION_LIST_MY_EXAMS] = handle_list_my_exams,
            [ACTION_GET_HISTORY] = handle_get_history,
            [ACTION_BANK_LIST_TOPICS] = handle_bank_list_topics,
            [ACTION_BANK_GET_TYPE_CATALOG] = handle_bank_get_type_catalog,
            [ACTION_BANK_LIST_QUESTIONS] = handle_bank_list_questions,
            [ACTION_BANK_GET_QUESTION] = handle_bank_get_question,
            [ACTION_BANK_CREATE_QUESTION] = handle_bank_create_question,
            [ACTION_BANK_UPDATE_QUESTION] = handle_bank_update_question,
            [ACTION_BANK_SET_QUESTION_ACTIVE] = handle_bank_set_question_active,
            [ACTION_BANK_LIST_ASSETS] = handle_bank_list_assets,
            [ACTION_BANK_GET_ASSET_CHUNK] = handle_bank_get_asset_chunk,
            [ACTION_BANK_UPLOAD_BEGIN] = handle_bank_upload_begin,
            [ACTION_BANK_UPLOAD_CHUNK] = handle_bank_upload_chunk,
            [ACTION_BANK_UPLOAD_FINISH] = handle_bank_upload_finish,
            [ACTION_BANK_UPLOAD_ABORT] = handle_bank_upload_abort
        };
        /* Bước 3: Kiểm tra action nằm trong bảng và có hàm xử lý trước khi gọi. Router trả lại
         * chính kết quả của handler.
         */
        const unsigned action = (unsigned)request->action;
        if (action < sizeof handlers / sizeof handlers[0] && handlers[action])
            return handlers[action](services, context, request, now, out, events, error);
        code = APP_INTERNAL_ERROR;
    }
    app_error_set(error, code);
    if (code == APP_INTERNAL_ERROR && error != NULL) error->message = "Action is not available yet";
    return code;
}
