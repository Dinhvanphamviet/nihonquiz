/*
 * Tệp: protocol.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: Định nghĩa action, envelope, giới hạn giao thức và API codec/kiểm tra dữ liệu.
 * Khai báo handler của Việt để router của Quân tích hợp với tầng mạng.
 */

#ifndef NIHONQUIZ_PROTOCOL_H
#define NIHONQUIZ_PROTOCOL_H
#include <jansson.h>
#include "events.h"

#define NQ_PROTOCOL_VERSION 1
#define NQ_MAX_FRAME_BYTES 1048576u
#define NQ_MAX_SEND_QUEUE_BYTES 4194304u
#define NQ_REQUEST_TIMEOUT_SECONDS 15
#define NQ_HEARTBEAT_SECONDS 20
#define NQ_IDLE_TIMEOUT_SECONDS 60
#define NQ_MAX_REQUEST_ID_BYTES 64u
#define NQ_MAX_ACTION_BYTES 64u

#define NQ_ACTIONS(X) \
    X(HELLO) X(PING) X(REGISTER) X(LOGIN) X(RESUME_SESSION) X(LOGOUT) \
    X(GET_PROFILE) X(UPDATE_PROFILE) X(LIST_TOPICS) X(LIST_QUESTION_TYPES) \
    X(CREATE_ROOM) X(LIST_ROOMS) X(JOIN_ROOM) X(GET_ROOM) X(LIST_ROOM_MEMBERS) \
    X(LEAVE_ROOM) X(START_ROOM) X(CLOSE_ROOM) X(GET_ROOM_RESULTS) X(START_PRACTICE) \
    X(LIST_MY_EXAMS) X(GET_EXAM) X(GET_EXAM_ANSWERS) X(GET_EXAM_SECTION) \
    X(GET_ASSET) X(UPDATE_ANSWER) X(CLEAR_ANSWER) X(SUBMIT_EXAM) X(GET_HISTORY) \
    X(BANK_LIST_TOPICS) X(BANK_CREATE_TOPIC) X(BANK_UPDATE_TOPIC) X(BANK_GET_TYPE_CATALOG) \
    X(BANK_LIST_GROUPS) X(BANK_GET_GROUP) X(BANK_CREATE_GROUP) X(BANK_UPDATE_GROUP) \
    X(BANK_SET_GROUP_ACTIVE) X(BANK_LIST_ASSETS) X(BANK_GET_ASSET_CHUNK) \
    X(BANK_UPLOAD_BEGIN) X(BANK_UPLOAD_CHUNK) X(BANK_UPLOAD_FINISH) X(BANK_UPLOAD_ABORT)
typedef enum {
    ACTION_UNKNOWN,
#define NQ_ACTION_ENUM(name) ACTION_##name,
    NQ_ACTIONS(NQ_ACTION_ENUM)
#undef NQ_ACTION_ENUM
} ProtocolAction;
const char *protocol_action_string(ProtocolAction action);
ProtocolAction protocol_action_parse(StringView action);

typedef struct {
    int version;
    char request_id[NQ_MAX_REQUEST_ID_BYTES + 1];
    char action_name[NQ_MAX_ACTION_BYTES + 1];
    ProtocolAction action;
    json_t *payload;
} ProtocolRequest;
typedef struct {
    char request_id[NQ_MAX_REQUEST_ID_BYTES + 1];
    char action_name[NQ_MAX_ACTION_BYTES + 1];
    bool ok; int64_t server_time;
    json_t *payload;
    AppError error;
} ProtocolResponse;

void protocol_request_free(ProtocolRequest *value);
void protocol_response_free(ProtocolResponse *value);

typedef struct FrameDecoder FrameDecoder;
typedef AppErrorCode (*FrameConsumer)(const unsigned char *, size_t, void *);
AppErrorCode frame_decoder_create(FrameDecoder **out);
AppErrorCode frame_decoder_feed(FrameDecoder *, const unsigned char *, size_t,
                               FrameConsumer, void *consumer_context, AppError *);
void frame_decoder_destroy(FrameDecoder **decoder);
AppErrorCode frame_encode(const unsigned char *payload, size_t length, OwnedBytes *out, AppError *);

AppErrorCode protocol_parse_request(const unsigned char *, size_t, ProtocolRequest *out,
                                    bool *must_close, AppError *);
AppErrorCode protocol_build_success(const ProtocolRequest *, const json_t *borrowed_payload,
                                    int64_t now, ProtocolResponse *out, AppError *);
AppErrorCode protocol_build_error(const ProtocolRequest *, const AppError *,
                                  int64_t now, ProtocolResponse *out, AppError *);
AppErrorCode protocol_build_event(const EventPayload *, int64_t now, ProtocolEvent *out, AppError *);

AppErrorCode protocol_response_encode(const ProtocolResponse *, OwnedBytes *out_json, AppError *);
AppErrorCode protocol_event_encode(const ProtocolEvent *, OwnedBytes *out_json, AppError *);

typedef AppErrorCode (*ProtocolHandler)(ServiceContext *, const RequestContext *,
    const ProtocolRequest *, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *);
#define NQ_VIET_HANDLERS(X) \
    X(register) X(login) X(resume_session) X(logout) X(get_profile) X(update_profile) \
    X(start_practice) X(list_my_exams) \
    X(get_exam_answers) X(get_history)
#define NQ_HANDLER_DECL(name) AppErrorCode handle_##name(ServiceContext *, const RequestContext *, \
    const ProtocolRequest *, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *);
NQ_VIET_HANDLERS(NQ_HANDLER_DECL)
#undef NQ_HANDLER_DECL

AppErrorCode validate_safe_integer(int64_t value, int64_t min, int64_t max);
AppErrorCode protocol_read_integer(const json_t *object, const char *field, bool required,
                                   int64_t min, int64_t max, bool *present, int64_t *out);
AppErrorCode validate_pagination(const PaginationInput *, Pagination *out);
AppErrorCode validate_cursor_page(bool has_cursor, int64_t cursor, bool has_limit, int64_t limit,
                                  int64_t default_limit, int64_t maximum_limit,
                                  int64_t *out_cursor, int64_t *out_limit);
#endif
