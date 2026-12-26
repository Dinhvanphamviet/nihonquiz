/*
 * Tệp: auth.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: Kiểu dữ liệu và API đăng ký, đăng nhập, khôi phục phiên, đăng xuất và hồ sơ.
 * Điều phối module user, password và session; không trực tiếp xử lý socket.
 */

#ifndef NIHONQUIZ_AUTH_H
#define NIHONQUIZ_AUTH_H
#include "events.h"

#define NQ_USERNAME_MIN_BYTES 3u
#define NQ_USERNAME_MAX_BYTES 32u
#define NQ_DISPLAY_NAME_MAX_BYTES 200u

typedef struct { StringView username, display_name, password; } RegisterInput;
typedef struct { StringView username, password; } LoginInput;
typedef struct { User user; SessionCredentials session; } LoginResult;
typedef struct { User user; SessionInfo session; } ResumeResult;
/** Xóa token và giải phóng user. @param value Kết quả thuộc caller hoặc NULL. */
void login_result_free(LoginResult *value);
/** Giải phóng user và đặt về 0. @param value Kết quả thuộc caller hoặc NULL. */
void resume_result_free(ResumeResult *value);

/**
 * Kiểm tra kết nối đã HELLO và chưa có phiên. Dùng được khi payload auth chưa hợp lệ.
 * @param services DB/registry mượn; tự mở snapshot đọc nếu có binding.
 * @param context Key kết nối hiện tại.
 * @param request_time Thời điểm Unix giây do caller truyền; NULL dùng đồng hồ hiện tại khi cần.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK nếu chưa có phiên, ALREADY_AUTHENTICATED nếu phiên còn hiệu lực,
 *         INVALID_SESSION nếu phiên đã mất hiệu lực, hoặc lỗi handshake/DB.
 */
AppErrorCode auth_require_unauthenticated(ServiceContext *services, const RequestContext *context,
                                          const int64_t *request_time, AppError *error);

/**
 * Chuẩn hóa username/tên, băm ngoài transaction rồi tạo user; không tự login.
 * @param services DB/registry mượn, service tự quản lý transaction ghi.
 * @param context Kết nối đã HELLO, chưa gắn phiên.
 * @param input Dữ liệu mượn; username ASCII lower, tên trim Unicode; password giữ nguyên.
 * @param out Profile độc lập role user khi commit thành công.
 * @param error Lỗi tĩnh, có thể NULL.
 * @note Nếu key còn binding, kiểm tra phiên DB bằng đồng hồ UTC hiện tại;
 *       binding hết hạn/thu hồi trả INVALID_SESSION, không tạo user.
 * @return APP_OK, USERNAME_TAKEN, INVALID_PAYLOAD, lỗi trạng thái/DB/mật mã.
 */
AppErrorCode service_register(ServiceContext *services, const RequestContext *context, const RegisterInput *input, User *out, AppError *error);

/**
 * Xác thực mật khẩu, lưu phiên rồi bind; không trực tiếp gửi mạng.
 * @param services DB/registry do app sở hữu; không mở transaction trước lời gọi.
 * @param context Kết nối đã HELLO, chưa gắn phiên.
 * @param input Username/password mượn, không ghi log.
 * @param now Unix timestamp giây lúc tạo phiên, hạn tuyệt đối 24 giờ.
 * @param out User và token thuộc caller; chỉ LOGIN trả token trên dây.
 * @param events Batch rỗng; LOGIN mới không thay phiên độc lập khác.
 * @param error Lỗi tĩnh, có thể NULL.
 * @note Binding hiện có chỉ trả ALREADY_AUTHENTICATED khi DB xác nhận còn hiệu lực
 *       tại now; hết hạn/thu hồi trả INVALID_SESSION, không tự detach/đổi phiên.
 * @note Marker disabled-demo-account trong dữ liệu mẫu dùng dummy hash rồi bị từ chối;
 *       không coi các hash khác bị hỏng là tài khoản bị vô hiệu hóa.
 * @return APP_OK, INVALID_CREDENTIALS cho sai username/password hoặc marker demo, lỗi trạng thái/DB.
 */
AppErrorCode service_login(ServiceContext *services, const RequestContext *context, const LoginInput *input,
                        int64_t now, LoginResult *out, EventBatch *events, AppError *error);

/**
 * Khôi phục token cũ, không tạo bài/phòng/phiên mới hoặc gia hạn token.
 * @param services DB/registry mượn, tự mở transaction đọc.
 * @param context Kết nối mới đã HELLO, chưa gắn phiên.
 * @param resume_token Token gốc mượn, không lưu/log.
 * @param now Thời điểm kiểm tra hạn.
 * @param out User và expires_at, không có token gốc.
 * @param events Batch rỗng; nhận SESSION_REPLACED theo key cũ sau khi mất quyền.
 * @param error Lỗi tĩnh, có thể NULL.
 * @note Xác minh binding của key hiện tại trước token yêu cầu; phiên hiện tại
 *       hết hạn/thu hồi trả INVALID_SESSION và giữ nguyên các binding khác.
 * @return APP_OK, INVALID_PAYLOAD, INVALID_SESSION hoặc lỗi trạng thái/DB.
 */
AppErrorCode service_resume_session(ServiceContext *services, const RequestContext *context, StringView resume_token,
                         int64_t now, ResumeResult *out, EventBatch *events, AppError *error);

/**
 * Thu hồi phiên DB trước commit rồi mới gỡ map; không sửa bài/phòng.
 * @param services DB/registry mượn.
 * @param context Kết nối hiện tại, danh tính lấy từ registry.
 * @param now Thời điểm logout.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi xác thực/DB; commit lỗi giữ binding và phiên cũ.
 */
AppErrorCode service_logout(ServiceContext *services, const RequestContext *context, int64_t now, AppError *error);
/**
 * Đọc profile/role hiện tại, không trả hash hoặc token.
 * @param services DB/registry mượn, tự mở transaction đọc.
 * @param context Snapshot kết nối hiện hành.
 * @param now Thời điểm kiểm tra phiên.
 * @param out User độc lập thuộc caller.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi xác thực/DB.
 */
AppErrorCode service_get_profile(ServiceContext *services, const RequestContext *context, int64_t now, User *out, AppError *error);
/**
 * Chỉ đổi tên chính mình; nếu đổi tên chủ phòng, tạo invalidation sau commit.
 * @param services DB/registry mượn, tự mở transaction ghi.
 * @param context Danh tính server xác minh, bỏ qua user_id/role từ payload.
 * @param display_name Tên UTF-8 sau trim phải dài 1–200 byte.
 * @param now Thời điểm kiểm tra phiên.
 * @param out User độc lập sau commit.
 * @param events Batch rỗng, có thể nhận ROOM_LIST_UPDATED; caller phát sau response.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD hoặc lỗi xác thực/DB; rollback không trả sự kiện.
 */
AppErrorCode service_update_profile(ServiceContext *services, const RequestContext *context, StringView display_name,
                                 int64_t now, User *out, EventBatch *events, AppError *error);
#endif
