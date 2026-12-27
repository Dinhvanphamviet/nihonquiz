/**
 * @file connection.c
 * @author Nguyễn Minh Quân
 * @brief Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 */

#include "net_internal.h"

#include "auth.h"
#include "clock.h"
#include "permissions.h"
#include "router.h"

#include <sodium.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/**
 * @brief Tìm kết nối bằng cả ID và thế hệ để không dùng nhầm phiên ở ô đã tái sử dụng.
 * @par Luồng gọi
 * connection_on_readable() / connection_on_writable() / connection_close() → connection_find().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra slot và generation của ConnectionKey.
 * Bước 2: Trả con trỏ mượn tới kết nối phù hợp hoặc NULL.
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @return Con trỏ mượn đến kết nối còn sống hoặc NULL khi khóa không còn khớp.
 */
NetConnection *connection_find(NetServer *server, ConnectionKey key)
{
    for (size_t i = 0; i < server->capacity; ++i) {
        NetConnection *connection = server->clients[i];
        if (connection != NULL && connection->request.connection.id == key.id &&
            connection->request.connection.generation == key.generation) return connection;
    }
    return NULL;
}

/**
 * @brief Giải phóng hàng đợi, decoder, trạng thái TLS và socket của một kết nối.
 * @par Luồng gọi
 * connection_close() / net_accept_clients() → connection_destroy().
 *
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 */
void connection_destroy(NetConnection *connection)
{
    if (connection == NULL) return;
    /* Bước 1: Dọn khung chờ gửi và payload chờ xử lý. Payload chờ được xóa nội dung trước khi
     * giải phóng.
     */
    while (connection->head != NULL) {
        OutboundFrame *frame = connection->head;
        connection->head = frame->next;
        free(frame);
    }
    while (connection->pending_head != NULL) {
        OutboundFrame *pending = connection->pending_head;
        connection->pending_head = pending->next;
        sodium_memzero(pending->bytes, pending->length);
        free(pending);
    }
    /* Bước 2: Dọn dữ liệu nhận dở, đối tượng TLS rồi đóng descriptor. Cuối cùng mới giải phóng
     * trạng thái kết nối.
     */
    frame_decoder_destroy(&connection->decoder);
    SSL_free(connection->ssl);
    close(connection->fd);
    free(connection);
}

/**
 * @brief Gỡ kết nối khỏi bảng và phiên đăng nhập rồi ghi lý do trước khi đóng tài nguyên.
 * @par Luồng gọi
 * connection_dispatch_pending() / connection_on_readable() / connection_on_writable() → connection_close().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[in] reason Giá trị lý do do bên gọi truyền vào.
 */
void connection_close(NetServer *server, ConnectionKey key, DisconnectReason reason)
{
    static const char *const reasons[] = {
        "connection_eof", "connection_io_error", "connection_protocol_error",
        "connection_timeout", "connection_queue_full", "connection_session_ended",
        "connection_shutdown"
    };
    NetConnection *connection = connection_find(server, key);
    if (connection == NULL) return;

    /* Bước 1: Gỡ phiên khỏi socket và xóa đúng ô trong bảng. Các kết nối còn lại vẫn hoạt động. */
    session_detach_connection(server->services->sessions, key);
    for (size_t i = 0; i < server->capacity; ++i) {
        if (server->clients[i] == connection) {
            server->clients[i] = NULL;
            break;
        }
    }
    if (connection->secure && (reason == DISCONNECT_EOF || reason == DISCONNECT_SHUTDOWN ||
        (connection->close_after_write && connection->head == NULL))) {
        /* Thử báo đóng cho đầu bên kia rồi dọn kết nối mà không chờ báo đóng đáp lại. */
        SSL_shutdown(connection->ssl);
    }
    /* Bước 2: Ghi lý do đóng trước khi giải phóng descriptor và bộ nhớ của client. */
    const char *message = reasons[reason];
    LogContext log = { .connection = key };
    logger_write(server->services->logger, LOG_INFO, LOG_CONNECTION, &log,
                 (StringView){ message, strlen(message) });
    connection_destroy(connection);
}

/**
 * @brief Sao chép frame hoàn chỉnh vào cuối hàng đợi gửi của client.
 * @par Luồng gọi
 * respond() / event_bus_publish() → connection_queue_frame().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[in] frame Frame đã mã hóa do bên gọi giữ. Hàm chép đúng frame->length byte, kể cả
 *   header.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi đã xếp hàng. APP_INVALID_STATE khi mất kết nối, APP_INVALID_PAYLOAD khi
 *   frame rỗng, APP_PAYLOAD_TOO_LARGE khi đầy hàng, APP_INTERNAL_ERROR khi thiếu bộ nhớ.
 */
AppErrorCode connection_queue_frame(NetServer *server, ConnectionKey key, const OwnedBytes *frame, AppError *error)
{
    NetConnection *connection = connection_find(server, key);
    if (connection == NULL)
        return net_error(error, APP_INVALID_STATE, "Connection is closed");
    if (frame == NULL || frame->data == NULL || frame->length == 0)
        return net_error(error, APP_INVALID_PAYLOAD, "Outgoing frame is empty");
    /* Bước 1: So kích thước frame với dung lượng còn trống của hàng gửi riêng client. Nếu quá
     * giới hạn, lưu lý do để nơi gọi dọn kết nối.
     */
    if (frame->length > NET_QUEUE_LIMIT - connection->queued_bytes) {
        connection->close_reason = DISCONNECT_QUEUE_FULL;
        return net_error(error, APP_PAYLOAD_TOO_LARGE, "Connection output queue is full");
    }
    /* Bước 2: Cấp phát nút kèm vùng byte và chép toàn bộ frame. Từ đây hàng gửi có bản sao riêng
     * nên nơi gọi có thể dọn frame gốc.
     */
    OutboundFrame *entry = malloc(sizeof *entry + frame->length);
    if (entry == NULL) return net_error(error, APP_INTERNAL_ERROR, "Cannot allocate outgoing frame");
    *entry = (OutboundFrame){ .length = frame->length };
    memcpy(entry->bytes, frame->data, frame->length);
    /* Bước 3: Nối vào cuối FIFO. Nếu hàng đang rỗng thì cùng một nút trở thành head và tail. */
    if (connection->tail != NULL) connection->tail->next = entry;
    else connection->head = entry;
    connection->tail = entry;
    connection->queued_bytes += frame->length;
    return net_error(error, APP_OK, NULL);
}

/**
 * @brief Ghi mã yêu cầu vào bảng vòng các ID gần đây để phát hiện yêu cầu lặp.
 * @par Luồng gọi
 * respond() → remember_request().
 *
 * @par Các bước xử lý
 * Bước 1: Duyệt bảng vòng recent_ids và từ chối ID đang còn được nhớ.
 * Bước 2: Chép ID mới vào ô recent_next.
 * Bước 3: Tăng con trỏ vòng để lần sau thay ô cũ nhất.
 *
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return true khi ID mới đã được ghi; false khi ID còn nằm trong bảng.
 */
static bool remember_request(NetConnection *connection, const char *id)
{
    for (size_t i = 0; i < NET_RECENT_REQUESTS; ++i) {
        if (strcmp(connection->recent_ids[i], id) == 0) return false;
    }
    memcpy(connection->recent_ids[connection->recent_next], id, strlen(id) + 1);
    connection->recent_next = (connection->recent_next + 1) % NET_RECENT_REQUESTS;
    return true;
}

/* Binding chỉ cập nhật snapshot; quyền được đọc lại từ DB trước khi dùng. */
/**
 * @brief Chép trạng thái phiên đang gắn vào ảnh chụp kết nối dùng khi chuyển yêu cầu.
 * @par Luồng gọi
 * respond() / connection_check_session() → sync_binding().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper session_binding_lookup().
 *
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode sync_binding(NetConnection *connection, AppError *error)
{
    RequestContext *request = &connection->request;
    bool found = false;
    SessionRecord binding = {0};
    AppErrorCode code = session_binding_lookup(connection->server->services->sessions,
                                                request->connection, &found, &binding, error);
    if (code != APP_OK) return code;
    request->has_session = found;
    request->session_id = found ? binding.id : 0;
    request->user_id = found ? binding.user_id : 0;
    return APP_OK;
}

/**
 * @brief Đánh dấu ngừng đọc và chờ gửi phản hồi cuối, kèm hạn đóng kết nối.
 * @par Luồng gọi
 * respond() / event_bus_publish() → connection_close_after_reply().
 *
 * @par Các bước xử lý
 * Bước 1: Hoàn tất cập nhật các trường trạng thái trong hàm.
 *
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] reason Giá trị lý do do bên gọi truyền vào.
 * @param[in] ms Giá trị <code>ms</code> do bên gọi truyền vào.
 */
void connection_close_after_reply(NetConnection *connection, DisconnectReason reason, int64_t ms)
{
    /* Ngừng nhận request mới nhưng giữ hàng gửi. Nếu client không đọc hết trước hạn, vòng kiểm
     * timeout sẽ đóng socket.
     */
    connection->close_after_write = true;
    connection->close_reason = reason;
    connection->close_deadline_ms = ms < 0 ? 0 : ms + NET_FRAME_TIMEOUT_MS;
}

/**
 * @brief Đọc một yêu cầu hoàn chỉnh, kiểm tra phiên, gọi router và xếp phản hồi vào hàng gửi.
 * @par Luồng gọi
 * enqueue_or_respond() / connection_dispatch_pending() → respond().
 *
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @param[in] context Con trỏ NetConnection do bên gọi truyền cho callback, xác định client sở
 *   hữu payload này.
 * @return APP_OK khi đã xếp được phản hồi, kể cả phản hồi báo lỗi nghiệp vụ. Mã khác khi
 *   không thể tiếp tục xử lý hoặc xếp phản hồi.
 */
static AppErrorCode respond(const unsigned char *bytes, size_t length, void *context)
{
    NetConnection *connection = context;
    NetServer *server = connection->server;
    if (connection->close_after_write) return APP_INVALID_STATE;

    /* Bước 1: Parse payload và giữ request_id để ghép phản hồi. ID thiếu hoặc trùng làm kết nối
     * không thể tiếp tục theo giao thức.
     */
    ProtocolRequest request = {0};
    ProtocolResponse response = {0};
    EventBatch events = {0};
    OwnedBytes json = {0}, framed = {0};
    bool close_after = false;
    AppError rejection = {0};
    AppErrorCode outcome = protocol_parse_request(bytes, length, &request, &close_after, &rejection);
    AppErrorCode code = outcome;

    if (request.request_id[0] == '\0' || !remember_request(connection, request.request_id)) {
        code = APP_INVALID_ENVELOPE;
        connection->close_reason = DISCONNECT_PROTOCOL;
        goto done;
    }

    const int64_t now = clock_unix_seconds();
    if (now < 0) {
        code = APP_INTERNAL_ERROR;
        goto done;
    }
    /* Bước 2: Kiểm trạng thái giao thức và phiên trước khi router chuyển đến nghiệp vụ. Giữ lại
     * ID người dùng cũ để ghi log khi logout.
     */
    const bool had_session = connection->request.has_session;
    const int64_t previous_user = had_session ? connection->request.user_id : 0;
    if (outcome == APP_OK || outcome == APP_UNKNOWN_ACTION || outcome == APP_INVALID_PAYLOAD) {
        AppErrorCode prior = router_rejection(&connection->request, &request);
        if (prior == APP_OK && router_requires_session(request.action))
            prior = connection_check_session(connection, now, NULL);
        /* Với payload hợp lệ, handler auth sẽ tự chạy cùng guard trong service. */
        if (prior == APP_OK && outcome == APP_INVALID_PAYLOAD &&
            (request.action == ACTION_REGISTER || request.action == ACTION_LOGIN ||
             request.action == ACTION_RESUME_SESSION))
            prior = auth_require_unauthenticated(server->services, &connection->request, &now, NULL);
        if (prior != APP_OK) {
            outcome = prior;
            app_error_set(&rejection, outcome);
        } else if (outcome == APP_OK) {
            outcome = router_dispatch(server->services, &connection->request, &request, now,
                                      &response, &events, &rejection);
        }
    }
    const bool invalid_binding = had_session && outcome == APP_INVALID_SESSION;
    if (!invalid_binding &&
        (request.action == ACTION_LOGIN || request.action == ACTION_RESUME_SESSION || request.action == ACTION_LOGOUT)) {
        code = sync_binding(connection, NULL);
        if (code != APP_OK) goto done;
    }
    /* Bước 3: Dựng response thành công hoặc lỗi. Encode ra JSON, thêm header độ dài rồi xếp frame
     * vào hàng gửi của đúng client.
     */
    if (outcome != APP_OK)
        code = protocol_build_error(&request, &rejection, now, &response, NULL);
    else code = APP_OK;
    if (code == APP_OK) code = protocol_response_encode(&response, &json, NULL);
    if (code == APP_PAYLOAD_TOO_LARGE) {
        protocol_response_free(&response);
        outcome = APP_PAYLOAD_TOO_LARGE;
        app_error_set(&rejection, outcome);
        code = protocol_build_error(&request, &rejection, now, &response, NULL);
        if (code == APP_OK) code = protocol_response_encode(&response, &json, NULL);
    }
    if (code == APP_OK) code = frame_encode(json.data, json.length, &framed, NULL);
    if (code == APP_OK) code = connection_queue_frame(server, connection->request.connection, &framed, NULL);

    /* Bước 4: Ghi action và kết quả bằng metadata. Sự kiện của giao dịch đã commit vẫn được phát
     * sau khi đã thử xếp response.
     */
    const char *action = protocol_action_string(request.action);
    if (!action) action = "UNKNOWN_ACTION";
    LogContext log = {
        .timestamp = now,
        .connection = connection->request.connection,
        .request_id = { request.request_id, strlen(request.request_id) },
        .action = { action, strlen(action) },
        .user_id = {connection->request.has_session || previous_user > 0,
                    connection->request.has_session ? connection->request.user_id : previous_user}
    };
    logger_request_result(server->services->logger, &log, code == APP_OK ? outcome : code);
    if (outcome == APP_OK && (request.action == ACTION_LOGIN || request.action == ACTION_RESUME_SESSION ||
                             request.action == ACTION_LOGOUT)) {
        const char *message = request.action == ACTION_LOGIN ? "session_login" :
                              (request.action == ACTION_RESUME_SESSION ? "session_resume" : "session_logout");
        logger_write(server->services->logger, LOG_INFO, LOG_SESSION, &log, (StringView){message, strlen(message)});
    }

    if (code == APP_OK && request.action == ACTION_HELLO && outcome == APP_OK)
        connection->request.hello_complete = true;
    if (code == APP_OK && (close_after || invalid_binding))
        connection_close_after_reply(connection, invalid_binding ? DISCONNECT_SESSION : DISCONNECT_PROTOCOL,
                                     connection->received_ms);
    /* Thử xếp response trước; event của giao dịch đã commit vẫn cần phát nếu peer gọi bị lỗi. */
    if (events.count != 0) event_bus_publish(server, &events, now, NULL);
    /* Quét hạn xen giữa các yêu cầu để một loạt thao tác nặng không làm chậm việc chốt bài. */
    const int64_t tick = clock_monotonic_ms();
    if (tick >= 0) net_run_timers(server, tick);

/* Bước 5: Dọn toàn bộ dữ liệu tạm kể cả khi nhánh lỗi đi thẳng tới đây. */
done:
    owned_bytes_free(&framed);
    owned_bytes_free(&json);
    event_batch_free(&events);
    protocol_response_free(&response);
    protocol_request_free(&request);
    return code;
}

/* Tách xử lý nghiệp vụ khỏi lượt đọc toàn bộ socket. Mỗi kết nối có FIFO giới hạn;
   PING đến sau cũng xếp hàng để giữ đúng thứ tự yêu cầu. */
/**
 * @brief Nhận payload từ decoder và xử lý HELLO/PING ngay khi hàng đợi trước đó trống.
 * @par Luồng gọi
 * enqueue_or_respond().
 *
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @param[in] context Con trỏ NetConnection do bên gọi truyền cho callback, xác định client sở
 *   hữu payload này.
 * @return APP_OK khi xử lý hoặc xếp hàng được. APP_INVALID_STATE khi đang đóng,
 *   APP_PAYLOAD_TOO_LARGE khi đầy hàng, APP_INTERNAL_ERROR khi thiếu bộ nhớ, hoặc mã của
 *   respond.
 */
static AppErrorCode enqueue_or_respond(const unsigned char *bytes, size_t length, void *context)
{
    NetConnection *connection = context;
    if (connection->close_after_write) return APP_INVALID_STATE;
    /* Đánh dấu hoàn tất ngay khi nhận đủ frame. Nếu frame kế tiếp còn dở, giữ hạn tính
       từ byte đầu của nó trong lúc xử lý các yêu cầu đã xếp hàng. */
    connection->last_request_ms = connection->received_ms;
    connection->frame_started_ms = -1;
    /* Bước 1: Chỉ xử lý HELLO hoặc PING ngay khi không có request cũ đang chờ. Nếu đã có request,
     * PING cũng phải xếp sau để giữ thứ tự.
     */
    if (!connection->pending_head) {
        ProtocolRequest request = {0};
        bool close_after = false;
        protocol_parse_request(bytes, length, &request, &close_after, NULL);
        const bool immediate = request.action == ACTION_HELLO || request.action == ACTION_PING;
        protocol_request_free(&request);
        if (immediate) return respond(bytes, length, context);
    }
    /* Bước 2: Giới hạn theo số byte payload đang chờ xử lý của client. Đây là hàng nhận, tách với
     * bộ đếm byte chưa gửi.
     */
    if (length > NET_QUEUE_LIMIT - connection->pending_bytes) {
        connection->close_reason = DISCONNECT_QUEUE_FULL;
        return APP_PAYLOAD_TOO_LARGE;
    }
    OutboundFrame *pending = malloc(sizeof *pending + length);
    if (!pending) return APP_INTERNAL_ERROR;
    *pending = (OutboundFrame){.length = length};
    /* Bước 3: Chép payload sang nút riêng vì decoder chỉ cho mượn dữ liệu trong lúc callback đang
     * chạy.
     */
    memcpy(pending->bytes, bytes, length);
    if (connection->pending_tail) connection->pending_tail->next = pending;
    else connection->pending_head = pending;
    connection->pending_tail = pending;
    connection->pending_bytes += length;
    return APP_OK;
}

/* Mỗi lượt xử lý xong một yêu cầu. DB và phiên vẫn chạy trên luồng select;
   vòng lặp không hủy thao tác hoặc chia giao dịch giữa chừng trong handler. */
/**
 * @brief Xoay vòng giữa các client và lấy một yêu cầu đang chờ để xử lý trong lượt này.
 * @par Luồng gọi
 * net_server_run_once() → connection_dispatch_pending().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 */
void connection_dispatch_pending(NetServer *server)
{
    for (size_t visited = 0; visited < server->capacity; ++visited) {
        /* Bước 1: Dịch vị trí bắt đầu sang ô kế, kể cả khi ô hiện tại trống, để các client đông
         * yêu cầu không chiếm mọi lượt.
         */
        const size_t index = server->next_pending;
        server->next_pending = (index + 1) % server->capacity;
        NetConnection *connection = server->clients[index];
        if (!connection || connection->close_after_write || !connection->pending_head) continue;
        const ConnectionKey key = connection->request.connection;
        OutboundFrame *pending = connection->pending_head;
        connection->pending_head = pending->next;
        if (!connection->pending_head) connection->pending_tail = NULL;
        connection->pending_bytes -= pending->length;
        /* Bước 2: Xử lý đúng một request đã lấy khỏi đầu FIFO. Sau đó xóa nội dung vùng nhớ và
         * giải phóng nút.
         */
        AppErrorCode code = respond(pending->bytes, pending->length, connection);
        sodium_memzero(pending->bytes, pending->length);
        free(pending);
        /* Bước 3: Nếu xử lý hỏng và chưa có lịch gửi nốt rồi đóng, dọn chính kết nối này. return
         * ở cuối lượt để vòng select tiếp tục.
         */
        if (code != APP_OK && !connection->close_after_write) {
            DisconnectReason reason = connection->close_reason;
            if (reason == DISCONNECT_IO_ERROR && code != APP_INTERNAL_ERROR) reason = DISCONNECT_PROTOCOL;
            connection_close(server, key, reason);
        }
        return;
    }
}

/**
 * @brief Đọc một đợt byte qua TLS và đưa đúng số byte nhận được cho bộ tách frame.
 * @par Luồng gọi
 * service_connection() → connection_on_readable().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi lượt đọc đã được xử lý, kể cả chờ đọc tiếp hoặc chủ động đóng client.
 *   APP_INVALID_STATE khi khóa không còn, APP_INTERNAL_ERROR khi đọc đồng hồ lỗi.
 */
AppErrorCode connection_on_readable(NetServer *server, ConnectionKey key, AppError *error)
{
    NetConnection *connection = connection_find(server, key);
    if (connection == NULL) return net_error(error, APP_INVALID_STATE, "Connection is closed");
    if (connection->close_after_write) return APP_OK;

    /* Bước 1: Đưa sức chứa cả mảng read_buffer cho TLS. Khi đầu bên kia đóng mà decoder còn frame
     * dở, ghi lý do lỗi giao thức.
     */
    const IoResult result = tls_read(connection, connection->read_buffer, sizeof connection->read_buffer, error);
    connection->read_wait = result.status;
    if (result.status == IO_CLOSED || result.status == IO_ERROR) {
        const bool pending = frame_decoder_has_pending(connection->decoder);
        connection_close(server, key, pending ? DISCONNECT_PROTOCOL :
                         (result.status == IO_CLOSED ? DISCONNECT_EOF : DISCONNECT_IO_ERROR));
        return APP_OK;
    }
    if (result.status != IO_OK) return APP_OK;

    /* Bước 2: Ghi mốc nhận để giữ đúng hạn của frame chưa đủ qua nhiều lượt đọc. */
    connection->received_ms = clock_monotonic_ms();
    if (connection->received_ms < 0) {
        connection_close(server, key, DISCONNECT_IO_ERROR);
        return net_error(error, APP_INTERNAL_ERROR, "Cannot read the monotonic clock");
    }
    /* Bước 3: Chỉ chuyển result.count byte thật sự vừa đọc. Callback chạy khi decoder ghép đủ
     * payload; nó nhận chính connection để biết hàng đợi của ai.
     */
    const AppErrorCode code = frame_decoder_feed(connection->decoder, connection->read_buffer,
                                                  result.count, enqueue_or_respond, connection, error);
    if (code != APP_OK && !connection->close_after_write) {
        DisconnectReason reason = connection->close_reason;
        if (reason == DISCONNECT_IO_ERROR && code != APP_INTERNAL_ERROR) reason = DISCONNECT_PROTOCOL;
        connection_close(server, key, reason);
        return APP_OK;
    }
    /* Bước 4: Ghi thời điểm bắt đầu frame dở lần đầu để các lần đọc sau không kéo dài hạn chờ. */
    if (frame_decoder_has_pending(connection->decoder) && connection->frame_started_ms < 0)
        connection->frame_started_ms = connection->received_ms;
    return APP_OK;
}

/**
 * @brief Gửi tiếp phần frame ở đầu hàng đợi và giữ vị trí nếu mới gửi được một phần.
 * @par Luồng gọi
 * service_connection() / net_server_run_once() → connection_on_writable().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hết việc, phải chờ tiếp hoặc đã xử lý lỗi bằng cách đóng client.
 *   APP_INVALID_STATE nếu không còn kết nối tương ứng.
 * @details Giữ dấu vết của thao tác ghi qua các lượt select; khi TLS yêu cầu thử lại, vùng dữ
 *   liệu và độ dài đang chờ phải còn nguyên.
 */
AppErrorCode connection_on_writable(NetServer *server, ConnectionKey key, AppError *error)
{
    NetConnection *connection = connection_find(server, key);
    if (connection == NULL) return net_error(error, APP_INVALID_STATE, "Connection is closed");
    OutboundFrame *frame = connection->head;
    if (frame == NULL) return APP_OK;

    /* Bước 1: Gửi từ frame->bytes + frame->sent. Độ dài là phần chưa gửi, không phải cả dung
     * lượng frame.
     */
    const IoResult result = tls_write(connection, frame->bytes + frame->sent, frame->length - frame->sent, error);
    connection->write_wait = result.status;
    if (result.status == IO_CLOSED || result.status == IO_ERROR) {
        connection_close(server, key, result.status == IO_CLOSED ? DISCONNECT_EOF : DISCONNECT_IO_ERROR);
        return APP_OK;
    }
    /* TLS chưa ghi được thì quay lại vòng select và giữ nguyên vị trí. Lượt sau dùng lại đúng
     * phần dữ liệu đang chờ.
     */
    if (result.status != IO_OK) return APP_OK;

    /* Bước 2: Nếu frame dài 10 byte mà mới ghi 4 byte, tăng sent thêm 4 để lần sau gửi 6 byte còn
     * lại. queued_bytes giảm đúng 4.
     */
    frame->sent += result.count;
    connection->queued_bytes -= result.count;
    /* Bước 3: Bỏ frame khỏi hàng đợi chỉ khi gửi đủ. Nếu đã hẹn đóng, đợi gửi hết các frame còn
     * lại.
     */
    if (frame->sent == frame->length) {
        connection->head = frame->next;
        free(frame);
        if (connection->head == NULL) {
            connection->tail = NULL;
            if (connection->close_after_write) connection_close(server, key, connection->close_reason);
        }
    }
    return APP_OK;
}

/**
 * @brief Chọn mốc đến hạn sớm nhất của kết nối từ trạng thái đang giữ.
 * @par Luồng gọi
 * net_server_run_once() → connection_deadline().
 *
 * @par Các bước xử lý
 * Bước 1: Đọc các thời hạn bắt tay, frame và đóng kết nối đang có hiệu lực.
 * Bước 2: Trả mốc sớm nhất để vòng select tính timeout.
 *
 * @param[in] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do bên
 *   gọi cung cấp.
 * @return Mốc thời gian đơn điệu theo mili giây; nếu chờ đóng thì dùng hạn gửi phản hồi cuối.
 */
int64_t connection_deadline(const NetConnection *connection)
{
    if (connection->close_after_write) return connection->close_deadline_ms;
    /* Chọn hạn gần nhất. Ví dụ hạn rỗi còn 40 giây nhưng một frame dở chỉ còn 2 giây, select cần
     * nhường lượt trước mốc 2 giây.
     */
    int64_t deadline = connection->last_request_ms + (connection->secure ? NET_IDLE_TIMEOUT_MS : NET_FRAME_TIMEOUT_MS);
    if (connection->frame_started_ms >= 0 && connection->frame_started_ms + NET_FRAME_TIMEOUT_MS < deadline)
        deadline = connection->frame_started_ms + NET_FRAME_TIMEOUT_MS;
    return deadline;
}

/**
 * @brief Duyệt bảng và đóng riêng từng kết nối đã chạm mốc hết hạn.
 * @par Luồng gọi
 * net_server_run_once() → connection_check_timeouts().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper connection_close().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] monotonic_ms Mốc thời gian đơn điệu theo mili giây, dùng để tính hạn chờ.
 */
void connection_check_timeouts(NetServer *server, int64_t monotonic_ms)
{
    for (size_t i = 0; i < server->capacity; ++i) {
        NetConnection *connection = server->clients[i];
        /* Chỉ dọn ô đã quá hạn. connection_close gỡ đúng ô và phiên gắn với socket đó, rồi vòng
         * for tiếp tục kiểm các client còn lại.
         */
        if (connection != NULL && connection_deadline(connection) <= monotonic_ms)
            connection_close(server, connection->request.connection, DISCONNECT_TIMEOUT);
    }
}

/**
 * @brief Xác thực lại phiên của kết nối rồi đồng bộ ID phiên và tài khoản.
 * @par Luồng gọi
 * respond() / connection_refresh_session() / event_bus_publish() → connection_check_session().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper net_error().
 * Bước 2: Thực hiện helper require_authenticated().
 * Bước 3: Thực hiện helper user_free().
 * Bước 4: Thực hiện helper sync_binding().
 *
 * @param[in,out] connection Trạng thái socket của một client, TLS, decoder và các hàng đợi do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi phiên còn hợp lệ; APP_INVALID_STATE khi đang đóng, APP_AUTH_REQUIRED khi
 *   chưa đăng nhập, hoặc mã từ xác thực và đồng bộ.
 */
AppErrorCode connection_check_session(NetConnection *connection, int64_t now, AppError *error)
{
    if (connection->close_after_write)
        return net_error(error, APP_INVALID_STATE, "Connection is closing");
    if (!connection->request.has_session)
        return net_error(error, APP_AUTH_REQUIRED, NULL);
    /* Kiểm lại phiên bằng thời điểm hiện tại. Nếu còn hợp lệ, cập nhật thông tin phiên gắn với
     * socket để các request sau dùng đúng người dùng.
     */
    User user = {0};
    AppErrorCode code = require_authenticated(connection->server->services, &connection->request, now, &user, error);
    user_free(&user);
    if (code == APP_OK) code = sync_binding(connection, error);
    return code;
}

/**
 * @brief Tra khóa kết nối và kiểm lại phiên bằng thời gian UTC hiện tại.
 * @par Luồng gọi
 * connection_refresh_session().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper net_error().
 * Bước 2: Thực hiện helper connection_check_session().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu
 *   lỗi phát sinh ở đó.
 */
AppErrorCode connection_refresh_session(NetServer *server, ConnectionKey key, AppError *error)
{
    NetConnection *connection = connection_find(server, key);
    if (!connection) return net_error(error, APP_INVALID_STATE, "Connection is closed");
    const int64_t now = clock_unix_seconds();
    if (now < 0) return net_error(error, APP_INTERNAL_ERROR, "Cannot read the UTC clock");
    return connection_check_session(connection, now, error);
}
