/*
 * Tệp: users.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: Kiểu dữ liệu nội bộ và API repository tạo, tra cứu, cập nhật tài khoản.
 * Tách dữ liệu hash mật khẩu khỏi hồ sơ công khai; đăng ký luôn tạo ROLE_USER.
 */

#ifndef NIHONQUIZ_USERS_H
#define NIHONQUIZ_USERS_H
#include <sqlite3.h>
#include "models.h"

typedef struct { User user; OwnedString password_hash; } UserAuthRecord;
AppErrorCode user_insert_tx(sqlite3 *, StringView username, StringView display_name,
                             StringView encoded_password, User *out, AppError *);
AppErrorCode user_find_by_username_tx(sqlite3 *, StringView username, bool *found,
                                       UserAuthRecord *out, AppError *);
AppErrorCode user_find_by_id_tx(sqlite3 *, int64_t user_id, bool *found, User *out, AppError *);
AppErrorCode user_update_display_name_tx(sqlite3 *, int64_t user_id, StringView name,
                                         bool *found, User *out, AppError *);
void user_auth_record_free(UserAuthRecord *value);
#endif
