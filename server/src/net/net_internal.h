/**
 * @file net_internal.h
 * @author Nguyễn Minh Quân
 * @brief Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Vòng socket select, TLS, hàng đợi I/O, thời hạn và phân phối sự kiện.
 */

#ifndef NIHONQUIZ_NET_INTERNAL_H
#define NIHONQUIZ_NET_INTERNAL_H

#include "net.h"
#include "protocol.h"
#include "service_context.h"

#include <openssl/ssl.h>

/* Thời hạn mạng dùng mili giây của đồng hồ đơn điệu. Hạn frame dở tính từ byte đầu tiên, kể cả
 * khi lần đọc sau nhận thêm dữ liệu.
 */
#define NET_FRAME_TIMEOUT_MS INT64_C(15000)
#define NET_IDLE_TIMEOUT_MS (INT64_C(1000) * NQ_IDLE_TIMEOUT_SECONDS)
#define NET_QUEUE_LIMIT (4u * 1024u * 1024u)
#define NET_RECENT_REQUESTS 64u
#define NET_IO_SLICE_MS INT64_C(25)

typedef struct OutboundFrame OutboundFrame;
struct OutboundFrame {
    OutboundFrame *next;
/* length là số byte của toàn frame. sent là vị trí byte chưa gửi đầu tiên; chỉ tăng theo số byte
 * TLS báo đã gửi.
 */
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
/* Hướng chờ của ba thao tác TLS. Việc ghi có thể đang chờ socket đọc được và ngược lại. */
    IoStatus handshake_wait, read_wait, write_wait;
    DisconnectReason close_reason;
    int64_t last_request_ms, frame_started_ms, received_ms, close_deadline_ms;
/* Đây là sức chứa mảng. Mỗi lượt chỉ đưa số byte TLS trả về cho decoder. */
    unsigned char read_buffer[16384];
    OutboundFrame *head, *tail;
/* FIFO thứ hai giữ payload đã nhận nhưng chưa xử lý. head/tail phía trên giữ frame đã mã hóa đang
 * chờ gửi.
 */
    OutboundFrame *pending_head, *pending_tail;
    size_t pending_bytes;
    size_t queued_bytes, recent_next;
    char recent_ids[NET_RECENT_REQUESTS][NQ_MAX_REQUEST_ID_BYTES + 1];
};

struct NetServer {
    int listener;
    uint64_t next_id;
    int64_t next_tick_ms;
/* Hai vị trí xoay vòng được giữ qua các lượt: một cho I/O, một cho các request đã xếp hàng. */
    size_t capacity, next_client, next_pending;
    const TlsContext *tls;
    ServiceContext *services;
    NetConnection *clients[NQ_MAX_CLIENTS];
};

/* Quét phiên và bài tới hạn giữa các yêu cầu và cuối mỗi lượt select. */
void net_run_timers(NetServer *, int64_t monotonic_ms);

NetConnection *connection_find(NetServer *, ConnectionKey);
void connection_destroy(NetConnection *);
void connection_dispatch_pending(NetServer *);
int64_t connection_deadline(const NetConnection *);
AppErrorCode connection_check_session(NetConnection *, int64_t now, AppError *);
void connection_close_after_reply(NetConnection *, DisconnectReason, int64_t monotonic_ms);
AppErrorCode net_error(AppError *, AppErrorCode, const char *);

#endif
