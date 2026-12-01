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

AppErrorCode password_hash(StringView password, OwnedString *out_encoded, AppError *);
AppErrorCode password_verify(StringView password, StringView encoded, bool *out_matches, AppError *);
void password_hash_clear(OwnedString *value);
#endif
