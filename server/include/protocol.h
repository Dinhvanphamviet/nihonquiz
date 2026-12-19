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
/**
 * Đổi action nội bộ sang tên lệnh trên dây.
 * @param action Giá trị action cần tra cứu.
 * @return Chuỗi tĩnh không được giải phóng; NULL khi action không được nhận diện.
 */
const char *protocol_action_string(ProtocolAction action);
/**
 * Nhận diện tên action theo đúng số byte, phân biệt hoa/thường.
 * @param action Chuỗi được mượn, không cần NUL kết thúc.
 * @return Action tương ứng hoặc ACTION_UNKNOWN khi không nhận diện được.
 */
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

/** Giải phóng payload và đặt request về 0. @param value Request thuộc bên gọi hoặc NULL; gọi lại an toàn. */
void protocol_request_free(ProtocolRequest *value);
/** Giải phóng payload và đặt response về 0. @param value Response thuộc bên gọi hoặc NULL; không giải phóng message tĩnh. */
void protocol_response_free(ProtocolResponse *value);

typedef struct FrameDecoder FrameDecoder;
/**
 * Nhận một payload hoàn chỉnh; byte chỉ được mượn trong thời gian callback.
 * @param bytes Byte payload chưa có header.
 * @param length Số byte payload.
 * @param context Ngữ cảnh do bên gọi decoder cung cấp, có thể là NULL.
 * @return APP_OK để nhận tiếp; mã khác làm decoder ngừng. Không hủy/feed lại decoder trong callback.
 */
typedef AppErrorCode (*FrameConsumer)(const unsigned char *bytes, size_t length, void *context);
/**
 * Tạo decoder riêng cho một kết nối.
 * @param out Decoder thuộc bên gọi, hủy bằng frame_decoder_destroy.
 * @return APP_OK, APP_INVALID_PAYLOAD khi out là NULL, hoặc APP_INTERNAL_ERROR khi hết bộ nhớ.
 */
AppErrorCode frame_decoder_create(FrameDecoder **out);
/**
 * Tách frame theo thứ tự nhận và giữ phần header/payload chưa đủ.
 * @param decoder Decoder đang hoạt động, chưa gặp lỗi frame/callback.
 * @param bytes Byte đầu vào được mượn; có thể là NULL nếu length bằng 0.
 * @param length Số byte đầu vào.
 * @param consumer Callback đồng bộ nhận từng payload hoàn chỉnh.
 * @param consumer_context Ngữ cảnh chuyển nguyên vẹn cho callback, có thể là NULL.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK kể cả khi còn frame dở; lỗi tham số/trạng thái/kích thước/bộ nhớ hoặc mã lỗi callback.
 */
AppErrorCode frame_decoder_feed(FrameDecoder *decoder, const unsigned char *bytes, size_t length,
                               FrameConsumer consumer, void *consumer_context, AppError *error);
/** Hủy decoder và frame dở, đặt con trỏ về NULL. @param decoder Con trỏ decoder hoặc NULL. */
void frame_decoder_destroy(FrameDecoder **decoder);
/**
 * Kiểm tra có byte header/payload chưa hoàn tất để tầng mạng quản lý timeout/EOF.
 * @param decoder Decoder cần kiểm tra, có thể là NULL.
 * @return true khi còn frame dở, false khi không có hoặc decoder là NULL.
 */
bool frame_decoder_has_pending(const FrameDecoder *decoder);
/**
 * Thêm header độ dài big-endian 4 byte trước payload; không parse JSON hoặc gửi socket.
 * @param payload Byte payload được mượn.
 * @param length Số byte payload, trong khoảng 1 đến NQ_MAX_FRAME_BYTES.
 * @param out Buffer frame thuộc bên gọi, giải phóng bằng owned_bytes_free.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD, APP_PAYLOAD_TOO_LARGE hoặc APP_INTERNAL_ERROR.
 */
AppErrorCode frame_encode(const unsigned char *payload, size_t length, OwnedBytes *out, AppError *error);

/**
 * Đọc JSON, kiểm tra envelope và kiểu payload request; không kiểm tra quyền hoặc truy vấn DB.
 * @param bytes Byte JSON UTF-8 được mượn, không gồm header frame.
 * @param length Số byte JSON.
 * @param out Request thuộc bên gọi; lỗi vẫn có thể giữ ID/action hợp lệ. Luôn gọi protocol_request_free.
 * @param must_close Nhận true khi phải đóng kết nối; sai phiên bản có thể dựng response lỗi trước khi đóng.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK hoặc lỗi envelope/payload/action/phiên bản/kích thước theo protocol.
 */
AppErrorCode protocol_parse_request(const unsigned char *bytes, size_t length, ProtocolRequest *out,
                                    bool *must_close, AppError *error);
/**
 * Tạo response thành công, giữ ID/action và sao chép độc lập cây JSON payload.
 * @param request Request nguồn được mượn, có tên action đã biết.
 * @param borrowed_payload Object JSON được mượn; kiểm tra nghiệp vụ/DTO do handler phụ trách.
 * @param now Thời gian Unix UTC theo giây, trong miền số nguyên an toàn JavaScript.
 * @param out Response thuộc bên gọi, giải phóng bằng protocol_response_free.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD hoặc APP_INTERNAL_ERROR; kích thước đầy đủ kiểm tra khi encode.
 */
AppErrorCode protocol_build_success(const ProtocolRequest *request, const json_t *borrowed_payload,
                                    int64_t now, ProtocolResponse *out, AppError *error);
/**
 * Tạo response lỗi; mã không nhận diện ánh xạ INTERNAL_ERROR, không có payload thành công.
 * @param request Request có ID/action hợp lệ, kể cả action chưa biết.
 * @param failure Lỗi khác APP_OK; message mượn chuỗi tĩnh đã làm sạch của service.
 * @param now Thời gian Unix UTC theo giây, trong miền số nguyên an toàn JavaScript.
 * @param out Response thuộc bên gọi; ANSWERS_CHANGED bắt buộc có answers_revision hợp lệ.
 * @param error Mô tả lỗi của lời gọi build, có thể truyền NULL.
 * @return APP_OK hoặc APP_INVALID_PAYLOAD khi đầu vào sai.
 */
AppErrorCode protocol_build_error(const ProtocolRequest *request, const AppError *failure,
                                  int64_t now, ProtocolResponse *out, AppError *error);
/**
 * Tạo event độc lập với dữ liệu nguồn và kiểm tra khả năng encode.
 * @param payload Event nguồn được mượn; trường sở hữu bộ nhớ được sao chép.
 * @param now Thời gian Unix UTC theo giây, trong miền số nguyên an toàn JavaScript.
 * @param out Event thuộc bên gọi, giải phóng bằng protocol_event_free.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD, APP_PAYLOAD_TOO_LARGE hoặc APP_INTERNAL_ERROR.
 */
AppErrorCode protocol_build_event(const EventPayload *payload, int64_t now, ProtocolEvent *out, AppError *error);

/**
 * Serialize response thành JSON UTF-8 và kiểm tra giới hạn toàn envelope.
 * @param response Response nguồn được mượn, chỉ có nhánh success hoặc error tương ứng.
 * @param out_json Byte JSON thuộc bên gọi, không có NUL/header; giải phóng bằng owned_bytes_free.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD, APP_PAYLOAD_TOO_LARGE hoặc APP_INTERNAL_ERROR.
 */
AppErrorCode protocol_response_encode(const ProtocolResponse *response, OwnedBytes *out_json, AppError *error);
/**
 * Serialize event thành JSON UTF-8; không thêm request_id/action hoặc thông tin người nhận nội bộ.
 * @param event Event nguồn được mượn, phiên bản và kiểu sự kiện phải hợp lệ.
 * @param out_json Byte JSON thuộc bên gọi, không có NUL/header; giải phóng bằng owned_bytes_free.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD, APP_PAYLOAD_TOO_LARGE hoặc APP_INTERNAL_ERROR.
 */
AppErrorCode protocol_event_encode(const ProtocolEvent *event, OwnedBytes *out_json, AppError *error);

/**
 * Chữ ký callback chung để router gọi handler; không phải phần triển khai nghiệp vụ.
 * @param services Context dịch vụ được mượn.
 * @param context Danh tính/trạng thái kết nối do server cung cấp, được mượn.
 * @param request Request đã parse, được mượn trong lời gọi.
 * @param now Thời gian Unix UTC theo giây.
 * @param out Response thuộc bên gọi, khởi tạo rỗng trước lời gọi.
 * @param events Batch sự kiện thuộc bên gọi; chỉ trả sự kiện sau commit thành công.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK hoặc mã lỗi xử lý theo contract của từng handler.
 */
/** Encode a result DTO without querying SQLite. Caller owns the returned JSON. */
json_t *protocol_result_json(const Result *);

typedef AppErrorCode (*ProtocolHandler)(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error);
/** Handler của Việt: sáu action tài khoản đã triển khai T07; các action còn lại ở T10/T11/T15. */
#define NQ_VIET_HANDLERS(X) \
    X(register) X(login) X(resume_session) X(logout) X(get_profile) X(update_profile) \
    X(start_practice) X(list_my_exams) \
    X(get_exam_answers) X(get_history)
#define NQ_HANDLER_DECL(name) AppErrorCode handle_##name(ServiceContext *, const RequestContext *, \
    const ProtocolRequest *, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *);
NQ_VIET_HANDLERS(NQ_HANDLER_DECL)
#undef NQ_HANDLER_DECL

/**
 * Kiểm tra số nguyên và khoảng giới hạn đều nằm trong miền số an toàn JavaScript.
 * @param value Giá trị cần kiểm tra.
 * @param min Cận dưới bao gồm.
 * @param max Cận trên bao gồm, không nhỏ hơn min.
 * @return APP_OK khi hợp lệ, APP_INVALID_PAYLOAD khi ngoài khoảng hoặc cận sai.
 */
AppErrorCode validate_safe_integer(int64_t value, int64_t min, int64_t max);
/**
 * Kiểm tra kiểu/trường payload JSON đã decode, không serialize/parse lại hoặc cấp phát.
 * @param action Lệnh cần kiểm tra; không quyết định quyền hoặc dữ liệu DB.
 * @param payload Cây JSON mượn. Caller kiểm tra UTF-8/NUL, số hữu hạn và giới hạn frame trước lời gọi.
 * @return APP_OK, INVALID_PAYLOAD hoặc UNKNOWN_ACTION. Không thay đổi payload.
 */
AppErrorCode protocol_validate_request_payload(ProtocolAction action, const json_t *payload);
/**
 * Đọc trường số nguyên JSON, không ép chuỗi, boolean hoặc số thực thành số nguyên.
 * @param object Object JSON được mượn.
 * @param field Tên trường cần đọc.
 * @param required true nếu trường bắt buộc; null không được coi là bỏ qua.
 * @param min Cận dưới cho phép, trong miền số an toàn JavaScript.
 * @param max Cận trên cho phép, không nhỏ hơn min.
 * @param present Nhận true khi đọc được giá trị hợp lệ; false khi bỏ qua hoặc lỗi.
 * @param out Nhận giá trị đã kiểm tra; đặt về 0 khi bỏ qua hoặc lỗi.
 * @return APP_OK khi hợp lệ hoặc trường tùy chọn không có; APP_INVALID_PAYLOAD khi dữ liệu/tham số sai.
 */
AppErrorCode protocol_read_integer(const json_t *object, const char *field, bool required,
                                   int64_t min, int64_t max, bool *present, int64_t *out);
/**
 * Kiểm tra phân trang offset và áp mặc định limit=20, offset=0 khi trường bị bỏ qua.
 * @param input Dữ liệu phân trang được mượn; cờ has_limit/has_offset cho biết trường đã được gửi.
 * @param out Phân trang đã chuẩn hóa; đặt về 0 khi lỗi. Limit trong 1..100, offset không âm và an toàn.
 * @return APP_OK hoặc APP_INVALID_PAYLOAD khi dữ liệu/tham số sai.
 */
AppErrorCode validate_pagination(const PaginationInput *input, Pagination *out);
/**
 * Kiểm tra phân trang cursor và áp giá trị mặc định khi trường bị bỏ qua.
 * @param has_cursor true khi request có gửi cursor.
 * @param cursor Cursor không âm; bỏ qua khi has_cursor=false.
 * @param has_limit true khi request có gửi limit.
 * @param limit Số mục yêu cầu; bỏ qua khi has_limit=false.
 * @param default_limit Limit mặc định, trong 1..maximum_limit.
 * @param maximum_limit Limit tối đa, là số nguyên dương an toàn JavaScript.
 * @param out_cursor Nhận cursor đã kiểm tra, mặc định 0; đặt về 0 khi lỗi.
 * @param out_limit Nhận limit đã kiểm tra; đặt về 0 khi lỗi.
 * @return APP_OK hoặc APP_INVALID_PAYLOAD khi dữ liệu/tham số sai.
 */
AppErrorCode validate_cursor_page(bool has_cursor, int64_t cursor, bool has_limit, int64_t limit,
                                  int64_t default_limit, int64_t maximum_limit,
                                  int64_t *out_cursor, int64_t *out_limit);
#endif
