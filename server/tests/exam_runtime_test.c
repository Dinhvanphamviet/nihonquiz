#include "assets.h"
#include "clock.h"
#include "database.h"
#include "exam.h"
#include "router.h"
#include "service_context.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(call, expected) do { \
    AppErrorCode actual = (call); \
    if (actual != (expected)) fprintf(stderr, "%d: expected %s, got %s\n", __LINE__, \
        app_error_code_string(expected), app_error_code_string(actual)); \
    assert(actual == (expected)); \
} while (0)
#define OK(call) CHECK(call, APP_OK)

static ServiceContext services;
static ServerConfig config = {.media_root = { "../sql", sizeof "../sql" - 1 }};

/**
 * @brief Tính hoặc chuyển SQLite dùng trong exam_runtime_test.
 * @param[in] statement Chuỗi hoặc dãy byte <code>statement</code> do bên gọi cung cấp.
 */
static void sql(const char *statement)
{
    char *message = NULL;
    int rc = sqlite3_exec(services.db, statement, NULL, NULL, &message);
    if (rc != SQLITE_OK) fprintf(stderr, "%s\n%s\n", message, statement);
    sqlite3_free(message);
    assert(rc == SQLITE_OK);
}

/**
 * @brief Nạp SQLite.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 */
static void load_sql(const char *path)
{
    FILE *file = fopen(path, "rb");
    assert(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    assert(length > 0);
    rewind(file);
    char *text = calloc((size_t)length + 1, 1);
    assert(text && fread(text, 1, (size_t)length, file) == (size_t)length);
    fclose(file);
    sql(text);
    free(text);
}

/**
 * @brief Chuẩn bị <code>setup</code> cho các ca kiểm thử gọi hàm này.
 */
static void setup(void)
{
    services = (ServiceContext){ .config=&config };
    assert(sqlite3_open(":memory:", &services.db) == SQLITE_OK);
    load_sql("../build/test-schema.sql");
    load_sql("../sql/demo.sql");
    OK(session_registry_create(&services.sessions, NULL));
}

/**
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong exam_runtime_test.
 */
static void teardown(void)
{
    session_registry_destroy(&services.sessions);
    assert(sqlite3_close(services.db) == SQLITE_OK);
}

/**
 * @brief Tính hoặc chuyển <code>authenticate</code> dùng trong exam_runtime_test.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @return Giá trị kiểu <code>RequestContext</code> tương ứng với kết quả xử lý.
 */
static RequestContext authenticate(int64_t user, int64_t now)
{
    RequestContext context = {.connection={(uint64_t)user,(uint64_t)user},.hello_complete=true,.has_session=true};
    SessionRecord session = {0};
    SessionCredentials credentials = {0};
    SessionBindingChange change = {0};
    OK(database_begin_immediate(services.db));
    OK(repo_create_session_tx(services.db, user, now, &session, &credentials, NULL));
    OK(database_commit(services.db));
    OK(session_bind_connection(services.sessions, &session, context.connection, &change, NULL));
    session_credentials_clear(&credentials);
    return context;
}

/**
 * @brief Tính hoặc chuyển <code>start</code> dùng trong exam_runtime_test.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] at Giá trị <code>at</code> do bên gọi truyền vào.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 */
static void start(int64_t id, int64_t at, EventBatch *events)
{
    OK(database_begin_immediate(services.db));
    OK(service_exam_start_tx(&services, id, at, events, NULL));
    OK(database_commit(services.db));
}

/**
 * @brief Tính hoặc chuyển <code>call</code> <code>with</code> <code>events</code> dùng trong
 *   exam_runtime_test.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] action Chuỗi hoặc dãy byte lệnh do bên gọi cung cấp.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @return Giá trị kiểu <code>ProtocolResponse</code> tương ứng với kết quả xử lý.
 */
static ProtocolResponse call_with_events(const RequestContext *context, const char *action, const char *payload,
                                         int64_t now, EventBatch *events)
{
    ProtocolRequest request = {0};
    ProtocolResponse response = {0};
    bool close = false;
    char wire[512];
    int length = snprintf(wire, sizeof wire, "{\"version\":1,\"type\":\"request\",\"request_id\":\"test\","
        "\"action\":\"%s\",\"payload\":%s}", action,payload);
    assert(length > 0 && (size_t)length < sizeof wire);
    OK(protocol_parse_request((const unsigned char *)wire, (size_t)length, &request, &close, NULL));
    OK(router_dispatch(&services, context, &request, now, &response, events, NULL));
    assert(response.ok && !close);
    protocol_request_free(&request);
    return response;
}

/**
 * @brief Tính hoặc chuyển <code>call</code> dùng trong exam_runtime_test.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] action Chuỗi hoặc dãy byte lệnh do bên gọi cung cấp.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @return Giá trị kiểu <code>ProtocolResponse</code> tương ứng với kết quả xử lý.
 */
static ProtocolResponse call(const RequestContext *context, const char *action, const char *payload, int64_t now)
{
    EventBatch events = {0};
    ProtocolResponse response = call_with_events(context, action, payload, now, &events);
    event_batch_free(&events);
    return response;
}

/**
 * @brief Kiểm chứng luyện tập bằng dữ liệu thử.
 */
static void test_practice(void)
{
    int64_t now = clock_unix_seconds();
    RequestContext learner = authenticate(3, now), other = authenticate(2, now);
    EventBatch events = {0};
    ExamState state = {0};
    CHECK(service_exam_get_state(&services, &other, 21, now, &state, &events, NULL), APP_FORBIDDEN);
    OK(service_exam_get_state(&services, &learner, 21, now, &state, &events, NULL));
    assert(state.status == STATUS_WAITING && !state.section_count);
    exam_state_free(&state);
    start(21, now, &events);
    assert(events.count == 0);
    ProtocolResponse response = call(&learner, "GET_EXAM", "{\"exam_id\":21}", now);
    assert(json_is_object(json_object_get(response.payload, "exam")));
    protocol_response_free(&response);
    response = call(&learner, "GET_EXAM_SECTION", "{\"exam_id\":21,\"section_position\":1,\"limit\":2}", now);
    char *wire = json_dumps(response.payload, JSON_COMPACT);
    assert(wire && !strstr(wire,"correct_option_position") && !strstr(wire,"transcript") && !strstr(wire,"storage_key"));
    assert(json_array_size(json_object_get(response.payload,"items")) == 2);
    assert(json_integer_value(json_object_get(response.payload,"next_after_position")) == 2);
    free(wire);
    protocol_response_free(&response);
    response = call(&learner, "GET_EXAM_SECTION",
                    "{\"exam_id\":21,\"section_position\":1,\"after_position\":2}", now);
    json_t *first = json_array_get(json_object_get(response.payload, "items"), 0);
    assert(json_integer_value(json_object_get(first,"position")) == 3);
    assert(json_is_null(json_object_get(response.payload,"next_after_position")));
    protocol_response_free(&response);

    AssetChunk asset = {0};
    const char id[] = "demo-quick-v1";
    AssetChunkInput download = {21,{id,sizeof id - 1},0,4,false};
    CHECK(service_exam_get_asset(&services,&other,&download,now,&asset,&events,NULL), APP_FORBIDDEN);
    OK(service_exam_get_asset(&services,&learner,&download,now,&asset,&events,NULL));
    assert(asset.byte_size == 415886 && !asset.eof && !strcmp(asset.data_base64.data,"UklGRg=="));
    download.offset = asset.byte_size;
    asset_chunk_free(&asset);
    OK(service_exam_get_asset(&services,&learner,&download,now,&asset,&events,NULL));
    assert(asset.eof && asset.data_base64.length == 0);
    asset_chunk_free(&asset);
    ++download.offset;
    CHECK(service_exam_get_asset(&services,&learner,&download,now,&asset,&events,NULL), APP_INVALID_PAYLOAD);

    AnswerUpdateInput answer = {21,1,9};
    AnswerMutation choice = {0};
    CHECK(service_exam_update_answer(&services,&learner,&answer,now,&choice,&events,NULL), APP_INVALID_OPTION);
    answer.selected_option_position = 1;
    OK(service_exam_update_answer(&services,&learner,&answer,now,&choice,&events,NULL));
    assert(choice.answers_revision == 1 && events.count == 1 && events.items[0].target_id == 3);
    event_batch_free(&events);
    OK(service_exam_update_answer(&services,&learner,&answer,now,&choice,&events,NULL));
    assert(choice.answers_revision == 1 && events.count == 0);
    const AnswerClearInput clear = {21,1};
    OK(service_exam_clear_answer(&services,&learner,&clear,now,&choice,&events,NULL));
    assert(choice.answers_revision == 2 && !choice.selected_option_position.has_value && events.count == 1);
    event_batch_free(&events);
    OK(service_exam_clear_answer(&services,&learner,&clear,now,&choice,&events,NULL));
    assert(choice.answers_revision == 2 && events.count == 0);
    OK(service_exam_update_answer(&services,&learner,&answer,now,&choice,&events,NULL));
    assert(choice.answers_revision == 3);
    event_batch_free(&events);
    Result result = {0};
    OK(service_exam_submit(&services,&learner,21,now,&result,&events,NULL));
    assert(result.question_count == 5 && result.correct_count == 1 && result.submit_reason == SUBMIT_MANUAL);
    assert(events.count == 2 && events.items[0].payload.type == EVENT_ATTEMPT_SUBMITTED &&
           events.items[1].payload.type == EVENT_EXAM_CLOSED);
    result_free(&result);
    event_batch_free(&events);
    OK(service_exam_submit(&services,&learner,21,now,&result,&events,NULL));
    assert(result.correct_count == 1 && events.count == 0);
    result_free(&result);
    download.offset = 0;
    CHECK(service_exam_get_asset(&services,&learner,&download,now,&asset,&events,NULL), APP_EXAM_CLOSED);
}

/**
 * @brief Kiểm chứng hết thời gian chờ bằng dữ liệu thử.
 * @param[in] close_by_request Giá trị đóng <code>by</code> yêu cầu do bên gọi truyền vào.
 */
static void test_timeout(bool close_by_request)
{
    int64_t now = clock_unix_seconds();
    RequestContext owner = authenticate(1, now);
    sql("INSERT INTO exams(id,mode,owner_id,room_code,easy_count,duration_seconds,created_at) "
        "VALUES(50,'room',1,'TIMEOUT',1,3,unixepoch()-20);"
        "INSERT INTO attempts(exam_id,user_id,joined_at) SELECT id,2,created_at FROM exams WHERE id=50;"
        "INSERT INTO exam_sections VALUES(50,1,'custom',3);"
        "INSERT INTO exam_snapshots SELECT 50,1,1,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id=1;");
    EventBatch events = {0};
    start(50, now-5, &events);
    assert(events.count == 2 && events.items[0].payload.type == EVENT_EXAM_STARTED);
    event_batch_free(&events);
    const char *payload = "{\"exam_id\":50}";
    if (close_by_request) {
        ProtocolResponse response = call_with_events(&owner, "CLOSE_ROOM", payload, now, &events);
        assert(json_integer_value(json_object_get(response.payload, "closed_at")) == now);
        protocol_response_free(&response);
    } else {
        OK(service_exam_timer_tick(&services,now,&events,NULL));
    }
    assert(events.count == 4);
    for (size_t i = 0; i < 2; ++i) {
        assert(events.items[i].payload.type == EVENT_ATTEMPT_SUBMITTED);
        const Result *result = &events.items[i].payload.data.attempt_submitted;
        assert(result->submit_reason == SUBMIT_TIMEOUT && result->submitted_at == now-2);
    }
    assert(events.items[2].payload.type == EVENT_EXAM_CLOSED && events.items[3].payload.type == EVENT_ROOM_LIST_UPDATED);
    assert(events.items[2].payload.data.exam_closed.closed_at == now);
    assert(events.items[2].payload.data.exam_closed.reason == CLOSE_TIMEOUT);
    event_batch_free(&events);

    sqlite3_stmt *rows = NULL;
    assert(sqlite3_prepare_v2(services.db, "SELECT e.closed_at,a.submitted_at,a.submit_reason "
                             "FROM exams e JOIN attempts a ON a.exam_id=e.id WHERE e.id=50",
                             -1, &rows, NULL) == SQLITE_OK);
    for (size_t i = 0; i < 2; ++i) {
        assert(sqlite3_step(rows) == SQLITE_ROW);
        assert(sqlite3_column_int64(rows, 0) == now && sqlite3_column_int64(rows, 1) == now-2);
        assert(!strcmp((const char *)sqlite3_column_text(rows, 2), "timeout"));
    }
    assert(sqlite3_step(rows) == SQLITE_DONE);
    sqlite3_finalize(rows);

    ProtocolResponse replay = call_with_events(&owner, "CLOSE_ROOM", payload, now, &events);
    assert(json_integer_value(json_object_get(replay.payload, "closed_at")) == now && !events.count);
    protocol_response_free(&replay);
    OK(service_exam_timer_tick(&services,now,&events,NULL));
    assert(!events.count);
    Result result = {0};
    OK(service_exam_submit(&services,&owner,50,now,&result,&events,NULL));
    assert(result.submit_reason == SUBMIT_TIMEOUT && !events.count);
    result_free(&result);
}

/**
 * @brief Kiểm chứng khung bản tin <code>budget</code> bằng dữ liệu thử.
 */
static void test_frame_budget(void)
{
    int64_t now = clock_unix_seconds();
    RequestContext owner = authenticate(1,now);
    sql("UPDATE questions SET prompt_json=json_object('blocks',json_array(json_object('type','text',"
        "'text',replace(hex(zeroblob(275000)),'0','x')))) WHERE entry_id IN (1,2);"
        "INSERT INTO exams(id,mode,owner_id,easy_count,duration_seconds) VALUES(51,'practice',1,2,120);"
        "INSERT INTO exam_sections VALUES(51,1,'custom',120);"
        "INSERT INTO exam_snapshots SELECT 51,1,entry_id,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id IN (1,2);");
    EventBatch events = {0};
    now = clock_unix_seconds();
    start(51,now,&events);
    ProtocolResponse first = call(&owner,"GET_EXAM_SECTION","{\"exam_id\":51,\"section_position\":1}",now);
    assert(json_array_size(json_object_get(first.payload,"items")) == 1);
    assert(json_integer_value(json_object_get(first.payload,"next_after_position")) == 1);
    protocol_response_free(&first);
    ProtocolResponse last = call(&owner,"GET_EXAM_SECTION",
        "{\"exam_id\":51,\"section_position\":1,\"after_position\":1}",now);
    assert(json_array_size(json_object_get(last.payload,"items")) == 1);
    assert(json_is_null(json_object_get(last.payload,"next_after_position")));
    protocol_response_free(&last);

    /* A draft may also have been imported before the C planner checked frame sizes. */
    sql("UPDATE questions SET prompt_json=json_object('blocks',json_array(json_object('type','text',"
        "'text',replace(hex(zeroblob(530000)),'0','x')))) WHERE entry_id=2;"
        "INSERT INTO exams(id,mode,owner_id,easy_count,duration_seconds) VALUES(53,'practice',2,1,120);"
        "INSERT INTO exam_sections VALUES(53,1,'custom',120);"
        "INSERT INTO exam_snapshots SELECT 53,1,1,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id=2;");
    OK(database_begin_immediate(services.db));
    CHECK(service_exam_start_tx(&services,53,clock_unix_seconds(),&events,NULL), APP_PAYLOAD_TOO_LARGE);
    ExamRecord draft = {0};
    OK(repo_exam_find_tx(&services,53,&draft,NULL));
    assert(!draft.started_at.has_value && !events.count);
    exam_record_free(&draft);
    OK(database_rollback(services.db));
}

/**
 * @brief Kiểm chứng phần thi <code>change</code> bằng dữ liệu thử.
 */
static void test_section_change(void)
{
    const int64_t now = clock_unix_seconds();
    const int64_t started = now - 6000;
    RequestContext learner = authenticate(3,started);
    sql("BEGIN IMMEDIATE;INSERT INTO bank_question_ids VALUES(100); INSERT INTO bank_question_details(id) VALUES(100);"
        "INSERT INTO questions(id,entry_id,position,topic_id,jlpt_level,question_type,difficulty,"
        "prompt_json,correct_option_position) "
        "SELECT 100,100,1,topic_id,'N3',question_type,difficulty,prompt_json,correct_option_position FROM questions WHERE id=1;"
        "INSERT INTO question_options(question_id,position,content_json) "
        "SELECT 100,position,content_json FROM question_options WHERE question_id=1;"
        "INSERT INTO exams(id,mode,owner_id,exam_format,jlpt_level,easy_count,medium_count,duration_seconds,created_at) "
        "VALUES(52,'practice',3,'jlpt','N3',2,1,8400,unixepoch()-8401);"
        "INSERT INTO exam_sections SELECT 52,position,section_code,duration_seconds FROM jlpt_test_sections WHERE jlpt_level='N3';"
        "INSERT INTO exam_snapshots SELECT 52,CASE entry_id WHEN 100 THEN 1 WHEN 31 THEN 2 ELSE 3 END,"
        "1,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id IN (31,32,100);COMMIT;");
    EventBatch events = {0};
    start(52,started,&events);
    OK(service_exam_timer_tick(&services,started,&events,NULL));
    assert(!events.count);
    /* Request nhận ở phần 2, nhưng DELETE 0 dòng khi đồng hồ đã sang phần 3. */
    AnswerMutation empty = {0};
    CHECK(service_exam_clear_answer(&services,&learner,&(AnswerClearInput){52,2},now-1,&empty,&events,NULL),
          APP_SECTION_NOT_ACTIVE);
    assert(!events.count && !empty.exam_id);
    OK(service_exam_timer_tick(&services,now,&events,NULL));
    assert(events.count == 1 && events.items[0].payload.type == EVENT_SECTION_CHANGED);
    assert(events.items[0].payload.data.section_changed.section_position == 3);
    assert(events.items[0].payload.data.section_changed.section_started_at == now);
    event_batch_free(&events);
    OK(service_exam_timer_tick(&services,now,&events,NULL));
    assert(!events.count);

    const char id[] = "demo-quick-v1";
    AssetChunkInput download = {52,{id,sizeof id - 1},0,4,false};
    AssetChunk asset = {0};
    CHECK(service_exam_get_asset(&services,&learner,&download,now-1,&asset,&events,NULL), APP_ASSET_NOT_FOUND);
    OK(service_exam_get_asset(&services,&learner,&download,now,&asset,&events,NULL));
    asset_chunk_free(&asset);
    AnswerMutation answer = {0};
    CHECK(service_exam_update_answer(&services,&learner,&(AnswerUpdateInput){52,1,1},now,&answer,&events,NULL),
          APP_SECTION_NOT_ACTIVE);
    OK(service_exam_update_answer(&services,&learner,&(AnswerUpdateInput){52,3,1},now,&answer,&events,NULL));
    assert(answer.answers_revision == 1);
    event_batch_free(&events);
}

/**
 * @brief Tính hoặc chuyển số mục hủy giao dịch dùng trong exam_runtime_test.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 */
static void count_rollback(void *count)
{
    ++*(int *)count;
}

/**
 * @brief Kiểm chứng ghi <code>crosses</code> hạn thao tác bằng dữ liệu thử.
 */
static void test_write_crosses_deadline(void)
{
    const int64_t now = clock_unix_seconds();
    RequestContext owner = authenticate(1,now-20);
    sql("INSERT INTO exams(id,mode,owner_id,easy_count,duration_seconds,created_at) "
        "VALUES(54,'practice',1,1,3,unixepoch()-20),(55,'practice',1,1,3,unixepoch()-20),"
        "(56,'practice',1,1,3,unixepoch()-20);"
        "INSERT INTO exam_sections SELECT id,1,'custom',3 FROM exams WHERE id IN (54,55,56);"
        "INSERT INTO exam_snapshots SELECT e.id,1,1,p.entry_id,p.payload_json FROM exams e,exam_snapshot_source p "
        "WHERE e.id IN (54,55,56) AND p.entry_id=1;");
    EventBatch events = {0};
    start(54,now-5,&events);
    start(55,now-5,&events);
    start(56,now-5,&events);
    AnswerMutation answer = {0};
    CHECK(service_exam_update_answer(&services,&owner,&(AnswerUpdateInput){54,1,1},now-3,&answer,&events,NULL),
          APP_EXAM_EXPIRED);
    assert(events.count == 2 && events.items[0].payload.data.attempt_submitted.submit_reason == SUBMIT_TIMEOUT);
    event_batch_free(&events);
    Result result = {0};
    OK(service_exam_submit(&services,&owner,55,now-3,&result,&events,NULL));
    assert(events.count == 2 && result.submit_reason == SUBMIT_TIMEOUT && result.submitted_at == now-2);
    event_batch_free(&events);
    result_free(&result);

    int rollbacks = 0;
    sqlite3_rollback_hook(services.db, count_rollback, &rollbacks);
    CHECK(service_exam_clear_answer(&services,&owner,&(AnswerClearInput){56,1},now-3,&answer,&events,NULL),
          APP_EXAM_EXPIRED);
    sqlite3_rollback_hook(services.db, NULL, NULL);
    assert(rollbacks == 1 && !answer.exam_id);
    assert(events.count == 2 && events.items[0].payload.type == EVENT_ATTEMPT_SUBMITTED &&
           events.items[0].payload.data.attempt_submitted.submit_reason == SUBMIT_TIMEOUT &&
           events.items[1].payload.type == EVENT_EXAM_CLOSED);
    event_batch_free(&events);
    ExamState state = {0};
    OK(service_exam_get_state(&services,&owner,56,now,&state,&events,NULL));
    assert(state.status == STATUS_FINISHED && state.attempt.answers_revision == 0 && !events.count);
    exam_state_free(&state);
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    setup(); test_practice(); teardown();
    setup(); test_timeout(true); teardown();
    setup(); test_timeout(false); teardown();
    setup(); test_frame_budget(); teardown();
    setup(); test_section_change(); teardown();
    setup(); test_write_crosses_deadline(); teardown();
    puts("T10: snapshot, media chunks, answer revision, submit/timeout and frame pagination OK");
    return 0;
}
