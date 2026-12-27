/**
 * @file tls_transport.c
 * @author Nguyễn Minh Quân
 * @brief Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 */

#include "net_internal.h"

#include <errno.h>
#include <limits.h>
#include <openssl/err.h>
#include <stdlib.h>

/**
 * @brief Tạo cấu hình TLS dùng chung cho server và nạp chứng chỉ với khóa riêng.
 * @par Luồng gọi
 * app_init() → tls_context_create().
 *
 * @param[in] config Cấu hình cổng, đường dẫn DB, TLS, media và số client do bên gọi cung cấp.
 * @param[out] out Nhận cấu hình TLS nếu mở đủ chứng chỉ và khóa; bên gọi dọn bằng
 *   tls_context_destroy.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi out nhận cấu hình; APP_INVALID_PAYLOAD khi thiếu đường dẫn,
 *   APP_INTERNAL_ERROR khi cấp phát hoặc nạp TLS lỗi.
 */
AppErrorCode tls_context_create(const ServerConfig *config, TlsContext **out, AppError *error)
{
    if (config->certificate_path.data == NULL || config->private_key_path.data == NULL)
        return net_error(error, APP_INVALID_PAYLOAD, "Server TLS requires a certificate and private key");

    /* Bước 1: Tạo ngữ cảnh TLS dùng chung cho listener và đặt phiên bản tối thiểu là TLS 1.2. */
    TlsContext *tls = calloc(1, sizeof *tls);
    if (tls == NULL) return net_error(error, APP_INTERNAL_ERROR, "Cannot allocate TLS context");
    ERR_clear_error();
    tls->handle = SSL_CTX_new(TLS_server_method());
    /* Bước 2: Nạp chuỗi chứng chỉ và khóa PEM rồi kiểm tra chúng khớp nhau. Nếu bước nào lỗi, dọn
     * ngữ cảnh chưa hoàn chỉnh.
     */
    if (tls->handle == NULL ||
        SSL_CTX_set_min_proto_version(tls->handle, TLS1_2_VERSION) != 1 ||
        SSL_CTX_use_certificate_chain_file(tls->handle, config->certificate_path.data) != 1 ||
        SSL_CTX_use_PrivateKey_file(tls->handle, config->private_key_path.data, SSL_FILETYPE_PEM) != 1 ||
        SSL_CTX_check_private_key(tls->handle) != 1) {
        tls_context_destroy(&tls);
        ERR_clear_error();
        return net_error(error, APP_INTERNAL_ERROR, "Cannot load server TLS certificate or matching private key");
    }
    /* Bước 3: Cho phép SSL_write báo đã gửi một phần. Tầng connection giữ vị trí để lượt sau gửi
     * tiếp.
     */
    SSL_CTX_set_mode(tls->handle, SSL_MODE_ENABLE_PARTIAL_WRITE);
    SSL_CTX_set_options(tls->handle, SSL_OP_NO_RENEGOTIATION);
    *out = tls;
    return net_error(error, APP_OK, NULL);
}

/**
 * @brief Giải phóng SSL_CTX và vùng nhớ bao ngoài, sau đó đặt con trỏ bên gọi về NULL.
 * @par Luồng gọi
 * tls_context_create() → tls_context_destroy().
 *
 * @par Các bước xử lý
 * Bước 1: Giải phóng vùng nhớ đang sở hữu (free).
 *
 * @param[in,out] value Cấu hình TLS dùng khi tạo kết nối do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 */
void tls_context_destroy(TlsContext **value)
{
    if (value == NULL || *value == NULL) return;
    SSL_CTX_free((*value)->handle);
    free(*value);
    *value = NULL;
}

/**
 * @brief Đổi giá trị trả về của OpenSSL sang trạng thái mà vòng select dùng.
 * @param[in,out] ssl Giá trị <code>ssl</code> của bên gọi, được cập nhật trong lượt này.
 * @param[in] result Giá trị kết quả do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return IO_OK khi kết quả dương; IO_WANT_READ hoặc IO_WANT_WRITE khi phải đợi; IO_CLOSED
 *   khi đầu kia đóng; IO_ERROR với lỗi còn lại.
 */
static IoStatus transport_status(SSL *ssl, int result, AppError *error)
{
    if (result > 0) return IO_OK;
    /* Phân biệt hướng cần chờ với đóng kết nối. WANT_READ và WANT_WRITE làm server cập nhật tập
     * chờ select, không phải mã để đóng socket.
     */
    switch (SSL_get_error(ssl, result)) {
    case SSL_ERROR_WANT_READ: return IO_WANT_READ;
    case SSL_ERROR_WANT_WRITE: return IO_WANT_WRITE;
    case SSL_ERROR_ZERO_RETURN: return IO_CLOSED;
    case SSL_ERROR_SYSCALL:
        if (result == 0 && errno == 0) return IO_CLOSED;
        break;
    default: break;
    }
    net_error(error, APP_INTERNAL_ERROR, "TLS transport failed");
    return IO_ERROR;
}

/**
 * @brief Thử tiến thêm một bước bắt tay TLS trên socket không chặn.
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return IO_OK khi xong; IO_WANT_READ hoặc IO_WANT_WRITE để vòng select chờ tiếp; IO_CLOSED
 *   hoặc IO_ERROR khi phải kết thúc.
 */
IoStatus tls_handshake_step(NetConnection *connection, AppError *error)
{
    ERR_clear_error();
    errno = 0;
    /* SSL_accept đi tiếp quá trình bắt tay trên socket mà accept() đã nhận. Nếu cần chờ, vòng
     * mạng lưu hướng I/O trước khi gọi lại.
     */
    const int result = SSL_accept(connection->ssl);
    return transport_status(connection->ssl, result, error);
}

/**
 * @brief Đọc một đợt byte đã giải mã vào mảng của client.
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in,out] buffer Mảng do kết nối cấp để nhận các byte đã giải mã trong lượt đọc này.
 * @param[in] capacity Sức chứa của buffer. SSL_read nhận int nên mỗi lượt dùng tối đa INT_MAX
 *   byte.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return IoResult gồm trạng thái I/O và số byte thật sự đọc được; count bằng 0 khi OpenSSL
 *   không trả số dương.
 */
IoResult tls_read(NetConnection *connection, unsigned char *buffer, size_t capacity, AppError *error)
{
    ERR_clear_error();
    errno = 0;
    /* capacity là sức chứa của buffer. SSL_read dùng int cho đối số độ dài, nên giới hạn mỗi lượt
     * ở INT_MAX; số dương trả về mới là byte đọc thật.
     */
    const int result = SSL_read(connection->ssl, buffer, (int)(capacity > INT_MAX ? INT_MAX : capacity));
    return (IoResult){ transport_status(connection->ssl, result, error), result > 0 ? (size_t)result : 0 };
}

/**
 * @brief Gửi các byte còn lại của frame qua TLS trong một lượt.
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] bytes Địa chỉ byte chưa gửi đầu tiên của frame mà hàng đợi đang giữ.
 * @param[in] length Số byte còn phải gửi từ bytes, đã bỏ qua phần được gửi ở trước.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return IoResult gồm trạng thái I/O và số byte thật sự gửi; count bằng 0 nếu chưa gửi được.
 */
IoResult tls_write(NetConnection *connection, const unsigned char *bytes, size_t length, AppError *error)
{
    ERR_clear_error();
    errno = 0;
    /* bytes trỏ đến byte đầu còn nợ. length là số byte còn lại. Nếu OpenSSL ghi được ít hơn,
     * caller giữ offset và gửi tiếp sau.
     */
    const int result = SSL_write(connection->ssl, bytes, (int)(length > INT_MAX ? INT_MAX : length));
    return (IoResult){ transport_status(connection->ssl, result, error), result > 0 ? (size_t)result : 0 };
}
