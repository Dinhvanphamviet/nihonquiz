#include "net_internal.h"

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

        OwnedBytes json = {0}, frame = {0};
        AppErrorCode code = APP_OK;
        for (size_t slot = 0; slot < server->capacity; ++slot) {
            NetConnection *connection = server->clients[slot];
            if (connection == NULL || connection->close_after_write || !connection->request.hello_complete)
                continue;
            const RequestContext *request = &connection->request;
            if ((item->audience == AUDIENCE_CONNECTION &&
                 (request->connection.id != item->connection.id ||
                  request->connection.generation != item->connection.generation)) ||
                (item->audience == AUDIENCE_USER && request->user_id != item->target_id))
                continue;
            if (connection_refresh_session(server, request->connection, NULL) != APP_OK) continue;

            if (frame.data == NULL) {
                const ProtocolEvent event = {
                    .version = NQ_PROTOCOL_VERSION, .server_time = now, .payload = item->payload
                };
                code = protocol_event_encode(&event, &json, error);
                if (code == APP_OK) code = frame_encode(json.data, json.length, &frame, error);
                if (code != APP_OK) break;
            }
            /* Mark slow peers without freeing a connection during a decoder callback. */
            if (connection_queue_frame(server, request->connection, &frame, NULL) != APP_OK) {
                connection->close_after_write = true;
                connection->close_deadline_ms = 0;
            }
        }
        owned_bytes_free(&frame);
        owned_bytes_free(&json);
        if (code != APP_OK) return code;
    }
    return net_error(error, APP_OK, NULL);
}
