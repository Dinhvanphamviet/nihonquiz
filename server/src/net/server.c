/**
 * @file server.c
 * @author Nguyễn Minh Quân
 * @brief Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 */

#define _POSIX_C_SOURCE 200809L

#include "net_internal.h"
#include "question_bank.h"
#include "clock.h"
#include "exam.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

/**
 * @brief Ghi mã lỗi mạng, kèm thông báo tĩnh nếu có.
 * @par Luồng gọi
 * connection_queue_frame() / connection_on_readable() / connection_on_writable() → net_error().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper app_error_set().
 *
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[in] message Nội dung thông báo do tầng gọi chuẩn bị; hàm dùng khi ghi lỗi hoặc nhật
 *   ký.
 * @return Trả lại chính code để nhánh gọi có thể truyền lỗi tiếp.
 */
AppErrorCode net_error(AppError *error, AppErrorCode code, const char *message)
{
    app_error_set(error, code);
    if (error != NULL && message != NULL) error->message = message;
    return code;
}

/**
 * @brief Đặt descriptor socket ở chế độ không chặn và đóng khi exec.
 * @par Luồng gọi
 * net_server_listen() / net_accept_clients() → configure_fd().
 *
 * @par Các bước xử lý
 * Bước 1: Đọc cờ hiện tại bằng fcntl với F_GETFL.
 * Bước 2: Kiểm descriptor thuộc phạm vi FD_SETSIZE và bật O_NONBLOCK.
 * Bước 3: Bật FD_CLOEXEC rồi trả kết quả của chuỗi kiểm tra.
 *
 * @param[in] fd Descriptor socket hoặc tệp đang mở do hệ điều hành cấp.
 * @return true khi descriptor vừa tập select, đọc được cờ và đặt được cả hai loại cờ; false
 *   nếu một điều kiện không đạt.
 */
static bool configure_fd(int fd)
{
    /* Đọc cờ trạng thái hiện tại. Nếu fcntl trả -1, hàm dừng ở điều kiện kiểm tra
     * và không cố đặt cờ trên descriptor bị lỗi. */
    const int flags = fcntl(fd, F_GETFL);
    return fd < FD_SETSIZE && flags >= 0 &&
           /* Giữ cờ đã có và bật thêm O_NONBLOCK. Khi socket chưa sẵn sàng, thao tác
            * I/O có thể báo cần thử lại để vòng lặp quay về phục vụ các client khác. */
           fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0 &&
           /* FD_CLOEXEC yêu cầu hệ điều hành tự đóng socket nếu tiến trình chạy exec. */
           fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
}

/**
 * @brief Mở socket TCP lắng nghe và tạo bảng quản lý các client TLS.
 * @par Luồng gọi
 * app_init() → net_server_listen().
 *
 * @param[in] config Cấu hình cổng, đường dẫn DB, TLS, media và số client do bên gọi cung cấp.
 * @param[in] services Các dịch vụ đã được app khởi tạo. Listener giữ địa chỉ để xử lý
 *   request, app vẫn quản lý thời gian sống.
 * @param[in] tls Ngữ cảnh TLS do app tạo. Listener giữ địa chỉ để khởi tạo TLS cho các socket
 *   được accept.
 * @param[out] out Nhận con trỏ server mới khi thành công; bên gọi dùng net_server_destroy để
 *   dọn.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi out nhận listener. APP_INVALID_PAYLOAD khi cấu hình hoặc địa chỉ sai,
 *   APP_INTERNAL_ERROR khi không mở được cổng hoặc không cấp phát được bảng.
 */
AppErrorCode net_server_listen(const ServerConfig *config, ServiceContext *services,
                               TlsContext *tls, NetServer **out, AppError *error)
{
    if (tls == NULL || config->max_clients == 0 || config->max_clients > NQ_MAX_CLIENTS)
        return net_error(error, APP_INVALID_PAYLOAD, "Invalid listener configuration");
    /* Bước 1: Đổi cổng sang chuỗi để getaddrinfo phân giải. Mảng 6 byte chứa được 5 chữ số và dấu
     * kết thúc.
     */
    char port[6];
    snprintf(port, sizeof port, "%u", (unsigned)config->port);
    const struct addrinfo hints = { .ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM };
    struct addrinfo *addresses = NULL;
    if (getaddrinfo(config->host.data, port, &hints, &addresses) != 0)
        return net_error(error, APP_INVALID_PAYLOAD, "Cannot resolve server listen address");

    /* Bước 2: Thử từng địa chỉ getaddrinfo trả về. Socket của địa chỉ thử thất bại được đóng
     * trước khi chuyển sang địa chỉ sau.
     */
    int listener = -1;
    for (const struct addrinfo *addr = addresses; addr != NULL; addr = addr->ai_next) {
        /* socket dùng họ địa chỉ, kiểu luồng TCP và giao thức của chính ứng viên hiện tại. */
        int fd = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
        if (fd < 0) continue;
        /* Giá trị 1 bật SO_REUSEADDR. bind dùng đúng địa chỉ và số byte ai_addrlen. Giới hạn
         * listen là độ dài hàng chờ yêu cầu kết nối.
         */
        const int reuse = 1;
        if (configure_fd(fd) &&
            setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse) == 0 &&
            bind(fd, addr->ai_addr, addr->ai_addrlen) == 0 &&
            listen(fd, (int)config->max_clients) == 0) {
            listener = fd;
            break;
        }
        close(fd);
    }
    freeaddrinfo(addresses);
    if (listener < 0) return net_error(error, APP_INTERNAL_ERROR, "Cannot bind server listen socket");

    /* Bước 3: Tạo bảng trạng thái rỗng cho server. Nếu hết bộ nhớ thì đóng listener vì chưa thể
     * giao nó cho app.
     */
    NetServer *server = calloc(1, sizeof *server);
    if (server == NULL) {
        close(listener);
        return net_error(error, APP_INTERNAL_ERROR, "Cannot allocate server listener");
    }
    server->listener = listener;
    server->capacity = config->max_clients;
    server->services = services;
    server->tls = tls;
    *out = server;
    return net_error(error, APP_OK, NULL);
}

/**
 * @brief Đóng socket lắng nghe, dọn từng client rồi trả con trỏ server về NULL.
 * @par Luồng gọi
 * run_network() / app_shutdown() → net_server_destroy().
 *
 * @par Các bước xử lý
 * Bước 1: Đóng descriptor đang sở hữu (close).
 * Bước 2: Giải phóng vùng nhớ đang sở hữu (free).
 *
 * @param[in,out] value Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 */
void net_server_destroy(NetServer **value)
{
    if (value == NULL || *value == NULL) return;
    NetServer *server = *value;
    close(server->listener);
    for (size_t i = 0; i < server->capacity; ++i) {
        if (server->clients[i] != NULL)
            connection_close(server, server->clients[i]->request.connection, DISCONNECT_SHUTDOWN);
    }
    free(server);
    *value = NULL;
}

/**
 * @brief Nhận một lượt các client chờ kết nối và tạo trạng thái TLS cho từng client.
 * @par Luồng gọi
 * net_server_run_once() → net_accept_clients().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hết lượt hoặc không còn client chờ. APP_INTERNAL_ERROR khi accept gặp
 *   lỗi không xử lý được hoặc không khởi tạo được kết nối.
 */
AppErrorCode net_accept_clients(NetServer *server, AppError *error)
{
    /* Giới hạn số lần accept trong một lượt để các kết nối đang mở vẫn được phục vụ. */
    for (size_t attempt = 0; attempt < NQ_MAX_CLIENTS; ++attempt) {
        /* Bước 1: accept trả descriptor mới cho một client. Hai đối số NULL vì vòng lặp không lưu
         * IP và cổng của client tại đây.
         */
        const int fd = accept(server->listener, NULL, NULL);
        if (fd < 0) {
            /* EAGAIN hoặc EWOULDBLOCK nghĩa là lượt này không còn khách chờ. EINTR hoặc
             * ECONNABORTED cho phép vòng for thử lại; lỗi khác truyền lên vòng server.
             */
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR || errno == ECONNABORTED) continue;
            return net_error(error, APP_INTERNAL_ERROR, "Cannot accept a new TCP connection");
        }
        /* Bước 2: Tìm ô trống để phiên mới có bộ nhớ đọc và hàng đợi riêng. Nếu không thể nhận
         * phiên, đóng descriptor mới rồi thử khách sau.
         */
        size_t slot = 0;
        while (slot < server->capacity && server->clients[slot] != NULL) ++slot;
        if (slot == server->capacity || server->next_id >= NQ_MAX_SAFE_INTEGER || !configure_fd(fd)) {
            close(fd);
            continue;
        }
        /* Bước 3: Gắn TLS và tạo decoder. Chỉ đưa client vào bảng khi cả socket và bộ tách frame
         * đều sẵn sàng.
         */
        NetConnection *connection = calloc(1, sizeof *connection);
        if (connection == NULL) {
            close(fd);
            return net_error(error, APP_INTERNAL_ERROR, "Cannot allocate connection");
        }
        connection->fd = fd;
        connection->server = server;
        connection->last_request_ms = clock_monotonic_ms();
        connection->frame_started_ms = -1;
        connection->handshake_wait = IO_WANT_READ;
        connection->close_reason = DISCONNECT_IO_ERROR;
        connection->ssl = SSL_new(server->tls->handle);
        if (connection->last_request_ms < 0 || connection->ssl == NULL ||
            SSL_set_fd(connection->ssl, fd) != 1 || frame_decoder_create(&connection->decoder) != APP_OK) {
            connection_destroy(connection);
            return net_error(error, APP_INTERNAL_ERROR, "Cannot initialize connection");
        }
        ++server->next_id;
        connection->request.connection = (ConnectionKey){ server->next_id, server->next_id };
        server->clients[slot] = connection;
    }
    return net_error(error, APP_OK, NULL);
}

/**
 * @brief Quyết định có đưa socket này vào tập đọc của select hay không.
 * @par Luồng gọi
 * net_server_run_once() → socket_waits_for_read().
 *
 * @par Các bước xử lý
 * Bước 1: Xét trạng thái bắt tay TLS và các thao tác SSL đang chờ đọc.
 * Bước 2: Trả true khi fd cần nằm trong tập đọc của select.
 *
 * @param[in] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do bên
 *   gọi cung cấp.
 * @return true khi thao tác TLS hiện tại cần chờ đọc; false khi hướng chờ là ghi hoặc kết nối
 *   đã ngừng nhận.
 */
static bool socket_waits_for_read(const NetConnection *connection)
{
    if (!connection->secure) return connection->handshake_wait == IO_WANT_READ;
    if (connection->write_wait != IO_OK) return connection->write_wait == IO_WANT_READ;
    return !connection->close_after_write && connection->read_wait != IO_WANT_WRITE;
}

/**
 * @brief Quyết định có đưa socket này vào tập ghi của select hay không.
 * @par Luồng gọi
 * net_server_run_once() → socket_waits_for_write().
 *
 * @par Các bước xử lý
 * Bước 1: Xét trạng thái bắt tay TLS, thao tác SSL và hàng gửi.
 * Bước 2: Trả true khi fd cần nằm trong tập ghi của select.
 *
 * @param[in] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do bên
 *   gọi cung cấp.
 * @return true nếu bắt tay hoặc thao tác TLS chờ ghi, hoặc có phản hồi sẵn để gửi; false nếu
 *   chưa có việc tương ứng.
 */
static bool socket_waits_for_write(const NetConnection *connection)
{
    if (!connection->secure) return connection->handshake_wait == IO_WANT_WRITE;
    if (connection->write_wait != IO_OK) return connection->write_wait == IO_WANT_WRITE;
    return (!connection->close_after_write && connection->read_wait == IO_WANT_WRITE) || connection->head != NULL;
}

/**
 * @brief Kiểm tra OpenSSL còn byte đã giải mã có thể đọc ngay không.
 * @par Luồng gọi
 * service_connection() / net_server_run_once() → decrypted_pending().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra kết nối đã secure, đang mở và không bị thao tác SSL khác chặn đọc.
 * Bước 2: Gọi SSL_pending để biết còn byte đã giải mã có thể xử lý ngay.
 *
 * @param[in] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do bên
 *   gọi cung cấp.
 * @return true nếu SSL_pending báo còn byte và trạng thái kết nối cho phép đọc; false ở các
 *   trường hợp còn lại.
 */
static bool decrypted_pending(const NetConnection *connection)
{
    return connection->secure && !connection->close_after_write &&
           connection->read_wait != IO_WANT_WRITE && connection->write_wait == IO_OK &&
           SSL_pending(connection->ssl) > 0;
}

/**
 * @brief Dùng cờ sẵn sàng để tiếp tục bắt tay hoặc phục vụ đọc và ghi cho một client.
 * @par Luồng gọi
 * net_server_run_once() → service_connection().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] readable true nếu select báo descriptor sẵn sàng đọc.
 * @param[in] writable true nếu select báo descriptor sẵn sàng ghi.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 */
static void service_connection(NetServer *server, NetConnection *connection, bool readable, bool writable,
                               int64_t now)
{
    /* Giữ khóa trước lúc gọi hàm đọc vì hàm đọc có thể đóng và giải phóng kết nối. */
    const ConnectionKey key = connection->request.connection;
    /* Bước 1: Khi TLS chưa xong, chỉ tiến thêm bước bắt tay và ghi lại hướng I/O mà OpenSSL yêu
     * cầu.
     */
    if (!connection->secure) {
        if (!readable && !writable) return;
        const IoStatus status = tls_handshake_step(connection, NULL);
        connection->handshake_wait = status;
        if (status == IO_OK) {
            connection->secure = true;
            connection->last_request_ms = now;
        } else if (status == IO_CLOSED || status == IO_ERROR) {
            connection_close(server, key, status == IO_CLOSED ? DISCONNECT_EOF : DISCONNECT_IO_ERROR);
        }
        return;
    }
    /* Bước 2: Tiếp tục thao tác TLS đang dở theo hướng đọc hoặc ghi đã lưu. Một lần ghi TLS có
     * thể cần chờ socket đọc được.
     */
    if (connection->write_wait != IO_OK) {
        if ((connection->write_wait == IO_WANT_READ && readable) ||
            (connection->write_wait == IO_WANT_WRITE && writable))
            connection_on_writable(server, key, NULL);
        return;
    }
    if (connection->read_wait == IO_WANT_WRITE && !connection->close_after_write) {
        if (writable) connection_on_readable(server, key, NULL);
        return;
    }
    if (!connection->close_after_write && (readable || decrypted_pending(connection)))
        connection_on_readable(server, key, NULL);
    /* Bước 3: Tra lại khóa sau khi đọc. Chỉ ghi nếu client còn tồn tại và còn phản hồi trong hàng
     * đợi.
     */
    connection = connection_find(server, key);
    if (connection != NULL && writable && connection->head != NULL && connection->read_wait != IO_WANT_WRITE)
        connection_on_writable(server, key, NULL);
}

/**
 * @brief Theo mốc đơn điệu, định kỳ dọn phiên, upload và bài thi đã tới hạn.
 * @par Luồng gọi
 * respond() / net_server_run_once() → net_run_timers() → service_exam_timer_tick().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] monotonic_ms Mốc thời gian đơn điệu theo mili giây, dùng để tính hạn chờ.
 */
void net_run_timers(NetServer *server, int64_t monotonic_ms)
{
    if (monotonic_ms < 0 || monotonic_ms < server->next_tick_ms) return;
    /* Bước 1: Ghi hạn quét lần sau theo đồng hồ đơn điệu. Khi xử lý phiên và bài thi, lấy giờ
     * Unix để so với thời điểm trong DB.
     */
    server->next_tick_ms = monotonic_ms + 1000;

    const int64_t now = clock_unix_seconds();
    if (now >= 0) bank_upload_expire(server->services->bank_uploads, now);
    EventBatch events = {0};
    /* Bước 2: Quét phiên hết hạn rồi chuyển sự kiện cho tầng mạng. Dọn lô sự kiện trước khi dùng
     * lại cho bài thi.
     */
    AppErrorCode code = now < 0 ? APP_INTERNAL_ERROR : session_sweep_expired(server->services, now, &events, NULL);
    if (code == APP_OK && events.count) code = event_bus_publish(server, &events, now, NULL);
    event_batch_free(&events);
    if (code != APP_OK)
        logger_write(server->services->logger, LOG_WARN, LOG_APPLICATION, NULL,
                     (StringView){ "session_sweep_failed", sizeof "session_sweep_failed" - 1 });

    /* Bước 3: Tự chốt bài quá hạn và gửi sự kiện đã commit. Nếu việc quét lỗi, ghi WARN để các
     * socket vẫn được phục vụ.
     */
    code = now < 0 ? APP_INTERNAL_ERROR : service_exam_timer_tick(server->services, now, &events, NULL);
    if (code == APP_OK && events.count) code = event_bus_publish(server, &events, now, NULL);
    event_batch_free(&events);
    if (code != APP_OK)
        logger_write(server->services->logger, LOG_WARN, LOG_APPLICATION, NULL,
                     (StringView){ "exam_timer_failed", sizeof "exam_timer_failed" - 1 });
}

/**
 * @brief Lập tập descriptor, chờ select rồi xử lý một lượt I/O và timer.
 * @par Luồng gọi
 * run_network() → net_server_run_once() → service_connection().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] timeout_ms Thời gian chờ ban đầu tính bằng mili giây. Giá trị âm hoặc vượt
 *   INT_MAX được đổi về INT_MAX trước khi rút ngắn theo timer và hạn của từng kết nối.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi lượt kết thúc bình thường hoặc select bị EINTR. APP_INTERNAL_ERROR khi
 *   đọc đồng hồ hay select lỗi; nếu nhận khách mới, truyền thêm kết quả của
 *   net_accept_clients.
 */
AppErrorCode net_server_run_once(NetServer *server, int64_t timeout_ms, AppError *error)
{
    /* Bước 1: Đọc đồng hồ đơn điệu để dọn kết nối đã hết hạn và giới hạn thời gian chờ trước lần
     * quét timer tiếp theo.
     */
    int64_t now = clock_monotonic_ms();
    if (now < 0) return net_error(error, APP_INTERNAL_ERROR, "Cannot read the monotonic clock");
    connection_check_timeouts(server, now);
    if (timeout_ms < 0 || timeout_ms > INT_MAX) timeout_ms = INT_MAX;
    const int64_t until_sweep = server->next_tick_ms - now;
    if (until_sweep < timeout_ms) timeout_ms = until_sweep > 0 ? until_sweep : 0;

    /* Bước 2: Tạo tập đọc và ghi theo việc mỗi client đang chờ. Socket nghe nằm trong tập đọc để
     * báo có yêu cầu kết nối mới.
     */
    fd_set reads, writes;
    FD_ZERO(&reads);
    FD_ZERO(&writes);
    FD_SET(server->listener, &reads);
    int maximum = server->listener;
    for (size_t i = 0; i < server->capacity; ++i) {
        const NetConnection *connection = server->clients[i];
        if (connection == NULL) continue;
        if (socket_waits_for_read(connection)) FD_SET(connection->fd, &reads);
        if (socket_waits_for_write(connection)) FD_SET(connection->fd, &writes);
        if (connection->fd > maximum) maximum = connection->fd;
        const int64_t remaining = connection_deadline(connection) - now;
        if (decrypted_pending(connection) || (connection->pending_head && !connection->close_after_write)) timeout_ms = 0;
        else if (remaining < timeout_ms) timeout_ms = remaining;
    }
    /* Bước 3: Đổi mili giây sang giây và micro giây. select nhận maximum + 1 vì nó xét descriptor
     * từ 0 đến maximum. NULL là tập ngoại lệ không dùng. Sau lời gọi, reads và writes chỉ còn các
     * socket đã sẵn sàng.
     */
    struct timeval wait = { .tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000 };
    if (select(maximum + 1, &reads, &writes, NULL, &wait) < 0) {
        if (errno == EINTR) return net_error(error, APP_OK, NULL);
        return net_error(error, APP_INTERNAL_ERROR, "Cannot wait on TCP connections");
    }

    /* Bước 4: Cập nhật đồng hồ sau lúc ngủ trong select. Một client có thể đã hết hạn trong lúc
     * chờ, nên dọn trước khi dùng lại bảng.
     */
    now = clock_monotonic_ms();
    if (now < 0) return net_error(error, APP_INTERNAL_ERROR, "Cannot read the monotonic clock");
    connection_check_timeouts(server, now);
    /* Gửi trước các phản hồi và sự kiện đã xếp hàng. Client đang chờ thử lại thao tác TLS
     * sẽ đi qua service_connection để giữ đúng hướng chờ và vùng dữ liệu đang dùng. */
    for (size_t i = 0; i < server->capacity; ++i) {
        NetConnection *connection = server->clients[i];
        if (connection && connection->secure && connection->head &&
            connection->write_wait == IO_OK && connection->read_wait != IO_WANT_WRITE &&
            FD_ISSET(connection->fd, &writes))
            connection_on_writable(server, connection->request.connection, NULL);
    }
    /* Bước 5: Xoay vị trí bắt đầu qua các ô. Khi hết ngân sách của lượt, giữ next_client để vòng
     * sau tiếp tục từ ô kế.
     */
    const int64_t slice_started = clock_monotonic_ms();
    for (size_t visited = 0; visited < server->capacity; ++visited) {
        const size_t i = server->next_client;
        server->next_client = (i + 1) % server->capacity;
        NetConnection *connection = server->clients[i];
        if (connection != NULL)
            service_connection(server, connection, FD_ISSET(connection->fd, &reads),
                               FD_ISSET(connection->fd, &writes), now);
        /* Chỉ nhường lượt sau khi xử lý xong một client. Vòng lặp không ngắt giữa giao
         * dịch SQLite hay thao tác đang chạy dở. */
        if (clock_monotonic_ms() - slice_started >= NET_IO_SLICE_MS) break;
    }
    /* Bước 6: Xử lý một yêu cầu đang đợi, kiểm timer, rồi nhận kết nối mới nếu socket nghe sẵn
     * sàng.
     */
    connection_dispatch_pending(server);
    net_run_timers(server, clock_monotonic_ms());
    if (FD_ISSET(server->listener, &reads)) return net_accept_clients(server, error);
    return net_error(error, APP_OK, NULL);
}
