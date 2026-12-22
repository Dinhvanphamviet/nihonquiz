/*
 * Tệp: net.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: API vòng I/O socket/TLS, quản lý kết nối, hàng đợi gửi và phân phối sự kiện.
 * Tích hợp codec của Việt và các hàm session vào vòng đời kết nối.
 */

#ifndef NIHONQUIZ_NET_H
#define NIHONQUIZ_NET_H
#include "config.h"
#include "events.h"

typedef struct NetServer NetServer;
typedef struct NetConnection NetConnection;
typedef struct TlsContext TlsContext;
typedef enum { IO_OK, IO_WANT_READ, IO_WANT_WRITE, IO_CLOSED, IO_ERROR } IoStatus;
typedef struct { IoStatus status; size_t count; } IoResult;
typedef enum { DISCONNECT_EOF, DISCONNECT_IO_ERROR, DISCONNECT_PROTOCOL,
    DISCONNECT_TIMEOUT, DISCONNECT_QUEUE_FULL, DISCONNECT_SESSION, DISCONNECT_SHUTDOWN } DisconnectReason;

AppErrorCode tls_context_create(const ServerConfig *, TlsContext **out, AppError *);
void tls_context_destroy(TlsContext **value);
/** @brief Mở listener rồi giao NetServer cho app; đóng bằng net_server_destroy. */
AppErrorCode net_server_listen(const ServerConfig *, ServiceContext *, TlsContext *, NetServer **out, AppError *);
/** @brief Chạy một lượt select. timeout_ms tính bằng mili giây và được giới hạn bởi mốc timer gần nhất. */
AppErrorCode net_server_run_once(NetServer *, int64_t timeout_ms, AppError *);
void net_server_destroy(NetServer **value);
AppErrorCode net_accept_clients(NetServer *, AppError *);

IoStatus tls_handshake_step(NetConnection *, AppError *);
/** @brief Đọc tối đa capacity byte vào buffer. IoResult.count là số byte thực sự đọc được. */
IoResult tls_read(NetConnection *, unsigned char *buffer, size_t capacity, AppError *);
/** @brief Gửi tối đa length byte kể từ bytes. Bên gọi giữ offset khi IoResult.count nhỏ hơn length. */
IoResult tls_write(NetConnection *, const unsigned char *bytes, size_t length, AppError *);
AppErrorCode connection_on_readable(NetServer *, ConnectionKey, AppError *);
AppErrorCode connection_on_writable(NetServer *, ConnectionKey, AppError *);

AppErrorCode connection_refresh_session(NetServer *, ConnectionKey, AppError *);

/** @brief Chép đúng frame->length byte vào hàng đợi của kết nối có khóa tương ứng. */
AppErrorCode connection_queue_frame(NetServer *, ConnectionKey, const OwnedBytes *frame, AppError *);
void connection_check_timeouts(NetServer *, int64_t monotonic_ms);

void connection_close(NetServer *, ConnectionKey, DisconnectReason);

AppErrorCode event_bus_publish(NetServer *, const EventBatch *, int64_t now, AppError *);
#endif
