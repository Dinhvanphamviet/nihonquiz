/* T07 - Đinh Văn Phạm Việt: adapter sáu action tài khoản; router do Quân nối. */
#include "auth_internal.h"

/**
 * @brief Mượn chuỗi JSON đã qua codec; service vẫn kiểm tra chuẩn hóa nghiệp vụ.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] key Chuỗi hoặc dãy byte khóa do bên gọi cung cấp.
 * @return Giá trị kiểu <code>StringView</code> tương ứng với kết quả xử lý.
 */
static StringView text_field(const ProtocolRequest *request, const char *key)
{
    const json_t *value = request ? json_object_get(request->payload, key) : NULL;
    return (StringView){json_string_value(value), json_string_length(value)};
}

/**
 * @brief Dựng đúng DTO User, không có password hash/token.
 * @param[in] user ID tài khoản, tên đăng nhập và tên hiển thị do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *user_json(const User *user)
{
    return json_pack("{s:I,s:s%,s:s%,s:s}", "id", (json_int_t)user->id,
        "username", user->username.data, user->username.length,
        "display_name", user->display_name.data, user->display_name.length,
        "role", user->role == ROLE_ADMIN ? "admin" : "user");
}

/**
 * @brief Dựng envelope thành công; kích thước DTO auth bị chặn bởi giới hạn tên/token.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode respond(const ProtocolRequest *request, int64_t now, json_t *payload,
    ProtocolResponse *out, AppError *error)
{
    if (!payload) return auth_error(error, APP_INTERNAL_ERROR);
    AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}

/**
 * @brief Xử lý REGISTER, trả User role user sau commit và không tự đăng nhập.
 * @param[in,out] services DB/registry mượn. @param context Kết nối đã HELLO.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã qua codec. @param now Thời gian response.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response sở hữu JSON. @param events Không phát sự kiện khi đăng ký.
 * @param[in] events Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[out] error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi service/encode.
 * @return APP_OK hoặc lỗi service/encode.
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
 * @brief Xử lý LOGIN; chỉ action này xuất token gốc trong session của response.
 * @param[in,out] services DB/registry mượn. @param context Kết nối chưa gắn phiên.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Username/password mượn. @param now Thời điểm tạo phiên.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response thuộc bên gọi. @param events Batch rỗng được bàn giao cho bên gọi.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi xác thực/DB/encode.
 * @return APP_OK hoặc lỗi xác thực/DB/encode.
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
 * @brief Xử lý RESUME_SESSION; không echo token và không gia hạn expires_at.
 * @param[in,out] services DB/registry mượn. @param context Key mới đã HELLO.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Token mượn đã qua codec. @param now Thời gian xác minh.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response User/SessionInfo. @param events Có thể trả SESSION_REPLACED cho
 *   net.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi token/DB/encode.
 * @return APP_OK hoặc lỗi token/DB/encode.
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
 * @brief Xử lý LOGOUT, trả payload rỗng sau thu hồi DB và detach map.
 * @param[in,out] services DB/registry mượn. @param context Phiên hiện tại.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Envelope mượn. @param now Thời điểm thu hồi.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response thuộc bên gọi. @param events Không thêm SESSION_ENDED cho chính
 *   socket logout.
 * @param[in] events Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[out] error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi xác thực/DB/encode.
 * @return APP_OK hoặc lỗi xác thực/DB/encode.
 */
AppErrorCode handle_logout(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    (void)events;
    AppErrorCode code = auth_logout(services, context, now, error);
    return code == APP_OK ? respond(request, now, json_object(), out, error) : code;
}

/**
 * @brief Xử lý GET_PROFILE với role hiện tại trong DB, không xuất hash/token.
 * @param[in,out] services DB/registry mượn. @param context Key được xác minh.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Envelope mượn. @param now Thời điểm kiểm tra phiên.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Response User thuộc bên gọi. @param events Không thêm sự kiện.
 * @param[in] events Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[out] error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi xác thực/DB/encode.
 * @return APP_OK hoặc lỗi xác thực/DB/encode.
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
 * @brief Xử lý UPDATE_PROFILE, chỉ đọc display_name và định danh từ phiên.
 * @param[in,out] services DB/registry mượn. @param context Key được xác minh.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã qua codec. @param now Thời điểm kiểm tra phiên.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Profile sau commit. @param events ROOM_LIST_UPDATED nếu tên chủ phòng đổi.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Lỗi tĩnh, có thể NULL. @return APP_OK hoặc lỗi service/encode.
 * @return APP_OK hoặc lỗi service/encode.
 */
AppErrorCode handle_update_profile(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    User user = {0};
    AppErrorCode code = auth_update_profile(services, context, text_field(request, "display_name"), now, &user, events, error);
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o}", "user", user_json(&user)), out, error);
    user_free(&user); return code;
}
