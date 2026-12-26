#include "protocol.h"
#include "validation_internal.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief Kiểm tra số nguyên không âm an toàn cho JavaScript.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @return true khi hợp lệ.
 */
static bool safe_nonnegative(int64_t n) {
    /*
     * Bước 1: Kiểm tra số không âm.
     * Bước 2: Kết hợp với trần NQ_MAX_SAFE_INTEGER để trả kết quả hợp lệ trên wire.
     */
    return n >= 0 && n <= NQ_MAX_SAFE_INTEGER;
}
/**
 * @brief Kiểm tra số nguyên dương an toàn cho JavaScript.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @return true khi hợp lệ.
 */
static bool safe_positive(int64_t n) {
    /*
     * Bước 1: Kiểm tra số lớn hơn 0.
     * Bước 2: Kết hợp với trần NQ_MAX_SAFE_INTEGER để trả kết quả hợp lệ trên wire.
     */
    return n > 0 && n <= NQ_MAX_SAFE_INTEGER;
}

/**
 * @brief Kiểm tra ID/action trong các buffer cố định của envelope, gồm NUL kết thúc.
 * @param[in] id Buffer request_id có NQ_MAX_REQUEST_ID_BYTES + 1 byte.
 * @param[in] action Buffer action_name có NQ_MAX_ACTION_BYTES + 1 byte.
 * @return true khi cả hai chuỗi đúng định dạng.
 */
static bool identifiers(const char *id, const char *action)
{
    /*
     * Bước 1: Tìm NUL trong giới hạn riêng của request_id và action để tránh đọc quá buffer.
     * Bước 2: Nếu cả hai kết thúc hợp lệ, kiểm tra tập ký tự của ID và action theo quy tắc giao thức.
     */
    const char *id_end = memchr(id, 0, NQ_MAX_REQUEST_ID_BYTES + 1);
    const char *action_end = memchr(action, 0, NQ_MAX_ACTION_BYTES + 1);
    return id_end != NULL && action_end != NULL
        && protocol_identifier_valid(id, (size_t)(id_end - id), false)
        && protocol_identifier_valid(action, (size_t)(action_end - action), true);
}

/**
 * @brief Đọc JSON, kiểm tra envelope và kiểu payload request; không kiểm tra quyền hoặc truy
 *   vấn DB.
 * @param[in] bytes Byte JSON UTF-8 được mượn, không gồm header frame.
 * @param[in] length Số byte JSON.
 * @param[out] out Request thuộc bên gọi; lỗi vẫn có thể giữ ID/action hợp lệ. Luôn gọi
 *   protocol_request_free.
 * @param[out] must_close Nhận true khi phải đóng kết nối; sai phiên bản có thể dựng response
 *   lỗi trước khi đóng.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK hoặc lỗi envelope/payload/action/phiên bản/kích thước theo protocol.
 */
AppErrorCode protocol_parse_request(const unsigned char *bytes, size_t length, ProtocolRequest *out,
                                    bool *must_close, AppError *error)
{
    /* Bước 1: Mặc định đóng kết nối; loại đầu vào rỗng/quá cỡ, NUL thô và BOM trước khi parse. */
    AppErrorCode code = APP_INVALID_ENVELOPE;
    json_t *root = NULL;
    if (must_close != NULL) *must_close = true;
    /* Giữ mã lỗi mặc định cho dữ liệu không đủ điều kiện phân tích. Mọi nhánh goto done cùng dọn cây JSON. */
    if (out == NULL || must_close == NULL || bytes == NULL || length == 0) goto done;
    if (length > NQ_MAX_FRAME_BYTES) { code = APP_PAYLOAD_TOO_LARGE; goto done; }
    /* Loại NUL và BOM trước khi đọc JSON để bộ giải mã hai phía hiểu cùng một dãy byte. */
    if (memchr(bytes, 0, length) != NULL) goto done;
    if (length >= 3 && bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf) goto done;
    /* Bước 2: Parse đúng một object JSON, từ chối key trùng và kiểm tra dữ liệu Unicode bên trong. */
    root = json_loadb((const char *)bytes, length, JSON_REJECT_DUPLICATES, NULL);
    if (!json_is_object(root) || !protocol_json_wire_valid(root)) goto done;

    /* Bước 3: Giữ ID/action hợp lệ để có thể ghép response lỗi; chưa cấp quyền cho request. */
    const json_t *id = json_object_get(root, "request_id"), *action = json_object_get(root, "action");
    /* Chỉ sao chép ID và action sau khi kiểm tra độ dài, tránh ghép phản hồi với định danh bị cắt. */
    if (!json_is_string(id) || !json_is_string(action)
        || !protocol_identifier_valid(json_string_value(id), json_string_length(id), false)
        || !protocol_identifier_valid(json_string_value(action), json_string_length(action), true)) goto done;
    memcpy(out->request_id, json_string_value(id), json_string_length(id) + 1);
    memcpy(out->action_name, json_string_value(action), json_string_length(action) + 1);
    out->action = protocol_action_parse((StringView){out->action_name, json_string_length(action)});
    *must_close = false;
    /* Bước 4: Kiểm tra phiên bản trước cấu trúc còn lại; sai phiên bản phải trả lỗi rồi đóng. */
    const json_t *version = json_object_get(root, "version"), *type = json_object_get(root, "type");
    if (!json_is_integer(version)) goto done;
    /* Phiên bản khác có mã lỗi riêng. Không diễn giải payload theo quy tắc của phiên bản hiện tại. */
    if (json_integer_value(version) != NQ_PROTOCOL_VERSION) {
        code = APP_UNSUPPORTED_VERSION;
        *must_close = true;
        goto done;
    }
    if (!json_is_string(type) || strcmp(json_string_value(type), "request") != 0
        || !json_is_object(json_object_get(root, "payload"))) goto done;
    out->version = NQ_PROTOCOL_VERSION;
    /* Bước 5: Nhận diện lệnh và kiểm tra kiểu payload; các lỗi này có thể trả response mà không đóng. */
    /* Tên action hợp lệ về cú pháp vẫn có thể chưa được hỗ trợ. Không chuyển yêu cầu đó vào handler. */
    if (out->action == ACTION_UNKNOWN) { code = APP_UNKNOWN_ACTION; goto done; }
    code = protocol_validate_request_payload(out->action, json_object_get(root, "payload"));
    if (code != APP_OK) goto done;
    /* Bước 6: Tăng tham chiếu payload để request còn dùng được sau khi giải phóng root. */
    out->payload = json_incref(json_object_get(root, "payload"));
done:
    /* Bước 7: Dọn cây JSON tạm ở mọi nhánh; caller vẫn phải free request đầu ra, kể cả khi lỗi. */
    json_decref(root);
    app_error_set(error, code);
    return code;
}

/**
 * @brief Tạo response thành công, giữ ID/action và sao chép độc lập cây JSON payload.
 * @param[in] request Request nguồn được mượn, có tên action đã biết.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[in] now Thời gian Unix UTC theo giây, trong miền số nguyên an toàn JavaScript.
 * @param[out] out Response thuộc bên gọi, giải phóng bằng protocol_response_free.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD hoặc APP_INTERNAL_ERROR; kích thước đầy đủ kiểm tra khi
 *   encode.
 */
AppErrorCode protocol_build_success(const ProtocolRequest *request, const json_t *payload,
                                    int64_t now, ProtocolResponse *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra request/out, thời gian, định danh, action đã biết và payload object hợp lệ trên
     * wire.
     * Bước 2: Deep copy payload để response sở hữu dữ liệu riêng; gán ok, server_time và sao chép
     * ID/action.
     * Bước 3: Cập nhật AppError ở nhãn done và trả mã kiểm tra hoặc cấp phát tương ứng.
     */
    AppErrorCode code = APP_INVALID_PAYLOAD;
    if (request == NULL || out == NULL || !safe_nonnegative(now)
        || !identifiers(request->request_id, request->action_name)
        || protocol_action_parse((StringView){request->action_name, strlen(request->action_name)}) == ACTION_UNKNOWN
        || !json_is_object(payload) || !protocol_json_wire_valid(payload)) goto done;
    json_t *copy = json_deep_copy(payload);
    /* Sao chép thất bại thì giữ quyền sở hữu payload ở bên gọi và không trả phản hồi dở. */
    if (copy == NULL) { code = APP_INTERNAL_ERROR; goto done; }
    *out = (ProtocolResponse){ .ok = true, .server_time = now, .payload = copy };
    memcpy(out->request_id, request->request_id, sizeof out->request_id);
    memcpy(out->action_name, request->action_name, sizeof out->action_name);
    code = APP_OK;
done:
    app_error_set(error, code);
    return code;
}

/**
 * @brief Tạo response lỗi; mã không nhận diện ánh xạ INTERNAL_ERROR, không có payload thành
 *   công.
 * @param[in] request Request có ID/action hợp lệ, kể cả action chưa biết.
 * @param[in] failure Lỗi khác APP_OK; message mượn chuỗi tĩnh đã làm sạch của service.
 * @param[in] now Thời gian Unix UTC theo giây, trong miền số nguyên an toàn JavaScript.
 * @param[out] out Response thuộc bên gọi; ANSWERS_CHANGED bắt buộc có answers_revision hợp
 *   lệ.
 * @param[out] error Mô tả lỗi của lời gọi build, có thể truyền NULL.
 * @return APP_OK hoặc APP_INVALID_PAYLOAD khi đầu vào sai.
 */
AppErrorCode protocol_build_error(const ProtocolRequest *request, const AppError *failure,
                                  int64_t now, ProtocolResponse *out, AppError *error)
{
    /* Bước 1: Chỉ tạo response khi có ID/action hợp lệ, thời gian an toàn và lỗi khác APP_OK. */
    AppErrorCode code = APP_INVALID_PAYLOAD;
    if (request == NULL || failure == NULL || out == NULL || failure->code == APP_OK
        || !safe_nonnegative(now) || !identifiers(request->request_id, request->action_name)) goto done;
    ProtocolResponse response = { .server_time = now, .error = *failure };
    /* Message thuộc chuỗi tĩnh của service; không giữ SQL/lỗi thư viện. */
    /* Bước 2: Chuẩn hóa mã/thông báo lỗi; chỉ giữ revision cho ANSWERS_CHANGED và kiểm tra giá trị. */
    /* Thay mã ngoài miền giao thức bằng lỗi nội bộ để client luôn nhận được mã đã định nghĩa. */
    if (failure->code < APP_UNSUPPORTED_VERSION || failure->code > APP_INTERNAL_ERROR) {
        app_error_set(&response.error, APP_INTERNAL_ERROR);
    }
    if (response.error.message == NULL) response.error.message = "Request failed";
    response.error.has_answers_revision = response.error.code == APP_ANSWERS_CHANGED && failure->has_answers_revision;
    /* Nếu thiếu revision mới, client không thể tải lại đúng trang nên không phát lỗi ANSWERS_CHANGED thiếu dữ kiện. */
    if (response.error.code == APP_ANSWERS_CHANGED
        && (!response.error.has_answers_revision || !safe_nonnegative(response.error.answers_revision))) goto done;
    /* Bước 3: Sao chép thông tin ghép request và chỉ bàn giao response sau khi kiểm tra thành công. */
    memcpy(response.request_id, request->request_id, sizeof response.request_id);
    memcpy(response.action_name, request->action_name, sizeof response.action_name);
    *out = response;
    code = APP_OK;
done:
    app_error_set(error, code);
    return code;
}

/**
 * @brief Đo và serialize một object JSON, không cấp buffer đầu ra khi vượt giới hạn frame.
 * @param[in] root Object JSON được mượn.
 * @param[out] out Byte JSON thuộc bên gọi, giải phóng bằng owned_bytes_free.
 * @return APP_OK hoặc lỗi dữ liệu, kích thước hay bộ nhớ.
 */
static AppErrorCode dump_json(const json_t *root, OwnedBytes *out)
{
    /*
     * Bước 1: Kiểm tra object đầu vào và đo số byte JSON compact; từ chối rỗng hoặc vượt giới hạn
     * frame.
     * Bước 2: Cấp phát đúng số byte, serialize lại vào buffer và free nếu số byte ghi không khớp.
     * Bước 3: Chỉ bàn giao OwnedBytes khi hoàn tất, trả APP_OK để caller tiếp tục đóng frame.
     */
    if (out == NULL || !json_is_object(root) || !protocol_json_wire_valid(root)) return APP_INVALID_PAYLOAD;
    size_t length = json_dumpb(root, NULL, 0, JSON_COMPACT);
    /* Kết quả đo bằng 0 là lỗi tuần tự hóa. Kết quả quá lớn phải bị chặn trước khi cấp phát. */
    if (length == 0) return APP_INTERNAL_ERROR;
    if (length > NQ_MAX_FRAME_BYTES) return APP_PAYLOAD_TOO_LARGE;
    unsigned char *bytes = malloc(length);
    if (bytes == NULL) return APP_INTERNAL_ERROR;
    /* Nếu số byte thực ghi khác lần đo, bỏ bộ đệm để không gửi JSON bị cắt. */
    if (json_dumpb(root, (char *)bytes, length, JSON_COMPACT) != length) { free(bytes); return APP_INTERNAL_ERROR; }
    *out = (OwnedBytes){bytes, length};
    return APP_OK;
}

/**
 * @brief Serialize response thành JSON UTF-8 và kiểm tra giới hạn toàn envelope.
 * @param[in] response Response nguồn được mượn, chỉ có nhánh success hoặc error tương ứng.
 * @param[out] out Ô của bên gọi nhận mảng byte có vùng nhớ riêng và độ dài thực khi thao tác
 *   có kết quả.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD, APP_PAYLOAD_TOO_LARGE hoặc APP_INTERNAL_ERROR.
 */
AppErrorCode protocol_response_encode(const ProtocolResponse *response, OwnedBytes *out, AppError *error)
{
    /* Bước 1: Kiểm tra response trước khi tạo cây JSON tạm. */
    AppErrorCode code = APP_INVALID_PAYLOAD;
    json_t *root = NULL, *details = NULL, *failure = NULL;
    if (response == NULL || out == NULL || !safe_nonnegative(response->server_time)
        || !identifiers(response->request_id, response->action_name)) goto done;
    /* Bước 2: Tạo envelope dùng chung, giữ request_id/action để client ghép phản hồi. */
    root = json_pack("{s:i,s:s,s:s,s:s,s:b,s:I}", "version", NQ_PROTOCOL_VERSION, "type", "response",
        "request_id", response->request_id, "action", response->action_name,
        "ok", response->ok, "server_time", (json_int_t)response->server_time);
    if (root == NULL) { code = APP_INTERNAL_ERROR; goto done; }
    /* Bước 3: Chọn đúng một nhánh: success chỉ có payload, error chỉ có code/message/details. */
    if (response->ok) {
        /* Phản hồi thành công phải khớp loại thao tác và không được đồng thời mang lỗi. */
        if (response->error.code != APP_OK || !json_is_object(response->payload)
            || protocol_action_parse((StringView){response->action_name, strlen(response->action_name)}) == ACTION_UNKNOWN) goto done;
        if (json_object_set(root, "payload", response->payload) != 0) { code = APP_INTERNAL_ERROR; goto done; }
    } else {
        /* Không gửi lẫn payload thành công với chi tiết lỗi trong cùng phản hồi. */
        if (response->payload != NULL || response->error.code == APP_OK) goto done;
        details = json_object();
        if (details == NULL) { code = APP_INTERNAL_ERROR; goto done; }
        if (response->error.code == APP_ANSWERS_CHANGED) {
            /* Chỉ đưa revision hợp lệ vào details để client có thể bắt đầu lại việc đọc đáp án. */
            if (!response->error.has_answers_revision || !safe_nonnegative(response->error.answers_revision)) goto done;
            if (json_object_set_new(details, "answers_revision", json_integer(response->error.answers_revision)) != 0) {
                code = APP_INTERNAL_ERROR; goto done;
            }
        }
        const char *message = response->error.message != NULL ? response->error.message : "Request failed";
        failure = json_pack("{s:s,s:s,s:O}", "code", app_error_code_string(response->error.code),
                            "message", message, "details", details);
        if (failure == NULL || json_object_set(root, "error", failure) != 0) { code = APP_INTERNAL_ERROR; goto done; }
    }
    /* Bước 4: Đo toàn envelope và serialize; vượt 1 MiB thì không bàn giao buffer đầu ra. */
    code = dump_json(root, out);
done:
    /* Bước 5: Dọn các tham chiếu JSON tạm; response nguồn vẫn thuộc caller. */
    json_decref(failure);
    json_decref(details);
    json_decref(root);
    app_error_set(error, code);
    return code;
}

/**
 * @brief Chuyển kết quả đã có sang wire DTO cho event, không tính điểm hoặc đọc DB.
 * @param[in] result Kết quả được mượn, khác NULL.
 * @return Object JSON thuộc bên gọi; NULL khi dữ liệu sai hoặc tạo JSON thất bại.
 */
json_t *protocol_result_json(const Result *result)
{
    /* Bước 1: Kiểm tra miền số, enum và số câu đúng; hàm chỉ chuyển DTO, không tính điểm. */
    if (!safe_positive(result->exam_id) || !safe_positive(result->user_id)
        || !safe_nonnegative(result->started_at) || !safe_nonnegative(result->submitted_at)
        || !safe_positive(result->question_count) || !safe_nonnegative(result->correct_count)
        || result->correct_count > result->question_count || result->submit_reason < SUBMIT_MANUAL
        || result->submit_reason > SUBMIT_ROOM_CLOSED || (result->mode != MODE_ROOM && result->mode != MODE_PRACTICE)) return NULL;
    /* Bước 2: Thi phòng phải có room_code; luyện tập phải dùng null thay cho chuỗi. */
    json_t *room = NULL;
    if (result->mode == MODE_ROOM) {
        if (result->room_code.data == NULL || result->room_code.length == 0
            || memchr(result->room_code.data, 0, result->room_code.length) != NULL) return NULL;
        room = json_stringn(result->room_code.data, result->room_code.length);
    } else {
        if (result->room_code.data != NULL || result->room_code.length != 0) return NULL;
        room = json_null();
    }
    if (room == NULL) return NULL;
    /* Bước 3: Dựng đủ trường Result trên dây, rồi nhả tham chiếu room tạm. */
    static const char *const reasons[] = {NULL, "manual", "timeout", "room_closed"};
    json_t *value = json_pack("{s:I,s:I,s:s,s:O,s:I,s:I,s:s,s:I,s:I}",
        "exam_id", (json_int_t)result->exam_id, "user_id", (json_int_t)result->user_id,
        "mode", result->mode == MODE_ROOM ? "room" : "practice", "room_code", room,
        "started_at", (json_int_t)result->started_at, "submitted_at", (json_int_t)result->submitted_at,
        "submit_reason", reasons[result->submit_reason], "correct_count", (json_int_t)result->correct_count,
        "question_count", (json_int_t)result->question_count);
    json_decref(room);
    return value;
}

/**
 * @brief Chuyển payload sự kiện nội bộ sang JSON và tên sự kiện trên dây.
 * @param[in] event Event được mượn, khác NULL.
 * @param[in] name Nhận chuỗi tên tĩnh nếu xác định được; bên gọi khởi tạo NULL.
 * @return Object JSON thuộc bên gọi, hoặc NULL khi không thể tạo payload.
 */
static json_t *event_json(const EventPayload *event, const char **name)
{
    /* Bước 1: Chọn nhánh theo loại event; không đưa audience/target_id nội bộ lên mạng. */
    const EventPayload *e = event;
    /* Bước 2: Trong từng nhánh, kiểm tra trường bắt buộc rồi tạo object JSON tương ứng.
     * Riêng ATTEMPT_SUBMITTED dùng result_json để chuyển cả DTO kết quả. */
    switch (e->type) {
    case EVENT_ROOM_LIST_UPDATED: *name = "ROOM_LIST_UPDATED"; return json_object();
    case EVENT_ROOM_UPDATED:
        if (!safe_positive(e->data.room_updated.exam_id)) break;
        *name = "ROOM_UPDATED";
        return json_pack("{s:I}", "exam_id", (json_int_t)e->data.room_updated.exam_id);
    case EVENT_EXAM_STARTED:
        if (!safe_positive(e->data.exam_started.exam_id) || !safe_nonnegative(e->data.exam_started.started_at)
            || !safe_nonnegative(e->data.exam_started.deadline_at)) break;
        *name = "EXAM_STARTED";
        return json_pack("{s:I,s:I,s:I}", "exam_id", (json_int_t)e->data.exam_started.exam_id,
            "started_at", (json_int_t)e->data.exam_started.started_at, "deadline_at", (json_int_t)e->data.exam_started.deadline_at);
    case EVENT_SECTION_CHANGED:
        if (!safe_positive(e->data.section_changed.exam_id) || !safe_positive(e->data.section_changed.section_position)
            || !safe_nonnegative(e->data.section_changed.section_started_at) || !safe_nonnegative(e->data.section_changed.section_deadline_at)) break;
        *name = "SECTION_CHANGED";
        return json_pack("{s:I,s:I,s:I,s:I}", "exam_id", (json_int_t)e->data.section_changed.exam_id,
            "section_position", (json_int_t)e->data.section_changed.section_position,
            "section_started_at", (json_int_t)e->data.section_changed.section_started_at,
            "section_deadline_at", (json_int_t)e->data.section_changed.section_deadline_at);
    case EVENT_ATTEMPT_UPDATED:
        if (!safe_positive(e->data.attempt_updated.exam_id) || !safe_nonnegative(e->data.attempt_updated.answers_revision)) break;
        *name = "ATTEMPT_UPDATED";
        return json_pack("{s:I,s:I}", "exam_id", (json_int_t)e->data.attempt_updated.exam_id,
                         "answers_revision", (json_int_t)e->data.attempt_updated.answers_revision);
    case EVENT_ATTEMPT_SUBMITTED: {
        json_t *result = protocol_result_json(&e->data.attempt_submitted);
        if (result == NULL) break;
        *name = "ATTEMPT_SUBMITTED";
        json_t *payload = json_pack("{s:O}", "result", result);
        json_decref(result);
        return payload;
    }
    case EVENT_EXAM_CLOSED: {
        static const char *const reasons[] = {"timeout", "room_closed", "practice_submitted"};
        if (!safe_positive(e->data.exam_closed.exam_id) || !safe_nonnegative(e->data.exam_closed.closed_at)
            || (unsigned)e->data.exam_closed.reason >= 3) break;
        *name = "EXAM_CLOSED";
        return json_pack("{s:I,s:I,s:s}", "exam_id", (json_int_t)e->data.exam_closed.exam_id,
            "closed_at", (json_int_t)e->data.exam_closed.closed_at, "reason", reasons[e->data.exam_closed.reason]);
    }
    case EVENT_SESSION_ENDED: {
        static const char *const reasons[] = {"expired", "revoked", "replaced"};
        if ((unsigned)e->data.session_ended.reason >= 3) break;
        *name = "SESSION_ENDED";
        return json_pack("{s:s}", "reason", reasons[e->data.session_ended.reason]);
    }
    default: break;
    }
    /* Bước 3: Loại event hoặc dữ liệu không hợp lệ không tạo ra payload để gửi. */
    return NULL;
}

/**
 * @brief Serialize event thành JSON UTF-8; không thêm request_id/action hoặc thông tin người
 *   nhận nội bộ.
 * @param[in] event Event nguồn được mượn, phiên bản và kiểu sự kiện phải hợp lệ.
 * @param[out] out Ô của bên gọi nhận mảng byte có vùng nhớ riêng và độ dài thực khi thao tác
 *   có kết quả.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD, APP_PAYLOAD_TOO_LARGE hoặc APP_INTERNAL_ERROR.
 */
AppErrorCode protocol_event_encode(const ProtocolEvent *event, OwnedBytes *out, AppError *error)
{
    /* Bước 1: Kiểm tra phiên bản/thời gian và chuyển payload nội bộ sang tên + dữ liệu wire. */
    AppErrorCode code = APP_INVALID_PAYLOAD;
    json_t *payload = NULL, *root = NULL;
    const char *name = NULL;
    /* Bỏ sự kiện sai phiên bản hoặc thời gian trước khi tạo JSON để tránh phát dữ liệu không hợp lệ. */
    if (event == NULL || out == NULL || event->version != NQ_PROTOCOL_VERSION || !safe_nonnegative(event->server_time)) goto done;
    payload = event_json(&event->payload, &name);
    if (payload == NULL) { if (name != NULL) code = APP_INTERNAL_ERROR; goto done; }
    /* Bước 2: Tạo envelope event; không thêm request_id/action/ok như response. */
    root = json_pack("{s:i,s:s,s:s,s:I,s:O}", "version", NQ_PROTOCOL_VERSION, "type", "event",
                     "event", name, "server_time", (json_int_t)event->server_time, "payload", payload);
    /* Bước 3: Serialize và kiểm tra giới hạn byte của toàn message. */
    code = root != NULL ? dump_json(root, out) : APP_INTERNAL_ERROR;
done:
    /* Bước 4: Giải phóng JSON tạm; buffer thành công thuộc caller. */
    json_decref(payload);
    json_decref(root);
    app_error_set(error, code);
    return code;
}

/**
 * @brief Tạo event độc lập với dữ liệu nguồn và kiểm tra khả năng encode.
 * @param[in] payload Event nguồn được mượn; trường sở hữu bộ nhớ được sao chép.
 * @param[in] now Thời gian Unix UTC theo giây, trong miền số nguyên an toàn JavaScript.
 * @param[out] out Event thuộc bên gọi, giải phóng bằng protocol_event_free.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK, APP_INVALID_PAYLOAD, APP_PAYLOAD_TOO_LARGE hoặc APP_INTERNAL_ERROR.
 */
AppErrorCode protocol_build_event(const EventPayload *payload, int64_t now, ProtocolEvent *out, AppError *error)
{
    /* Bước 1: Kiểm tra đầu vào và tạo bản sao tạm; chưa chuyển quyền sở hữu con trỏ nguồn. */
    AppErrorCode code = APP_INVALID_PAYLOAD;
    if (payload == NULL || out == NULL || !safe_nonnegative(now)) goto done;
    ProtocolEvent event = {.version = NQ_PROTOCOL_VERSION, .server_time = now, .payload = *payload};
    /* Bước 2: Thử encode để kiểm tra dữ liệu/kích thước trước khi sao chép bộ nhớ sở hữu. */
    OwnedBytes check = {0};
    code = protocol_event_encode(&event, &check, error);
    owned_bytes_free(&check);
    if (code != APP_OK) goto done;
    /* Bước 3: Sao chép riêng room_code trong Result để event mới không phụ thuộc dữ liệu nguồn. */
    if (payload->type == EVENT_ATTEMPT_SUBMITTED) {
        const OwnedString *room = &payload->data.attempt_submitted.room_code;
        event.payload.data.attempt_submitted.room_code = (OwnedString){0};
        if (room->data != NULL) {
            char *copy = malloc(room->length + 1);
            if (copy == NULL) { code = APP_INTERNAL_ERROR; goto done; }
            memcpy(copy, room->data, room->length);
            copy[room->length] = 0;
            event.payload.data.attempt_submitted.room_code = (OwnedString){copy, room->length};
        }
    }
    /* Bước 4: Bàn giao event hợp lệ và độc lập; caller giải phóng bằng protocol_event_free. */
    *out = event;
done:
    app_error_set(error, code);
    return code;
}
