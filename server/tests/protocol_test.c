#include "protocol.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { size_t count; const unsigned char *expected; size_t length; } Frames;
/**
 * @brief Tính hoặc chuyển <code>collect</code> dùng trong protocol_test.
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode collect(const unsigned char *bytes, size_t length, void *context)
{
    Frames *frames = context;
    assert(length == frames->length && memcmp(bytes, frames->expected, length) == 0);
    frames->count++;
    return APP_OK;
}
/**
 * @brief Tính hoặc chuyển <code>reject</code> khung bản tin dùng trong protocol_test.
 * @param[in] bytes Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] length Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] context Tham số chung của giao diện. Hàm này bỏ qua.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode reject_frame(const unsigned char *bytes, size_t length, void *context)
{
    (void)bytes; (void)length; (void)context;
    return APP_INVALID_ENVELOPE;
}

/**
 * @brief Kiểm chứng <code>frames</code> bằng dữ liệu thử.
 */
static void test_frames(void)
{
    const unsigned char payload[] = "{\"text\":\"日本語😀\"}";
    OwnedBytes frame = {0}; AppError error = {0}; FrameDecoder *decoder = NULL;
    assert(frame_encode(payload, sizeof payload - 1, &frame, &error) == APP_OK);
    assert(frame.length == sizeof payload - 1 + 4 && frame.data[3] == sizeof payload - 1);
    assert(frame_decoder_create(&decoder) == APP_OK);
    Frames frames = {0, payload, sizeof payload - 1};
    for (size_t i = 0; i < frame.length; ++i) {
        assert(frame_decoder_feed(decoder, frame.data + i, 1, collect, &frames, &error) == APP_OK);
        assert(frame_decoder_has_pending(decoder) == (i + 1 < frame.length));
    }
    assert(frames.count == 1);
    unsigned char *joined = malloc(frame.length * 2 + 2); assert(joined);
    memcpy(joined, frame.data, frame.length);
    memcpy(joined + frame.length, frame.data, frame.length);
    memcpy(joined + frame.length * 2, frame.data, 2);
    assert(frame_decoder_feed(decoder, joined, frame.length * 2 + 2, collect, &frames, &error) == APP_OK);
    assert(frames.count == 3 && frame_decoder_has_pending(decoder));
    free(joined);
    frame_decoder_destroy(&decoder); /* EOF giữa header: không giao thêm frame. */
    frame_decoder_destroy(&decoder);
    assert(frames.count == 3);
    assert(frame_decoder_create(&decoder) == APP_OK);
    assert(frame_decoder_feed(decoder, frame.data, frame.length - 1, collect, &frames, &error) == APP_OK);
    assert(frame_decoder_has_pending(decoder) && frames.count == 3);
    frame_decoder_destroy(&decoder); /* EOF giữa payload cũng không giao frame. */

    const unsigned char bad_headers[][4] = {{0,0,0,0}, {0,16,0,1}, {255,255,255,255}};
    for (size_t i = 0; i < sizeof bad_headers / sizeof *bad_headers; ++i) {
        assert(frame_decoder_create(&decoder) == APP_OK);
        assert(frame_decoder_feed(decoder, bad_headers[i], 4, collect, &frames, &error)
               == (i == 0 ? APP_INVALID_PAYLOAD : APP_PAYLOAD_TOO_LARGE));
        assert(frame_decoder_feed(decoder, frame.data, frame.length, collect, &frames, &error) == APP_INVALID_STATE);
        frame_decoder_destroy(&decoder);
    }
    assert(frame_decoder_create(&decoder) == APP_OK);
    assert(frame_decoder_feed(decoder, NULL, 0, collect, &frames, &error) == APP_OK);
    assert(frame_decoder_feed(decoder, frame.data, frame.length, reject_frame, NULL, &error) == APP_INVALID_ENVELOPE);
    assert(frame_decoder_feed(decoder, frame.data, frame.length, collect, &frames, &error) == APP_INVALID_STATE);
    frame_decoder_destroy(&decoder);
    owned_bytes_free(&frame);

    unsigned char *maximum = malloc(NQ_MAX_FRAME_BYTES); assert(maximum);
    memset(maximum, 'x', NQ_MAX_FRAME_BYTES);
    assert(frame_encode(maximum, NQ_MAX_FRAME_BYTES, &frame, &error) == APP_OK);
    frames = (Frames){0, maximum, NQ_MAX_FRAME_BYTES};
    assert(frame_decoder_create(&decoder) == APP_OK);
    assert(frame_decoder_feed(decoder, frame.data, frame.length, collect, &frames, &error) == APP_OK && frames.count == 1);
    frame_decoder_destroy(&decoder);
    owned_bytes_free(&frame);
    assert(frame_encode(maximum, NQ_MAX_FRAME_BYTES + 1, &frame, &error) == APP_PAYLOAD_TOO_LARGE && frame.data == NULL);
    free(maximum);
}

/**
 * @brief Tách và kiểm tra <code>expect</code>.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @param[in] expected Giá trị dự kiến để so với kết quả thực tế.
 * @param[in] expected_close Giá trị <code>expected</code> đóng do bên gọi truyền vào.
 */
static void expect_parse(const char *text, AppErrorCode expected, bool expected_close)
{
    ProtocolRequest request = {0}; AppError error = {0}; bool close = !expected_close;
    assert(protocol_parse_request((const unsigned char *)text, strlen(text), &request, &close, &error) == expected);
    assert(error.code == expected && close == expected_close);
    if (!close) assert(request.request_id[0] != 0 && request.action_name[0] != 0);
    protocol_request_free(&request);
    protocol_request_free(&request);
}

/**
 * @brief Kiểm chứng <code>requests</code> bằng dữ liệu thử.
 */
static void test_requests(void)
{
    json_t *cases = json_load_file("protocol_cases.json", JSON_REJECT_DUPLICATES, NULL); assert(cases);
    const char *action; json_t *payload;
    json_object_foreach(cases, action, payload) {
        json_t *root = json_pack("{s:i,s:s,s:s,s:s,s:O}", "version", 1, "type", "request", "request_id", "r-1", "action", action, "payload", payload);
        assert(root);
        char *text = json_dumps(root, JSON_COMPACT); assert(text);
        expect_parse(text, APP_OK, false);
        free(text); json_decref(root);
    }
#define CHECK_CASE(name) assert(json_object_get(cases, #name) != NULL);
    NQ_ACTIONS(CHECK_CASE)
#undef CHECK_CASE
    json_decref(cases);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"PING\",\"payload\":{},\"future\":true}", APP_OK, false);
    expect_parse("[]", APP_INVALID_ENVELOPE, true);
    expect_parse("{} trailing", APP_INVALID_ENVELOPE, true);
    expect_parse("{\"request_id\":\"r\",\"action\":\"PING\"}", APP_INVALID_ENVELOPE, false);
    expect_parse("{\"version\":2,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"PING\",\"payload\":{}}", APP_UNSUPPORTED_VERSION, true);
    expect_parse("{\"version\":2,\"request_id\":\"r\",\"action\":\"PING\"}", APP_UNSUPPORTED_VERSION, true);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"NEW_ACTION\",\"payload\":{}}", APP_UNKNOWN_ACTION, false);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"BANK_LIST_GROUPS\",\"payload\":{}}", APP_UNKNOWN_ACTION, false);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"GET_EXAM\",\"payload\":{\"exam_id\":\"1\"}}", APP_INVALID_PAYLOAD, false);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"BANK_CREATE_QUESTION\","
                 "\"payload\":{\"group\":{\"instructions\":{\"blocks\":[]},\"transcript\":null,"
                 "\"difficulty\":null,\"is_active\":false,\"stimuli\":[],\"questions\":[]}}}", APP_INVALID_PAYLOAD, false);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"PING\",\"payload\":{\"future\":1.5}}", APP_OK, false);
    expect_parse("{\"version\":1.0000000000000001,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"PING\",\"payload\":{}}", APP_INVALID_ENVELOPE, false);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"GET_EXAM\",\"payload\":{\"exam_id\":1.0000000000000001}}", APP_INVALID_PAYLOAD, false);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"GET_EXAM\",\"payload\":{\"exam_id\":1e0}}", APP_INVALID_PAYLOAD, false);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"GET_EXAM_ANSWERS\",\"payload\":{\"exam_id\":1,\"answers_revision\":1e-400}}", APP_INVALID_PAYLOAD, false);
    expect_parse("{\"version\":1,\"type\":\"request\",\"request_id\":\"r\",\"action\":\"PING\",\"payload\":null}", APP_INVALID_ENVELOPE, false);
    expect_parse("{\"version\":1,\"type\":\"response\",\"request_id\":\"r\",\"action\":\"PING\",\"payload\":{}}", APP_INVALID_ENVELOPE, false);
    const char *broken[] = {
        "{\"request_id\":\"r\",\"action\":\"PING\",\"action\":\"PING\"}",
        "{\"request_id\":\"r\",\"action\":\"PING\",\"extra\":{\"a\":1,\"\\u0061\":2}}",
        "{\"request_id\":\"r\\u0000x\",\"action\":\"PING\"}",
        "{\"extra\":\"\\ud800\"}", "{\"extra\":\"\\udc00\"}",
        "{\"extra\":\"\xc0\xaf\"}", "\xef\xbb\xbf{}"
    };
    for (size_t i = 0; i < sizeof broken / sizeof *broken; ++i) expect_parse(broken[i], APP_INVALID_ENVELOPE, true);
    const unsigned char raw_nul[] = "{}\0{}";
    ProtocolRequest request = {0}; AppError error = {0}; bool close = false;
    assert(protocol_parse_request(raw_nul, sizeof raw_nul - 1, &request, &close, &error) == APP_INVALID_ENVELOPE && close);
    protocol_request_free(&request);
}

/**
 * @brief Tính hoặc chuyển <code>ping</code> dùng trong protocol_test.
 * @return Giá trị kiểu <code>ProtocolRequest</code> tương ứng với kết quả xử lý.
 */
static ProtocolRequest ping(void)
{
    ProtocolRequest request = {.version = 1, .action = ACTION_PING};
    strcpy(request.request_id, "r-1"); strcpy(request.action_name, "PING");
    return request;
}

/**
 * @brief Kiểm chứng <code>responses</code> bằng dữ liệu thử.
 */
static void test_responses(void)
{
    ProtocolRequest request = ping(); AppError error = {0};
    json_t *payload = json_pack("{s:{s:s}}", "nested", "text", "日本語"); assert(payload);
    ProtocolResponse response = {0};
    assert(protocol_build_success(&request, payload, 123, &response, &error) == APP_OK);
    assert(json_object_set_new(json_object_get(payload, "nested"), "text", json_string("changed")) == 0);
    json_decref(payload);
    OwnedBytes bytes = {0};
    assert(protocol_response_encode(&response, &bytes, &error) == APP_OK);
    json_t *root = json_loadb((const char *)bytes.data, bytes.length, 0, NULL); assert(root);
    assert(strcmp(json_string_value(json_object_get(json_object_get(json_object_get(root, "payload"), "nested"), "text")), "日本語") == 0);
    assert(json_object_get(root, "error") == NULL);
    json_decref(root); owned_bytes_free(&bytes); protocol_response_free(&response);

    AppError failure = {.code = APP_ANSWERS_CHANGED, .message = "Answers changed", .has_answers_revision = 1, .answers_revision = 7};
    assert(protocol_build_error(&request, &failure, 124, &response, &error) == APP_OK);
    assert(protocol_response_encode(&response, &bytes, &error) == APP_OK);
    root = json_loadb((const char *)bytes.data, bytes.length, 0, NULL); assert(root);
    assert(json_object_get(root, "payload") == NULL);
    assert(json_integer_value(json_object_get(json_object_get(json_object_get(root, "error"), "details"), "answers_revision")) == 7);
    json_decref(root); owned_bytes_free(&bytes); protocol_response_free(&response);
    failure.code = (AppErrorCode)-5;
    assert(protocol_build_error(&request, &failure, 124, &response, &error) == APP_OK && response.error.code == APP_INTERNAL_ERROR);
    protocol_response_free(&response);

    char *large = malloc(NQ_MAX_FRAME_BYTES + 1); assert(large);
    memset(large, 'x', NQ_MAX_FRAME_BYTES); large[NQ_MAX_FRAME_BYTES] = 0;
    payload = json_pack("{s:s}", "large", large); assert(payload); free(large);
    assert(protocol_build_success(&request, payload, 124, &response, &error) == APP_OK);
    json_decref(payload);
    assert(protocol_response_encode(&response, &bytes, &error) == APP_PAYLOAD_TOO_LARGE && bytes.data == NULL);
    protocol_response_free(&response);
}

/**
 * @brief Kiểm chứng <code>events</code> bằng dữ liệu thử.
 * @param[in] emit Giá trị <code>emit</code> do bên gọi truyền vào.
 */
static void test_events(bool emit)
{
    EventPayload events[] = {
        {.type = EVENT_ROOM_LIST_UPDATED},
        {.type = EVENT_ROOM_UPDATED, .data.room_updated = {1}},
        {.type = EVENT_EXAM_STARTED, .data.exam_started = {1, 100, 200}},
        {.type = EVENT_SECTION_CHANGED, .data.section_changed = {1, 1, 100, 200}},
        {.type = EVENT_ATTEMPT_UPDATED, .data.attempt_updated = {1, 7}},
        {.type = EVENT_ATTEMPT_SUBMITTED, .data.attempt_submitted = {.exam_id=1,.user_id=2,.mode=MODE_ROOM,
            .room_code={"JP-102",6},.started_at=100,.submitted_at=150,.submit_reason=SUBMIT_MANUAL,.correct_count=1,.question_count=2}},
        {.type = EVENT_EXAM_CLOSED, .data.exam_closed = {1, 200, CLOSE_TIMEOUT}},
        {.type = EVENT_SESSION_ENDED, .data.session_ended = {SESSION_EXPIRED}}
    };
    AppError error = {0};
    for (size_t i = 0; i < sizeof events / sizeof *events; ++i) {
        ProtocolEvent event = {0}; OwnedBytes bytes = {0};
        assert(protocol_build_event(&events[i], 150, &event, &error) == APP_OK);
        if (events[i].type == EVENT_ATTEMPT_SUBMITTED)
            assert(event.payload.data.attempt_submitted.room_code.data != events[i].data.attempt_submitted.room_code.data);
        assert(protocol_event_encode(&event, &bytes, &error) == APP_OK);
        json_t *root = json_loadb((const char *)bytes.data, bytes.length, 0, NULL); assert(root);
        assert(json_object_get(root, "request_id") == NULL && json_object_get(root, "ok") == NULL);
        if (emit) printf("%.*s\n", (int)bytes.length, bytes.data);
        json_decref(root); owned_bytes_free(&bytes); protocol_event_free(&event); protocol_event_free(&event);
    }
    EventPayload bad = {.type = EVENT_SESSION_ENDED, .data.session_ended = {(SessionEndReason)99}};
    ProtocolEvent event = {0};
    assert(protocol_build_event(&bad, 150, &event, &error) == APP_INVALID_PAYLOAD);
}

/**
 * @brief Gom thông báo về <code>responses</code>.
 */
static void emit_responses(void)
{
    ProtocolRequest request = ping(); ProtocolResponse response = {0}; AppError error = {0}; OwnedBytes bytes = {0};
    strcpy(request.action_name, "HELLO"); request.action = ACTION_HELLO;
    json_t *payload = json_pack("{s:i,s:i,s:i,s:i}", "protocol_version", 1, "max_frame_bytes", NQ_MAX_FRAME_BYTES,
                               "heartbeat_interval_seconds", 20, "idle_timeout_seconds", 60); assert(payload);
    assert(protocol_build_success(&request, payload, 150, &response, &error) == APP_OK);
    json_decref(payload);
    assert(protocol_response_encode(&response, &bytes, &error) == APP_OK);
    printf("%.*s\n", (int)bytes.length, bytes.data);
    owned_bytes_free(&bytes); protocol_response_free(&response);
    strcpy(request.action_name, "REGISTER"); request.action = ACTION_REGISTER;
    payload = json_pack("{s:{s:i,s:s,s:s,s:s}}", "user", "id", 1, "username", "viet", "display_name", "日本語😀", "role", "user"); assert(payload);
    assert(protocol_build_success(&request, payload, 150, &response, &error) == APP_OK);
    json_decref(payload);
    assert(protocol_response_encode(&response, &bytes, &error) == APP_OK);
    printf("%.*s\n", (int)bytes.length, bytes.data);
    owned_bytes_free(&bytes); protocol_response_free(&response);
    strcpy(request.action_name, "GET_EXAM_ANSWERS"); request.action = ACTION_GET_EXAM_ANSWERS;
    AppError failure = {.code=APP_ANSWERS_CHANGED,.message="Answers changed",.has_answers_revision=1,.answers_revision=7};
    assert(protocol_build_error(&request, &failure, 150, &response, &error) == APP_OK);
    assert(protocol_response_encode(&response, &bytes, &error) == APP_OK);
    printf("%.*s\n", (int)bytes.length, bytes.data);
    owned_bytes_free(&bytes); protocol_response_free(&response);
    strcpy(request.action_name, "FUTURE_ACTION"); request.action = ACTION_UNKNOWN;
    failure = (AppError){.code=APP_UNKNOWN_ACTION,.message="Unknown action"};
    assert(protocol_build_error(&request, &failure, 150, &response, &error) == APP_OK);
    assert(protocol_response_encode(&response, &bytes, &error) == APP_OK);
    printf("%.*s\n", (int)bytes.length, bytes.data);
    owned_bytes_free(&bytes); protocol_response_free(&response);
}

/**
 * @brief Tách và kiểm tra <code>client</code> khung bản tin.
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode parse_client_frame(const unsigned char *bytes, size_t length, void *context)
{
    size_t *count = context;
    ProtocolRequest request = {0}; bool close = true; AppError error = {0};
    assert(protocol_parse_request(bytes, length, &request, &close, &error) == APP_OK && !close);
    protocol_request_free(&request);
    ++*count;
    return APP_OK;
}

/**
 * @brief Đọc <code>client</code> <code>frames</code>.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 */
static void read_client_frames(const char *path)
{
    FILE *file = fopen(path, "rb"); assert(file);
    FrameDecoder *decoder = NULL; AppError error = {0}; size_t count = 0;
    assert(frame_decoder_create(&decoder) == APP_OK);
    unsigned char bytes[17]; size_t length;
    while ((length = fread(bytes, 1, sizeof bytes, file)) != 0)
        assert(frame_decoder_feed(decoder, bytes, length, parse_client_frame, &count, &error) == APP_OK);
    assert(!ferror(file) && !frame_decoder_has_pending(decoder));
    assert(fclose(file) == 0 && count == 42);
    frame_decoder_destroy(&decoder);
    puts("T03 TypeScript -> C request interoperability OK");
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @param[in] argc Số đối số của tiến trình, tính cả tên chương trình.
 * @param[out] argv Mảng chuỗi từ dòng lệnh; argv[0] là tên chương trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--emit-messages") == 0) { test_events(true); emit_responses(); return 0; }
    if (argc == 3 && strcmp(argv[1], "--read-frames") == 0) { read_client_frames(argv[2]); return 0; }
    test_frames(); test_requests(); test_responses(); test_events(false);
    puts("T03 C protocol: framing, strict JSON, requests, responses, events and ownership OK");
    return 0;
}
