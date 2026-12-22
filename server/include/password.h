/*
 * Tệp: password.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: API băm, xác minh mật khẩu bằng libsodium và giải phóng dữ liệu hash.
 * Không thực hiện truy vấn DB hoặc xử lý socket.
 */

#ifndef NIHONQUIZ_PASSWORD_H
#define NIHONQUIZ_PASSWORD_H
#include "models.h"
#define NQ_PASSWORD_MIN_BYTES 8u
#define NQ_PASSWORD_MAX_BYTES 128u
#define NQ_REGISTRATION_PASSWORD_MIN_CHARACTERS 9u

/**
 * Kiểm tra mật khẩu đăng ký: ít nhất 9 ký tự Unicode, có số và ký hiệu ASCII.
 * @param password Chuỗi UTF-8 mượn, tối đa 128 byte; không trim, cấm NUL ẩn.
 * @return true khi hợp lệ; khoảng trắng/chữ Unicode không thay thế ký hiệu đặc biệt.
 * @note Không dùng chính sách này cho đăng nhập hoặc băm hash của tài khoản cũ.
 */
bool password_registration_valid(StringView password);

/**
 * Băm mật khẩu UTF-8 8–128 byte bằng Argon2id, salt ngẫu nhiên của libsodium.
 * @param password Chuỗi mượn, không trim; cấm NUL ẩn.
 * @param out_encoded Hash encoded thuộc caller; xóa bằng password_hash_clear.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD hoặc INTERNAL_ERROR khi thư viện/cấp phát lỗi.
 */
AppErrorCode password_hash(StringView password, OwnedString *out_encoded, AppError *error);
/**
 * Xác minh theo tham số trong hash encoded, không tự đổi hash trong DB.
 * @param password Mật khẩu mượn, giữ nguyên khoảng trắng.
 * @param encoded Hash mượn; không yêu cầu NUL kết thúc.
 * @param out_matches true khi khớp, false khi sai; đặt false trước kiểm tra.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK kể cả sai mật khẩu; hash hỏng trả INTERNAL_ERROR.
 */
AppErrorCode password_verify(StringView password, StringView encoded, bool *out_matches, AppError *error);
/** Xóa hash trước giải phóng. @param value Chuỗi sở hữu hoặc NULL; gọi lặp an toàn. */
void password_hash_clear(OwnedString *value);
#endif
