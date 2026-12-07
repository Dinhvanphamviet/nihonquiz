/* T07 - Đinh Văn Phạm Việt: adapter sáu action tài khoản; router do Quân nối. */
#include "auth_internal.h"

/** Mượn chuỗi JSON đã qua codec; service vẫn kiểm tra chuẩn hóa nghiệp vụ. */
static StringView text_field(const ProtocolRequest *request, const char *key)
{
    const json_t *value = request ? json_object_get(request->payload, key) : NULL;
    return (StringView){json_string_value(value), json_string_length(value)};
}

/** Dựng đúng DTO User, không có password hash/token. */
static json_t *user_json(const User *user)
{
    return json_pack("{s:I,s:s%,s:s%,s:s}", "id", (json_int_t)user->id,
        "username", user->username.data, user->username.length,
        "display_name", user->display_name.data, user->display_name.length,
        "role", user->role == ROLE_ADMIN ? "admin" : "user");
}

/** Dựng envelope thành công; kích thước DTO auth bị chặn bởi giới hạn tên/token. */
static AppErrorCode respond(const ProtocolRequest *request, int64_t now, json_t *payload,
    ProtocolResponse *out, AppError *error)
{
    if (!payload) return auth_error(error, APP_INTERNAL_ERROR);
    AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}

/**
 * Xử lý REGISTER, trả User role user sau commit và không tự đăng nhập.
 * @param services DB/registry mượn. @param context Kết nối đã HELLO.
 * @param request Request đã qua codec. @param now Thời gian response.
 * @param out Response sở hữu JSON. @param events Không phát sự kiện khi đăng ký.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi service/encode.
 */
AppErrorCode handle_register(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    (void)events;
    const RegisterInput input = {text_field(request, "username"), text_field(request, "display_name"), text_field(request, "password")};
    User user = {0};
    AppErrorCode code = auth_register(services, context, &input, &user, error);
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o}", "user", user_json(&user)), out, error);
    user_free(&user); return code;
}

/**
 * Xử lý LOGIN; chỉ action này xuất token gốc trong session của response.
 * @param services DB/registry mượn. @param context Kết nối chưa gắn phiên.
 * @param request Username/password mượn. @param now Thời điểm tạo phiên.
 * @param out Response thuộc caller. @param events Batch rỗng được bàn giao cho caller.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi xác thực/DB/encode.
 */
AppErrorCode handle_login(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    const LoginInput input = {text_field(request, "username"), text_field(request, "password")};
    LoginResult result = {0};
    AppErrorCode code = auth_login(services, context, &input, now, &result, events, error);
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o,s:{s:s,s:I}}", "user", user_json(&result.user),
        "session", "resume_token", result.session.resume_token, "expires_at", (json_int_t)result.session.expires_at), out, error);
    login_result_free(&result); return code;
}

/**
 * Xử lý RESUME_SESSION; không echo token và không gia hạn expires_at.
 * @param services DB/registry mượn. @param context Key mới đã HELLO.
 * @param request Token mượn đã qua codec. @param now Thời gian xác minh.
 * @param out Response User/SessionInfo. @param events Có thể trả SESSION_REPLACED cho net.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi token/DB/encode.
 */
AppErrorCode handle_resume_session(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ResumeResult result = {0};
    AppErrorCode code = auth_resume(services, context, text_field(request, "resume_token"), now, &result, events, error);
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o,s:{s:I}}", "user", user_json(&result.user),
        "session", "expires_at", (json_int_t)result.session.expires_at), out, error);
    resume_result_free(&result); return code;
}

/**
 * Xử lý LOGOUT, trả payload rỗng sau thu hồi DB và detach map.
 * @param services DB/registry mượn. @param context Phiên hiện tại.
 * @param request Envelope mượn. @param now Thời điểm thu hồi.
 * @param out Response thuộc caller. @param events Không thêm SESSION_ENDED cho chính socket logout.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi xác thực/DB/encode.
 */
AppErrorCode handle_logout(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    (void)events;
    AppErrorCode code = auth_logout(services, context, now, error);
    return code == APP_OK ? respond(request, now, json_object(), out, error) : code;
}

/**
 * Xử lý GET_PROFILE với role hiện tại trong DB, không xuất hash/token.
 * @param services DB/registry mượn. @param context Key được xác minh.
 * @param request Envelope mượn. @param now Thời điểm kiểm tra phiên.
 * @param out Response User thuộc caller. @param events Không thêm sự kiện.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi xác thực/DB/encode.
 */
AppErrorCode handle_get_profile(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    (void)events;
    User user = {0};
    AppErrorCode code = auth_get_profile(services, context, now, &user, error);
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o}", "user", user_json(&user)), out, error);
    user_free(&user); return code;
}

/**
 * Xử lý UPDATE_PROFILE, chỉ đọc display_name và định danh từ phiên.
 * @param services DB/registry mượn. @param context Key được xác minh.
 * @param request Request đã qua codec. @param now Thời điểm kiểm tra phiên.
 * @param out Profile sau commit. @param events ROOM_LIST_UPDATED nếu tên chủ phòng đổi.
 * @param error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi service/encode.
 */
AppErrorCode handle_update_profile(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    User user = {0};
    AppErrorCode code = auth_update_profile(services, context, text_field(request, "display_name"), now, &user, events, error);
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o}", "user", user_json(&user)), out, error);
    user_free(&user); return code;
}
