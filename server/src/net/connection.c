#include "net_internal.h"

#include "auth.h"
#include "clock.h"
#include "permissions.h"
#include "router.h"

#include <sodium.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

NetConnection *connection_find(NetServer *server, ConnectionKey key)
{
    for (size_t i = 0; i < server->capacity; ++i) {
        NetConnection *connection = server->clients[i];
        if (connection != NULL && connection->request.connection.id == key.id &&
            connection->request.connection.generation == key.generation) return connection;
    }
    return NULL;
}

void connection_destroy(NetConnection *connection)
{
    if (connection == NULL) return;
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
    frame_decoder_destroy(&connection->decoder);
    SSL_free(connection->ssl);
    close(connection->fd);
    free(connection);
}

void connection_close(NetServer *server, ConnectionKey key, DisconnectReason reason)
{
    static const char *const reasons[] = {
        "connection_eof", "connection_io_error", "connection_protocol_error",
        "connection_timeout", "connection_queue_full", "connection_session_ended",
        "connection_shutdown"
    };
    NetConnection *connection = connection_find(server, key);
    if (connection == NULL) return;

    session_detach_connection(server->services->sessions, key);
    for (size_t i = 0; i < server->capacity; ++i) {
        if (server->clients[i] == connection) {
            server->clients[i] = NULL;
            break;
        }
    }
    if (connection->secure && (reason == DISCONNECT_EOF || reason == DISCONNECT_SHUTDOWN ||
        (connection->close_after_write && connection->head == NULL))) {
        /* Best effort: notify the peer without waiting for its close alert. */
        SSL_shutdown(connection->ssl);
    }
    const char *message = reasons[reason];
    LogContext log = { .connection = key };
    logger_write(server->services->logger, LOG_INFO, LOG_CONNECTION, &log,
                 (StringView){ message, strlen(message) });
    connection_destroy(connection);
}

AppErrorCode connection_queue_frame(NetServer *server, ConnectionKey key, const OwnedBytes *frame, AppError *error)
{
    NetConnection *connection = connection_find(server, key);
    if (connection == NULL)
        return net_error(error, APP_INVALID_STATE, "Connection is closed");
    if (frame == NULL || frame->data == NULL || frame->length == 0)
        return net_error(error, APP_INVALID_PAYLOAD, "Outgoing frame is empty");
    if (frame->length > NET_QUEUE_LIMIT - connection->queued_bytes) {
        connection->close_reason = DISCONNECT_QUEUE_FULL;
        return net_error(error, APP_PAYLOAD_TOO_LARGE, "Connection output queue is full");
    }
    OutboundFrame *entry = malloc(sizeof *entry + frame->length);
    if (entry == NULL) return net_error(error, APP_INTERNAL_ERROR, "Cannot allocate outgoing frame");
    *entry = (OutboundFrame){ .length = frame->length };
    memcpy(entry->bytes, frame->data, frame->length);
    if (connection->tail != NULL) connection->tail->next = entry;
    else connection->head = entry;
    connection->tail = entry;
    connection->queued_bytes += frame->length;
    return net_error(error, APP_OK, NULL);
}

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

void connection_close_after_reply(NetConnection *connection, DisconnectReason reason, int64_t ms)
{
    connection->close_after_write = true;
    connection->close_reason = reason;
    connection->close_deadline_ms = ms < 0 ? 0 : ms + NET_FRAME_TIMEOUT_MS;
}

static AppErrorCode respond(const unsigned char *bytes, size_t length, void *context)
{
    NetConnection *connection = context;
    NetServer *server = connection->server;
    if (connection->close_after_write) return APP_INVALID_STATE;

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
    /* A burst of expensive requests must not defer deadline maintenance to its end. */
    const int64_t tick = clock_monotonic_ms();
    if (tick >= 0) net_run_timers(server, tick);

done:
    owned_bytes_free(&framed);
    owned_bytes_free(&json);
    event_batch_free(&events);
    protocol_response_free(&response);
    protocol_request_free(&request);
    return code;
}

/* Keep business work outside the all-socket read pass. Each connection has
   a bounded FIFO, including subsequent PINGs, so wire order cannot overtake work. */
static AppErrorCode enqueue_or_respond(const unsigned char *bytes, size_t length, void *context)
{
    NetConnection *connection = context;
    if (connection->close_after_write) return APP_INVALID_STATE;
    /* Completion belongs to reception, not deferred dispatch: preserve the next
       partial frame's original deadline while earlier requests are processed. */
    connection->last_request_ms = connection->received_ms;
    connection->frame_started_ms = -1;
    if (!connection->pending_head) {
        ProtocolRequest request = {0};
        bool close_after = false;
        protocol_parse_request(bytes, length, &request, &close_after, NULL);
        const bool immediate = request.action == ACTION_HELLO || request.action == ACTION_PING;
        protocol_request_free(&request);
        if (immediate) return respond(bytes, length, context);
    }
    if (length > NET_QUEUE_LIMIT - connection->pending_bytes) {
        connection->close_reason = DISCONNECT_QUEUE_FULL;
        return APP_PAYLOAD_TOO_LARGE;
    }
    OutboundFrame *pending = malloc(sizeof *pending + length);
    if (!pending) return APP_INTERNAL_ERROR;
    *pending = (OutboundFrame){.length = length};
    memcpy(pending->bytes, bytes, length);
    if (connection->pending_tail) connection->pending_tail->next = pending;
    else connection->pending_head = pending;
    connection->pending_tail = pending;
    connection->pending_bytes += length;
    return APP_OK;
}

/* One completed request per round; DB/session state stays on the select thread.
   No cancellation/transaction boundaries are introduced inside a handler. */
void connection_dispatch_pending(NetServer *server)
{
    for (size_t visited = 0; visited < server->capacity; ++visited) {
        const size_t index = server->next_pending;
        server->next_pending = (index + 1) % server->capacity;
        NetConnection *connection = server->clients[index];
        if (!connection || connection->close_after_write || !connection->pending_head) continue;
        const ConnectionKey key = connection->request.connection;
        OutboundFrame *pending = connection->pending_head;
        connection->pending_head = pending->next;
        if (!connection->pending_head) connection->pending_tail = NULL;
        connection->pending_bytes -= pending->length;
        AppErrorCode code = respond(pending->bytes, pending->length, connection);
        sodium_memzero(pending->bytes, pending->length);
        free(pending);
        if (code != APP_OK && !connection->close_after_write) {
            DisconnectReason reason = connection->close_reason;
            if (reason == DISCONNECT_IO_ERROR && code != APP_INTERNAL_ERROR) reason = DISCONNECT_PROTOCOL;
            connection_close(server, key, reason);
        }
        return;
    }
}

AppErrorCode connection_on_readable(NetServer *server, ConnectionKey key, AppError *error)
{
    NetConnection *connection = connection_find(server, key);
    if (connection == NULL) return net_error(error, APP_INVALID_STATE, "Connection is closed");
    if (connection->close_after_write) return APP_OK;

    const IoResult result = tls_read(connection, connection->read_buffer, sizeof connection->read_buffer, error);
    connection->read_wait = result.status;
    if (result.status == IO_CLOSED || result.status == IO_ERROR) {
        const bool pending = frame_decoder_has_pending(connection->decoder);
        connection_close(server, key, pending ? DISCONNECT_PROTOCOL :
                         (result.status == IO_CLOSED ? DISCONNECT_EOF : DISCONNECT_IO_ERROR));
        return APP_OK;
    }
    if (result.status != IO_OK) return APP_OK;

    connection->received_ms = clock_monotonic_ms();
    if (connection->received_ms < 0) {
        connection_close(server, key, DISCONNECT_IO_ERROR);
        return net_error(error, APP_INTERNAL_ERROR, "Cannot read the monotonic clock");
    }
    const AppErrorCode code = frame_decoder_feed(connection->decoder, connection->read_buffer,
                                                  result.count, enqueue_or_respond, connection, error);
    if (code != APP_OK && !connection->close_after_write) {
        DisconnectReason reason = connection->close_reason;
        if (reason == DISCONNECT_IO_ERROR && code != APP_INTERNAL_ERROR) reason = DISCONNECT_PROTOCOL;
        connection_close(server, key, reason);
        return APP_OK;
    }
    if (frame_decoder_has_pending(connection->decoder) && connection->frame_started_ms < 0)
        connection->frame_started_ms = connection->received_ms;
    return APP_OK;
}

AppErrorCode connection_on_writable(NetServer *server, ConnectionKey key, AppError *error)
{
    NetConnection *connection = connection_find(server, key);
    if (connection == NULL) return net_error(error, APP_INVALID_STATE, "Connection is closed");
    OutboundFrame *frame = connection->head;
    if (frame == NULL) return APP_OK;

    const IoResult result = tls_write(connection, frame->bytes + frame->sent, frame->length - frame->sent, error);
    connection->write_wait = result.status;
    if (result.status == IO_CLOSED || result.status == IO_ERROR) {
        connection_close(server, key, result.status == IO_CLOSED ? DISCONNECT_EOF : DISCONNECT_IO_ERROR);
        return APP_OK;
    }
    if (result.status != IO_OK) return APP_OK;

    frame->sent += result.count;
    connection->queued_bytes -= result.count;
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

int64_t connection_deadline(const NetConnection *connection)
{
    if (connection->close_after_write) return connection->close_deadline_ms;
    int64_t deadline = connection->last_request_ms + (connection->secure ? NET_IDLE_TIMEOUT_MS : NET_FRAME_TIMEOUT_MS);
    if (connection->frame_started_ms >= 0 && connection->frame_started_ms + NET_FRAME_TIMEOUT_MS < deadline)
        deadline = connection->frame_started_ms + NET_FRAME_TIMEOUT_MS;
    return deadline;
}

void connection_check_timeouts(NetServer *server, int64_t monotonic_ms)
{
    for (size_t i = 0; i < server->capacity; ++i) {
        NetConnection *connection = server->clients[i];
        if (connection != NULL && connection_deadline(connection) <= monotonic_ms)
            connection_close(server, connection->request.connection, DISCONNECT_TIMEOUT);
    }
}

AppErrorCode connection_check_session(NetConnection *connection, int64_t now, AppError *error)
{
    if (connection->close_after_write)
        return net_error(error, APP_INVALID_STATE, "Connection is closing");
    if (!connection->request.has_session)
        return net_error(error, APP_AUTH_REQUIRED, NULL);
    User user = {0};
    AppErrorCode code = require_authenticated(connection->server->services, &connection->request, now, &user, error);
    user_free(&user);
    if (code == APP_OK) code = sync_binding(connection, error);
    return code;
}

AppErrorCode connection_refresh_session(NetServer *server, ConnectionKey key, AppError *error)
{
    NetConnection *connection = connection_find(server, key);
    if (!connection) return net_error(error, APP_INVALID_STATE, "Connection is closed");
    const int64_t now = clock_unix_seconds();
    if (now < 0) return net_error(error, APP_INTERNAL_ERROR, "Cannot read the UTC clock");
    return connection_check_session(connection, now, error);
}
