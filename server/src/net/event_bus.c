/**
 * @file event_bus.c
 * @author Nguyễn Minh Quân
 * @brief Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 */

#include "net_internal.h"
#include "clock.h"
#include "database.h"
#include "permissions.h"
#include <string.h>

/**
 * @brief Kiểm tra phòng thi <code>recipient</code>.
 * @par Luồng gọi
 * event_bus_publish() → room_recipient().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper database_begin_read().
 * Bước 2: Thực hiện helper require_room_member_tx().
 * Bước 3: Thực hiện helper database_commit().
 * Bước 4: Thực hiện helper database_rollback().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] event Sự kiện kèm phạm vi người nhận do bên gọi cung cấp.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool room_recipient(ServiceContext *services, const DomainEvent *event, int64_t user)
{
    /* Người vừa rời phòng có thể cần nhận thông báo dù bản ghi thành viên đã bị xóa. Các người
     * còn lại được kiểm bằng truy vấn thành viên.
     */
    if (event->extra_user_id.has_value && event->extra_user_id.value == user) return true;
    if (database_begin_read(services->db) != APP_OK) return false;
    AppErrorCode code = require_room_member_tx(services->db, user, event->target_id, NULL);
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) database_rollback(services->db);
    return code == APP_OK;
}

/* Ghi metadata của sự kiện đã commit đúng một lần, dù sự kiện có bao nhiêu người nhận. */
/**
 * @brief Ghi log cho <code>lifecycle</code>.
 * @par Luồng gọi
 * event_bus_publish() → log_lifecycle().
 *
 * @par Các bước xử lý
 * Bước 1: Ghi sự kiện JSON vào logger (logger_write).
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] event Sự kiện kèm phạm vi người nhận do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 */
static void log_lifecycle(ServiceContext *services, const DomainEvent *event, int64_t now)
{
    LogContext log = {.timestamp = now};
    const char *message = NULL;
    LogKind kind = LOG_DEADLINE;
    /* Đổi sự kiện giờ thi, nộp bài hoặc phiên thành mã log cố định. exam_id và user_id giúp tìm
     * đúng lượt khi đối chiếu.
     */
    switch (event->payload.type) {
    case EVENT_EXAM_STARTED:
        log.exam_id = (NullableInt){true, event->payload.data.exam_started.exam_id};
        message = "exam_started";
        break;
    case EVENT_SECTION_CHANGED:
        log.exam_id = (NullableInt){true, event->payload.data.section_changed.exam_id};
        log.user_id = (NullableInt){true, event->target_id};
        message = "section_changed";
        break;
    case EVENT_ATTEMPT_SUBMITTED: {
        const Result *result = &event->payload.data.attempt_submitted;
        log.exam_id = (NullableInt){true, result->exam_id};
        log.user_id = (NullableInt){true, result->user_id};
        message = result->submit_reason == SUBMIT_TIMEOUT ? "attempt_timeout" : "attempt_submitted";
        break;
    }
    case EVENT_EXAM_CLOSED:
        log.exam_id = (NullableInt){true, event->payload.data.exam_closed.exam_id};
        message = event->payload.data.exam_closed.reason == CLOSE_TIMEOUT ? "exam_deadline" : "exam_closed";
        break;
    case EVENT_SESSION_ENDED:
        kind = LOG_SESSION;
        log.connection = event->connection;
        switch (event->payload.data.session_ended.reason) {
        case SESSION_EXPIRED: message = "session_expired"; break;
        case SESSION_REVOKED: message = "session_revoked"; break;
        case SESSION_REPLACED: message = "session_replaced"; break;
        }
        break;
    default: break;
    }
    if (message) logger_write(services->logger, LOG_INFO, kind, &log, (StringView){message, strlen(message)});
}

/**
 * @brief Phát sự kiện <code>bus</code>.
 * @par Luồng gọi
 * respond() / net_run_timers() → event_bus_publish().
 *
 * @param[in,out] server Server chứa socket nghe, bảng kết nối và các dịch vụ đang dùng do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] batch Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần đã
 *   commit.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode event_bus_publish(NetServer *server, const EventBatch *batch, int64_t now, AppError *error)
{
    for (size_t i = 0; i < batch->count; ++i) {
        const DomainEvent *item = &batch->items[i];
        /* Bước 1: Kiểm tra kiểu người nhận của sự kiện. Sự kiện kết thúc phiên phải chỉ đích danh
         * một kết nối.
         */
        switch (item->audience) {
        case AUDIENCE_ALL_AUTHENTICATED:
        case AUDIENCE_USER:
        case AUDIENCE_CONNECTION:
        case AUDIENCE_ROOM_MEMBERS:
            break;
        default:
            return net_error(error, APP_INVALID_PAYLOAD, "Unknown event audience");
        }

        log_lifecycle(server->services, item, now);
        const bool terminal = item->payload.type == EVENT_SESSION_ENDED;
        if (terminal && item->audience != AUDIENCE_CONNECTION)
            return net_error(error, APP_INVALID_PAYLOAD, "Session event requires a connection key");

        OwnedBytes json = {0}, frame = {0};
        AppErrorCode code = APP_OK;
        for (size_t slot = 0; slot < server->capacity; ++slot) {
            NetConnection *connection = server->clients[slot];
            if (connection == NULL || connection->close_after_write || !connection->request.hello_complete)
                continue;
            const RequestContext *request = &connection->request;
            /* Bước 2: Lọc người nhận. So cả ID và thế hệ nếu gửi tới một socket, hoặc tra thành
             * viên nếu gửi trong phòng.
             */
            if (item->audience == AUDIENCE_CONNECTION &&
                (request->connection.id != item->connection.id ||
                 request->connection.generation != item->connection.generation))
                continue;
            /* Sweep/resume đã gỡ binding cũ trước khi phát thông báo cuối. */
            if (!terminal && connection_check_session(connection, now, NULL) != APP_OK) continue;
            if (item->audience == AUDIENCE_USER && request->user_id != item->target_id) continue;
            if (item->audience == AUDIENCE_ROOM_MEMBERS &&
                !room_recipient(server->services, item, request->user_id)) continue;

            /* Bước 3: Chỉ mã hóa khi gặp người nhận đầu tiên. Dùng lại cùng frame cho các người
             * nhận khác, hàng gửi của mỗi client sẽ sao chép riêng.
             */
            if (frame.data == NULL) {
                const ProtocolEvent event = {
                    .version = NQ_PROTOCOL_VERSION, .server_time = now, .payload = item->payload
                };
                code = protocol_event_encode(&event, &json, error);
                if (code == APP_OK) code = frame_encode(json.data, json.length, &frame, error);
                if (code != APP_OK) {
                    if (terminal) connection_close_after_reply(connection, DISCONNECT_SESSION, -1);
                    break;
                }
            }
            /* Đặt cờ để decoder ngừng nhận request mà vẫn gửi hết thông báo cuối. */
            /* Bước 4: Xếp dữ liệu vào hàng gửi. Nếu là thông báo kết thúc phiên, đánh dấu đóng
             * sau khi đã gửi phản hồi đang chờ.
             */
            if (connection_queue_frame(server, request->connection, &frame, NULL) != APP_OK)
                connection_close_after_reply(connection, connection->close_reason, -1);
            else if (terminal)
                connection_close_after_reply(connection, DISCONNECT_SESSION, clock_monotonic_ms());
        }
        owned_bytes_free(&frame);
        owned_bytes_free(&json);
        if (code != APP_OK) return code;
    }
    return net_error(error, APP_OK, NULL);
}
