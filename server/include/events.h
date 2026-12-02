/*
 * Tệp: events.h
 * Người phụ trách: Đinh Văn Phạm Việt
 * Phối hợp/review: Nguyễn Minh Quân
 *
 * Tổng quan: Kiểu sự kiện giao thức, sự kiện nội bộ, nhóm người nhận và EventBatch.
 * Dịch vụ tạo sự kiện; tầng mạng của Quân gửi đến đúng người nhận sau commit.
 */

#ifndef NIHONQUIZ_EVENTS_H
#define NIHONQUIZ_EVENTS_H
#include "models.h"

typedef enum { EVENT_ROOM_LIST_UPDATED, EVENT_ROOM_UPDATED, EVENT_EXAM_STARTED,
    EVENT_SECTION_CHANGED, EVENT_ATTEMPT_UPDATED, EVENT_ATTEMPT_SUBMITTED,
    EVENT_EXAM_CLOSED, EVENT_SESSION_ENDED } EventType;
typedef enum { CLOSE_TIMEOUT, CLOSE_ROOM_CLOSED, CLOSE_PRACTICE_SUBMITTED } CloseReason;
typedef enum { SESSION_EXPIRED, SESSION_REVOKED, SESSION_REPLACED } SessionEndReason;
typedef struct {
    EventType type;
    union {
        struct { int64_t exam_id; } room_updated;
        struct { int64_t exam_id, started_at, deadline_at; } exam_started;
        struct { int64_t exam_id, section_position, section_started_at, section_deadline_at; } section_changed;
        struct { int64_t exam_id, answers_revision; } attempt_updated;
        Result attempt_submitted;
        struct { int64_t exam_id, closed_at; CloseReason reason; } exam_closed;
        struct { SessionEndReason reason; } session_ended;
    } data;
} EventPayload;
typedef enum { AUDIENCE_ALL_AUTHENTICATED, AUDIENCE_USER, AUDIENCE_ROOM_MEMBERS,
               AUDIENCE_CONNECTION } EventAudience;
typedef struct {
    EventPayload payload;
    EventAudience audience;
    int64_t target_id;
    NullableInt extra_user_id;
    ConnectionKey connection;
} DomainEvent;
typedef struct { DomainEvent *items; size_t count; } EventBatch;
typedef struct { int version; int64_t server_time; EventPayload payload; } ProtocolEvent;
/**
 * Giải phóng dữ liệu sở hữu trong payload và đặt toàn bộ event về 0.
 * @param value Event thuộc bên gọi hoặc NULL; gọi lại an toàn.
 */
void protocol_event_free(ProtocolEvent *value);
/**
 * Giải phóng payload từng sự kiện, mảng items và đặt batch về 0; không phát sự kiện.
 * @param value Batch thuộc bên gọi hoặc NULL; gọi lại an toàn.
 */
void event_batch_free(EventBatch *value);

#endif
