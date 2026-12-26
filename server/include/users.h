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
/**
 * Tạo user với role user trong transaction caller, không nhận role từ đầu vào.
 * @param db DB đang có transaction ghi.
 * @param username Username đã chuẩn hóa bởi service.
 * @param display_name Tên đã trim/kiểm tra bởi service.
 * @param encoded_password Hash encoded, được sao chép khi bind SQL.
 * @param out Profile độc lập thuộc caller.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, USERNAME_TAKEN, INVALID_STATE hoặc lỗi DB/cấp phát.
 */
AppErrorCode repo_register_user_tx(sqlite3 *db, StringView username, StringView display_name,
                             StringView encoded_password, User *out, AppError *error);
/**
 * Tra tài khoản và hash nội bộ trong snapshot caller.
 * @param db DB đang có transaction.
 * @param username Username đã chuẩn hóa, so khớp NOCASE trong DB.
 * @param found false khi không có, không coi là lỗi.
 * @param out Record độc lập; không đưa password_hash vào response/log.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi DB/cấp phát/đầu vào.
 */
AppErrorCode repo_find_user_by_username_tx(sqlite3 *db, StringView username, bool *found,
                                       UserAuthRecord *out, AppError *error);
/**
 * Đọc profile và role hiện tại từ DB, không lấy role từ registry.
 * @param db DB có transaction của caller.
 * @param user_id ID tài khoản cần đọc.
 * @param found false khi tài khoản không tồn tại.
 * @param out Profile sở hữu bộ nhớ, không có hash/token.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi DB/cấp phát/đầu vào.
 */
AppErrorCode repo_find_user_by_id_tx(sqlite3 *db, int64_t user_id, bool *found, User *out, AppError *error);
/**
 * Chỉ cập nhật display_name trong transaction ghi của caller.
 * @param db DB đang có transaction ghi.
 * @param user_id ID đã kiểm tra quyền.
 * @param name Tên đã chuẩn hóa.
 * @param found false khi user không còn tồn tại.
 * @param out Profile độc lập sau cập nhật.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi DB/cấp phát/đầu vào.
 */
AppErrorCode repo_update_profile_tx(sqlite3 *db, int64_t user_id, StringView name,
                                         bool *found, User *out, AppError *error);
/** Xóa hash và giải phóng profile. @param value Record sở hữu hoặc NULL; gọi lặp an toàn. */
void user_auth_record_free(UserAuthRecord *value);
#endif
