/* T07 - Đinh Văn Phạm Việt: mật khẩu Argon2id, không truy cập DB/socket. */
#include "auth_internal.h"
#include <sodium.h>

/**
 * @brief Kiểm tra mật khẩu có đáp ứng chính sách đăng ký tài khoản hay không.
 *
 * Kiểm tra mật khẩu đăng ký: ít nhất 9 ký tự Unicode, có số và ký hiệu ASCII.
 * @param[in] password Chuỗi UTF-8 mượn, tối đa 128 byte; không trim, cấm NUL ẩn.
 * @return true khi hợp lệ; khoảng trắng/chữ Unicode không thay thế ký hiệu đặc biệt.
 */
bool password_registration_valid(StringView password)
{
    /* Bước 1: Kiểm tra chuỗi và giới hạn byte trước khi duyệt mật khẩu UTF-8. */
    if (password.length > NQ_PASSWORD_MAX_BYTES || !auth_text(password)) return false;
    /* Bước 2: Đếm ký tự qua byte đầu code point, đồng thời ghi nhận chữ số và ký tự đặc biệt ASCII. */
    size_t characters = 0;
    bool number = false, special = false;
    for (size_t i = 0; i < password.length; ++i) {
        unsigned char c = (unsigned char)password.data[i];
        if ((c & 0xc0) != 0x80) ++characters;
        if (c >= '0' && c <= '9') number = true;
        if ((c >= 0x21 && c <= 0x2f) || (c >= 0x3a && c <= 0x40)
            || (c >= 0x5b && c <= 0x60) || (c >= 0x7b && c <= 0x7e)) special = true;
    }
    /* Bước 3: Chấp nhận khi đủ số ký tự tối thiểu và có cả chữ số lẫn ký tự đặc biệt. */
    return characters >= NQ_REGISTRATION_PASSWORD_MIN_CHARACTERS && number && special;
}

/**
 * @brief Tạo chuỗi băm Argon2id để lưu mật khẩu dưới dạng băm.
 *
 * Băm mật khẩu UTF-8 8–128 byte bằng Argon2id, salt ngẫu nhiên của libsodium.
 * @param[in] password Chuỗi mượn, không trim; cấm NUL ẩn.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD hoặc INTERNAL_ERROR khi thư viện/cấp phát lỗi.
 */
AppErrorCode password_hash(StringView password, OwnedString *out, AppError *error)
{
    /* Bước 1: Kiểm tra đầu ra, độ dài mật khẩu, chuỗi hợp lệ và khởi tạo libsodium. */
    if (!out || password.length < NQ_PASSWORD_MIN_BYTES || password.length > NQ_PASSWORD_MAX_BYTES || !auth_text(password))
        return auth_error(error, APP_INVALID_PAYLOAD);
    /* Không tạo hash khi thư viện mật khẩu chưa sẵn sàng. Đây là lỗi server, không phải lỗi mật khẩu yếu. */
    if (sodium_init() < 0) return auth_error(error, APP_INTERNAL_ERROR);
    /* Bước 2: Gọi API Argon2id của libsodium với mức tài nguyên INTERACTIVE; sao chép chuỗi hash khi thành công. */
    char encoded[crypto_pwhash_STRBYTES] = {0};
    int rc = crypto_pwhash_str_alg(encoded, password.data, password.length,
        crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE, crypto_pwhash_ALG_ARGON2ID13);
    /* Chỉ cấp phát bản sao khi đã tạo được chuỗi băm. Lỗi băm hoặc cấp phát đều được báo cho bên gọi. */
    if (rc == 0) {
        size_t length = strlen(encoded);
        out->data = malloc(length + 1);
        if (out->data) { memcpy(out->data, encoded, length + 1); out->length = length; }
    }
    /* Bước 3: Xóa buffer hash tạm bằng sodium_memzero, trả lỗi nếu băm hoặc cấp phát thất bại. */
    sodium_memzero(encoded, sizeof encoded);
    return auth_error(error, rc == 0 && out->data ? APP_OK : APP_INTERNAL_ERROR);
}

/**
 * @brief Kiểm tra mật khẩu nhập vào có khớp với chuỗi băm được cung cấp hay không.
 *
 * Xác minh theo tham số trong hash encoded, không tự đổi hash trong DB.
 * @param[in] password Mật khẩu mượn, giữ nguyên khoảng trắng.
 * @param[in] encoded Hash mượn; không yêu cầu NUL kết thúc.
 * @param[out] out_matches true khi khớp, false khi sai; đặt false trước kiểm tra.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK kể cả sai mật khẩu; hash hỏng trả INTERNAL_ERROR.
 */
AppErrorCode password_verify(StringView password, StringView encoded, bool *out_matches, AppError *error)
{
    /* Bước 1: Đặt matches=false; kiểm tra mật khẩu, định dạng buffer hash và khởi tạo libsodium. */
    if (out_matches) *out_matches = false;
    if (!out_matches || password.length < NQ_PASSWORD_MIN_BYTES || password.length > NQ_PASSWORD_MAX_BYTES || !auth_text(password))
        return auth_error(error, APP_INVALID_PAYLOAD);
    /* Hash lưu trong DB không hợp lệ là lỗi nội bộ. Không truyền chuỗi có NUL ở giữa cho libsodium. */
    if (!encoded.data || encoded.length >= crypto_pwhash_STRBYTES || memchr(encoded.data, 0, encoded.length)
        || sodium_init() < 0) return auth_error(error, APP_INTERNAL_ERROR);
    /* Bước 2: Sao chép hash vào buffer kết thúc bằng NUL, dùng API libsodium kiểm tra rồi xác minh mật khẩu. */
    char hash[crypto_pwhash_STRBYTES] = {0};
    memcpy(hash, encoded.data, encoded.length);
    int valid = crypto_pwhash_str_needs_rehash(hash, crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE);
    /* Chỉ xác minh khi định dạng hash hợp lệ. Mật khẩu sai cho kết quả false, không phải lỗi thực thi. */
    if (valid >= 0) *out_matches = crypto_pwhash_str_verify(hash, password.data, password.length) == 0;
    /* Bước 3: Xóa buffer tạm; hash không hợp lệ trả lỗi nội bộ, còn không khớp mật khẩu vẫn trả APP_OK với matches=false. */
    sodium_memzero(hash, sizeof hash);
    return auth_error(error, valid < 0 ? APP_INTERNAL_ERROR : APP_OK);
}
