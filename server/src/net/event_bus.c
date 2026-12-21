#include "net_internal.h"
#include "clock.h"
#include "database.h"
#include "permissions.h"
#include <string.h>

static bool room_recipient(ServiceContext *services, const DomainEvent *event, int64_t user)
{
    if (event->extra_user_id.has_value && event->extra_user_id.value == user) return true;
    if (database_begin_read(services->db) != APP_OK) return false;
    AppErrorCode code = require_room_member_tx(services->db, user, event->target_id, NULL);
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) database_rollback(services->db);
    return code == APP_OK;
}

/* Log committed lifecycle metadata once per event, independent of its recipient count. */
static void log_lifecycle(ServiceContext *services, const DomainEvent *event, int64_t now)
{
    LogContext log = {.timestamp = now};
    const char *message = NULL;
    LogKind kind = LOG_DEADLINE;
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

AppErrorCode event_bus_publish(NetServer *server, const EventBatch *batch, int64_t now, AppError *error)
{
    for (size_t i = 0; i < batch->count; ++i) {
        const DomainEvent *item = &batch->items[i];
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
            if (item->audience == AUDIENCE_CONNECTION &&
                (request->connection.id != item->connection.id ||
                 request->connection.generation != item->connection.generation))
                continue;
            /* Sweep/resume đã gỡ binding cũ trước khi phát thông báo cuối. */
            if (!terminal && connection_check_session(connection, now, NULL) != APP_OK) continue;
            if (item->audience == AUDIENCE_USER && request->user_id != item->target_id) continue;
            if (item->audience == AUDIENCE_ROOM_MEMBERS &&
                !room_recipient(server->services, item, request->user_id)) continue;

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
