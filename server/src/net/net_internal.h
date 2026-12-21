#ifndef NIHONQUIZ_NET_INTERNAL_H
#define NIHONQUIZ_NET_INTERNAL_H

#include "net.h"
#include "protocol.h"
#include "service_context.h"

#include <openssl/ssl.h>

#define NET_FRAME_TIMEOUT_MS INT64_C(15000)
#define NET_IDLE_TIMEOUT_MS (INT64_C(1000) * NQ_IDLE_TIMEOUT_SECONDS)
#define NET_QUEUE_LIMIT (4u * 1024u * 1024u)
#define NET_RECENT_REQUESTS 64u
#define NET_IO_SLICE_MS INT64_C(25)

typedef struct OutboundFrame OutboundFrame;
struct OutboundFrame {
    OutboundFrame *next;
    size_t length, sent;
    unsigned char bytes[];
};

struct TlsContext {
    SSL_CTX *handle;
};

struct NetConnection {
    NetServer *server;
    RequestContext request;
    int fd;
    SSL *ssl;
    FrameDecoder *decoder;
    bool secure, close_after_write;
    IoStatus handshake_wait, read_wait, write_wait;
    DisconnectReason close_reason;
    int64_t last_request_ms, frame_started_ms, received_ms, close_deadline_ms;
    unsigned char read_buffer[16384];
    OutboundFrame *head, *tail;
    OutboundFrame *pending_head, *pending_tail;
    size_t pending_bytes;
    size_t queued_bytes, recent_next;
    char recent_ids[NET_RECENT_REQUESTS][NQ_MAX_REQUEST_ID_BYTES + 1];
};

struct NetServer {
    int listener;
    uint64_t next_id;
    int64_t next_tick_ms;
    size_t capacity, next_client, next_pending;
    const TlsContext *tls;
    ServiceContext *services;
    NetConnection *clients[NQ_MAX_CLIENTS];
};

/* Run due maintenance between requests as well as at the end of select. */
void net_run_timers(NetServer *, int64_t monotonic_ms);

NetConnection *connection_find(NetServer *, ConnectionKey);
void connection_destroy(NetConnection *);
void connection_dispatch_pending(NetServer *);
int64_t connection_deadline(const NetConnection *);
AppErrorCode connection_check_session(NetConnection *, int64_t now, AppError *);
void connection_close_after_reply(NetConnection *, DisconnectReason, int64_t monotonic_ms);
AppErrorCode net_error(AppError *, AppErrorCode, const char *);

#endif
