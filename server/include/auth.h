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
void login_result_free(LoginResult *value);
void resume_result_free(ResumeResult *value);

AppErrorCode auth_register(ServiceContext *, const RequestContext *, const RegisterInput *, User *out, AppError *);

AppErrorCode auth_login(ServiceContext *, const RequestContext *, const LoginInput *,
                        int64_t now, LoginResult *out, EventBatch *events, AppError *);

AppErrorCode auth_resume(ServiceContext *, const RequestContext *, StringView resume_token,
                         int64_t now, ResumeResult *out, EventBatch *events, AppError *);

AppErrorCode auth_logout(ServiceContext *, const RequestContext *, int64_t now, AppError *);
AppErrorCode auth_get_profile(ServiceContext *, const RequestContext *, int64_t now, User *out, AppError *);
AppErrorCode auth_update_profile(ServiceContext *, const RequestContext *, StringView display_name,
                                 int64_t now, User *out, EventBatch *events, AppError *);
#endif
