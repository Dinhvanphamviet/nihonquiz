/* T07 - Đinh Văn Phạm Việt: adapter sáu action tài khoản; router do Quân nối. */
#include "auth_internal.h"

/**
 * @brief Lấy trường chuỗi trong payload để chuyển dữ liệu yêu cầu cho service.
 *
 * Mượn chuỗi JSON đã qua codec; service vẫn kiểm tra chuẩn hóa nghiệp vụ.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] key Chuỗi hoặc dãy byte khóa do bên gọi cung cấp.
 * @return Giá trị kiểu <code>StringView</code> tương ứng với kết quả xử lý.
 */
static StringView text_field(const ProtocolRequest *request, const char *key)
{
    /* Bước 1: Lấy trường theo key từ payload; request rỗng cho giá trị NULL. */
    const json_t *value = request ? json_object_get(request->payload, key) : NULL;
    /* Bước 2: Trả StringView mượn con trỏ và độ dài chuỗi JSON, không cấp phát bản sao. */
    return (StringView){json_string_value(value), json_string_length(value)};
}

/**
 * @brief Tạo đối tượng JSON chứa thông tin công khai của tài khoản.
 *
 * Dựng đúng DTO User, không có password hash/token.
 * @param[in] user ID tài khoản, tên đăng nhập và tên hiển thị do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *user_json(const User *user)
{
    /* Bước 1: Chọn các trường công khai id, username, display_name và đổi role sang chuỗi. Dùng json_pack tạo đối tượng User; trả NULL nếu không cấp phát được JSON. */
    return json_pack("{s:I,s:s%,s:s%,s:s}", "id", (json_int_t)user->id,
        "username", user->username.data, user->username.length,
        "display_name", user->display_name.data, user->display_name.length,
        "role", user->role == ROLE_ADMIN ? "admin" : "user");
}

/**
 * @brief Tạo phản hồi thành công cho yêu cầu tài khoản.
 *
 * Dựng envelope thành công; kích thước DTO auth bị chặn bởi giới hạn tên/token.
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
    /* Nếu không tạo được JSON, trả lỗi nội bộ trước khi chuyển quyền sở hữu cho phản hồi. */
    /* Bước 1: Từ chối payload NULL, rồi dựng response thành công với request và thời gian server. */
    if (!payload) return auth_error(error, APP_INTERNAL_ERROR);
    AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    /* Bước 2: Giảm tham chiếu payload tạm và trả mã dựng response cho caller. */
    json_decref(payload);
    return code;
}

/**
 * @brief Tiếp nhận yêu cầu đăng ký và trả thông tin tài khoản vừa tạo.
 *
 * Xử lý REGISTER, trả User role user sau commit và không tự đăng nhập.
 *
 * @par Luồng Client → Server — register() → sendAccountRequest() → REGISTER → handle_register() → service_register() → repo_register_user_tx() → repo_find_user_by_id_tx()
 *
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
    /* Bước 1: Đọc username, display_name, password thành RegisterInput mượn từ request. */
    (void)events;
    const RegisterInput input = {text_field(request, "username"), text_field(request, "display_name"), text_field(request, "password")};
    User user = {0};
    /* Bước 2: Gọi service_register; chỉ dựng payload User khi service thành công. */
    AppErrorCode code = service_register(services, context, &input, &user, error);
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o}", "user", user_json(&user)), out, error);
    /* Bước 3: Giải phóng User tạm ở cả đường thành công và lỗi rồi trả mã xử lý. */
    user_free(&user); return code;
}

/**
 * @brief Tiếp nhận yêu cầu đăng nhập và trả thông tin tài khoản cùng token phiên mới.
 *
 * Xử lý LOGIN; chỉ action này xuất token gốc trong session của response.
 *
 * @par Luồng Client → Server — login() → sendAccountRequest() → LOGIN → handle_login() → service_login() → repo_find_user_by_username_tx() → verify_credentials() → repo_find_user_by_id_tx() → repo_create_session_tx()
 *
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
    /* Bước 1: Đọc thông tin đăng nhập, khởi tạo LoginResult rỗng và gọi service_login. */
    const LoginInput input = {text_field(request, "username"), text_field(request, "password")};
    LoginResult result = {0};
    AppErrorCode code = service_login(services, context, &input, now, &result, events, error);
    /* Chỉ đưa token vào phản hồi đăng nhập thành công. Dù đóng gói lỗi vẫn phải xóa dữ liệu phiên tạm. */
    /* Bước 2: Nếu thành công, đóng gói User cùng resume_token và expires_at vào response. */
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o,s:{s:s,s:I}}", "user", user_json(&result.user),
        "session", "resume_token", result.session.resume_token, "expires_at", (json_int_t)result.session.expires_at), out, error);
    /* Bước 3: Dọn LoginResult sau khi response đã sao chép dữ liệu và trả mã lỗi hoặc thành công. */
    login_result_free(&result); return code;
}

/**
 * @brief Tiếp nhận yêu cầu khôi phục phiên và trả thông tin tài khoản cùng hạn phiên.
 *
 * Xử lý RESUME_SESSION; không echo token và không gia hạn expires_at.
 *
 * @par Luồng Client → Server — resumeSession() → RESUME_SESSION → handle_resume_session() → service_resume_session() → repo_lookup_valid_session_tx() → repo_find_user_by_id_tx() → finish_binding()
 *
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
    /* Bước 1: Đọc resume_token và gọi service_resume_session để xác minh, gắn lại phiên và thu nhận sự kiện. */
    ResumeResult result = {0};
    AppErrorCode code = service_resume_session(services, context, text_field(request, "resume_token"), now, &result, events, error);
    /* Bước 2: Khi thành công, trả User và expires_at; response này không chứa lại token. */
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o,s:{s:I}}", "user", user_json(&result.user),
        "session", "expires_at", (json_int_t)result.session.expires_at), out, error);
    /* Bước 3: Giải phóng ResumeResult tạm và trả mã xử lý cuối cùng. */
    resume_result_free(&result); return code;
}

/**
 * @brief Tiếp nhận yêu cầu đăng xuất và trả phản hồi xác nhận khi thành công.
 *
 * Xử lý LOGOUT, trả payload rỗng sau thu hồi DB và detach map.
 *
 * @par Luồng Client → Server — logout() → LOGOUT → handle_logout() → service_logout() → repo_check_bound_session_tx() → repo_revoke_session_tx() → session_detach_connection()
 *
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
    /* Bước 1: Gọi service_logout để thu hồi phiên và gỡ liên kết kết nối theo kết quả giao dịch. */
    (void)events;
    AppErrorCode code = service_logout(services, context, now, error);
    /* Chỉ xác nhận đăng xuất khi service thu hồi phiên thành công, nếu không giữ nguyên mã lỗi. */
    /* Bước 2: Chỉ dựng response với payload rỗng khi service thành công; còn lại trả nguyên lỗi. */
    return code == APP_OK ? respond(request, now, json_object(), out, error) : code;
}

/**
 * @brief Tiếp nhận yêu cầu xem hồ sơ và trả thông tin tài khoản đang đăng nhập.
 *
 * Xử lý GET_PROFILE với role hiện tại trong DB, không xuất hash/token.
 *
 * @par Luồng Client → Server — getProfile() → sendAccountRequest() → GET_PROFILE → handle_get_profile() → service_get_profile() → require_authenticated() → require_authenticated_tx() → repo_find_user_by_id_tx()
 *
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
    /* Bước 1: Gọi service_get_profile để lấy User theo phiên hiện tại. */
    (void)events;
    User user = {0};
    AppErrorCode code = service_get_profile(services, context, now, &user, error);
    /* Bước 2: Khi thành công, dựng response User; luôn dọn User tạm trước khi trả mã xử lý. */
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o}", "user", user_json(&user)), out, error);
    user_free(&user); return code;
}

/**
 * @brief Tiếp nhận yêu cầu đổi tên hiển thị của tài khoản đang đăng nhập.
 *
 * Xử lý UPDATE_PROFILE, chỉ đọc display_name và định danh từ phiên.
 *
 * @par Luồng Client → Server — updateProfile() → sendAccountRequest() → UPDATE_PROFILE → handle_update_profile() → service_update_profile() → repo_update_profile_tx() → repo_find_user_by_id_tx()
 *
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
    /* Bước 1: Đọc display_name và gọi service_update_profile, nhận User cùng sự kiện liên quan. */
    User user = {0};
    AppErrorCode code = service_update_profile(services, context, text_field(request, "display_name"), now, &user, events, error);
    /* Bước 2: Dựng response khi cập nhật thành công, rồi giải phóng User tạm và trả mã xử lý. */
    if (code == APP_OK) code = respond(request, now, json_pack("{s:o}", "user", user_json(&user)), out, error);
    user_free(&user); return code;
}
