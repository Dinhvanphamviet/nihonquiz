#include "net_internal.h"
#include "clock.h"

AppErrorCode event_bus_publish(NetServer *server, const EventBatch *batch, int64_t now, AppError *error)
{
    for (size_t i = 0; i < batch->count; ++i) {
        const DomainEvent *item = &batch->items[i];
        switch (item->audience) {
        case AUDIENCE_ALL_AUTHENTICATED:
        case AUDIENCE_USER:
        case AUDIENCE_CONNECTION:
            break;
        case AUDIENCE_ROOM_MEMBERS:
            /* Room recipients need the membership service. */
            return net_error(error, APP_INVALID_STATE, "Room event delivery is not available yet");
        default:
            return net_error(error, APP_INVALID_PAYLOAD, "Unknown event audience");
        }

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
            if (item->audience == AUDIENCE_CONNECTION &&
                (request->connection.id != item->connection.id ||
                 request->connection.generation != item->connection.generation))
                continue;
            /* Sweep/resume đã gỡ binding cũ trước khi phát thông báo cuối. */
            if (!terminal && connection_check_session(connection, now, NULL) != APP_OK) continue;
            if (item->audience == AUDIENCE_USER && request->user_id != item->target_id) continue;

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
