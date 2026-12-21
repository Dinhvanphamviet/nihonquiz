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

AppErrorCode net_error(AppError *error, AppErrorCode code, const char *message)
{
    app_error_set(error, code);
    if (error != NULL && message != NULL) error->message = message;
    return code;
}

static bool configure_fd(int fd)
{
    const int flags = fcntl(fd, F_GETFL);
    return fd < FD_SETSIZE && flags >= 0 &&
           fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0 &&
           fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
}

AppErrorCode net_server_listen(const ServerConfig *config, ServiceContext *services,
                               TlsContext *tls, NetServer **out, AppError *error)
{
    if (tls == NULL || config->max_clients == 0 || config->max_clients > NQ_MAX_CLIENTS)
        return net_error(error, APP_INVALID_PAYLOAD, "Invalid listener configuration");
    char port[6];
    snprintf(port, sizeof port, "%u", (unsigned)config->port);
    const struct addrinfo hints = { .ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM };
    struct addrinfo *addresses = NULL;
    if (getaddrinfo(config->host.data, port, &hints, &addresses) != 0)
        return net_error(error, APP_INVALID_PAYLOAD, "Cannot resolve server listen address");

    int listener = -1;
    for (const struct addrinfo *addr = addresses; addr != NULL; addr = addr->ai_next) {
        int fd = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
        if (fd < 0) continue;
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

AppErrorCode net_accept_clients(NetServer *server, AppError *error)
{
    /* Cap accepts per tick so new connections cannot monopolize the loop. */
    for (size_t attempt = 0; attempt < NQ_MAX_CLIENTS; ++attempt) {
        const int fd = accept(server->listener, NULL, NULL);
        if (fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR || errno == ECONNABORTED) continue;
            return net_error(error, APP_INTERNAL_ERROR, "Cannot accept a new TCP connection");
        }
        size_t slot = 0;
        while (slot < server->capacity && server->clients[slot] != NULL) ++slot;
        if (slot == server->capacity || server->next_id >= NQ_MAX_SAFE_INTEGER || !configure_fd(fd)) {
            close(fd);
            continue;
        }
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

static bool socket_waits_for_read(const NetConnection *connection)
{
    if (!connection->secure) return connection->handshake_wait == IO_WANT_READ;
    if (connection->write_wait != IO_OK) return connection->write_wait == IO_WANT_READ;
    return !connection->close_after_write && connection->read_wait != IO_WANT_WRITE;
}

static bool socket_waits_for_write(const NetConnection *connection)
{
    if (!connection->secure) return connection->handshake_wait == IO_WANT_WRITE;
    if (connection->write_wait != IO_OK) return connection->write_wait == IO_WANT_WRITE;
    return (!connection->close_after_write && connection->read_wait == IO_WANT_WRITE) || connection->head != NULL;
}

static bool decrypted_pending(const NetConnection *connection)
{
    return connection->secure && !connection->close_after_write &&
           connection->read_wait != IO_WANT_WRITE && connection->write_wait == IO_OK &&
           SSL_pending(connection->ssl) > 0;
}

static void service_connection(NetServer *server, NetConnection *connection, bool readable, bool writable,
                               int64_t now)
{
    const ConnectionKey key = connection->request.connection;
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
    connection = connection_find(server, key);
    if (connection != NULL && writable && connection->head != NULL && connection->read_wait != IO_WANT_WRITE)
        connection_on_writable(server, key, NULL);
}

void net_run_timers(NetServer *server, int64_t monotonic_ms)
{
    if (monotonic_ms < 0 || monotonic_ms < server->next_tick_ms) return;
    server->next_tick_ms = monotonic_ms + 1000;

    const int64_t now = clock_unix_seconds();
    if (now >= 0) bank_upload_expire(server->services->bank_uploads, now);
    EventBatch events = {0};
    AppErrorCode code = now < 0 ? APP_INTERNAL_ERROR : session_sweep_expired(server->services, now, &events, NULL);
    if (code == APP_OK && events.count) code = event_bus_publish(server, &events, now, NULL);
    event_batch_free(&events);
    if (code != APP_OK)
        logger_write(server->services->logger, LOG_WARN, LOG_APPLICATION, NULL,
                     (StringView){ "session_sweep_failed", sizeof "session_sweep_failed" - 1 });

    code = now < 0 ? APP_INTERNAL_ERROR : exam_timer_tick(server->services, now, &events, NULL);
    if (code == APP_OK && events.count) code = event_bus_publish(server, &events, now, NULL);
    event_batch_free(&events);
    if (code != APP_OK)
        logger_write(server->services->logger, LOG_WARN, LOG_APPLICATION, NULL,
                     (StringView){ "exam_timer_failed", sizeof "exam_timer_failed" - 1 });
}

AppErrorCode net_server_run_once(NetServer *server, int64_t timeout_ms, AppError *error)
{
    int64_t now = clock_monotonic_ms();
    if (now < 0) return net_error(error, APP_INTERNAL_ERROR, "Cannot read the monotonic clock");
    connection_check_timeouts(server, now);
    if (timeout_ms < 0 || timeout_ms > INT_MAX) timeout_ms = INT_MAX;
    const int64_t until_sweep = server->next_tick_ms - now;
    if (until_sweep < timeout_ms) timeout_ms = until_sweep > 0 ? until_sweep : 0;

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
    struct timeval wait = { .tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000 };
    if (select(maximum + 1, &reads, &writes, NULL, &wait) < 0) {
        if (errno == EINTR) return net_error(error, APP_OK, NULL);
        return net_error(error, APP_INTERNAL_ERROR, "Cannot wait on TCP connections");
    }

    now = clock_monotonic_ms();
    if (now < 0) return net_error(error, APP_INTERNAL_ERROR, "Cannot read the monotonic clock");
    connection_check_timeouts(server, now);
    /* Flush already-queued replies/events before another batch of CPU-heavy reads.
       Keep OpenSSL retry direction and its same-buffer requirements intact. */
    for (size_t i = 0; i < server->capacity; ++i) {
        NetConnection *connection = server->clients[i];
        if (connection && connection->secure && connection->head &&
            connection->write_wait == IO_OK && connection->read_wait != IO_WANT_WRITE &&
            FD_ISSET(connection->fd, &writes))
            connection_on_writable(server, connection->request.connection, NULL);
    }
    const int64_t slice_started = clock_monotonic_ms();
    for (size_t visited = 0; visited < server->capacity; ++visited) {
        const size_t i = server->next_client;
        server->next_client = (i + 1) % server->capacity;
        NetConnection *connection = server->clients[i];
        if (connection != NULL)
            service_connection(server, connection, FD_ISSET(connection->fd, &reads),
                               FD_ISSET(connection->fd, &writes), now);
        /* Yield between handlers, never interrupt a SQLite transaction or hash.
           Rotate the first client so a busy low-numbered slot cannot starve peers. */
        if (clock_monotonic_ms() - slice_started >= NET_IO_SLICE_MS) break;
    }
    connection_dispatch_pending(server);
    net_run_timers(server, clock_monotonic_ms());
    if (FD_ISSET(server->listener, &reads)) return net_accept_clients(server, error);
    return net_error(error, APP_OK, NULL);
}
