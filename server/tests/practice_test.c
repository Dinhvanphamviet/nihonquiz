#include "assets.h"
#include "practice.h"
#include "exam_plan.h"
#include "answer_reader.h"
#include "../src/exam/exam_internal.h"
#include "clock.h"
#include "database.h"
#include "exam.h"
#include "router.h"
#include "service_context.h"
#include <assert.h>
#include <unistd.h>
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
 * @brief Tính hoặc chuyển SQLite dùng trong practice_test.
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
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong practice_test.
 */
static void teardown(void)
{
    session_registry_destroy(&services.sessions);
    assert(sqlite3_close(services.db) == SQLITE_OK);
}

/**
 * @brief Tính hoặc chuyển <code>authenticate</code> dùng trong practice_test.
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
 * @brief Tính hoặc chuyển giá trị số dùng trong practice_test.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @return Giá trị số đã tính cho giá trị số.
 */
static int64_t number(const char *query)
{
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(services.db, query, -1, &stmt, NULL) == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_ROW);
    int64_t result = sqlite3_column_int64(stmt, 0);
    assert(sqlite3_finalize(stmt) == SQLITE_OK);
    return result;
}

/* Lỗi giả chỉ dùng trong test để kiểm chứng có gọi helper chung và rollback ở từng giai đoạn. */
static int fail_stage, calls[5];
AppErrorCode __real_repo_exam_plan_store_tx(ServiceContext *, int64_t, const ExamPlan *, AppError *);
/**
 * @brief Thay <code>repo_exam_plan_store_tx()</code> trong bài test để điều khiển hoặc quan sát
 *   lời gọi thật.
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] p Kế hoạch ghép gồm phần thi và payload cố định của từng nhóm câu do bên gọi
 *   cung cấp.
 * @param[in] e Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode __wrap_repo_exam_plan_store_tx(ServiceContext *s, int64_t id, const ExamPlan *p, AppError *e)
{ ++calls[0]; return fail_stage == 1 ? APP_INTERNAL_ERROR : __real_repo_exam_plan_store_tx(s,id,p,e); }
AppErrorCode __real_service_exam_start_tx(ServiceContext *, int64_t, int64_t, EventBatch *, AppError *);
/**
 * @brief Thay <code>service_exam_start_tx()</code> trong bài test để điều khiển hoặc quan sát lời gọi
 *   thật.
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu
 *   chốt thành công khi thao tác có kết quả.
 * @param[in] e Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode __wrap_service_exam_start_tx(ServiceContext *s, int64_t id, int64_t now, EventBatch *out, AppError *e)
{ ++calls[1]; return fail_stage == 2 ? APP_INTERNAL_ERROR : __real_service_exam_start_tx(s,id,now,out,e); }
AppErrorCode __real_service_exam_get_state_tx(ServiceContext *, int64_t, int64_t, int64_t, ExamState *, AppError *);
/**
 * @brief Thay <code>service_exam_get_state_tx()</code> trong bài test để điều khiển hoặc quan sát lời
 *   gọi thật.
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận trạng thái bài thi, phần thi và lượt của người đang làm
 *   khi thao tác có kết quả.
 * @param[in] e Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode __wrap_service_exam_get_state_tx(ServiceContext *s, int64_t user, int64_t id, int64_t now, ExamState *out, AppError *e)
{ ++calls[2]; return fail_stage == 3 ? APP_INTERNAL_ERROR : __real_service_exam_get_state_tx(s,user,id,now,out,e); }
AppErrorCode __real_exam_started_response_fits(const ExamState *, const char *);
/**
 * @brief Thay <code>exam_started_response_fits()</code> trong bài test để điều khiển hoặc
 *   quan sát lời gọi thật.
 * @param[in] state Trạng thái bài thi, phần thi và lượt của người đang làm do bên gọi cung
 *   cấp.
 * @param[in] action Chuỗi hoặc dãy byte lệnh do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode __wrap_exam_started_response_fits(const ExamState *state, const char *action)
{ ++calls[3]; assert(!strcmp(action,"START_PRACTICE")); return fail_stage == 4 ? APP_PAYLOAD_TOO_LARGE : __real_exam_started_response_fits(state,action); }
AppErrorCode __real_database_commit(sqlite3 *);
/**
 * @brief Thay <code>database_commit()</code> trong bài test để điều khiển hoặc quan sát lời
 *   gọi thật.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_SERVER_BUSY khi server hoặc DB đang bận; mã
 *   từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode __wrap_database_commit(sqlite3 *db)
{ ++calls[4]; return fail_stage == 5 ? APP_SERVER_BUSY : __real_database_commit(db); }

/**
 * @brief Tính hoặc chuyển <code>custom</code> dùng trong practice_test.
 * @return Giá trị kiểu <code>ExamConfig</code> tương ứng với kết quả xử lý.
 */
static ExamConfig custom(void)
{ return (ExamConfig){.exam_format=FORMAT_CUSTOM,.selection_mode=SELECT_TOTAL,
    .duration_seconds={true,120},.difficulty_quotas={1,0,0,0,0}}; }

/**
 * @brief Kiểm chứng <code>repository</code> <code>and</code> <code>transaction</code>
 *   <code>ownership</code> bằng dữ liệu thử.
 */
static void test_repository_and_transaction_ownership(void)
{
    ExamConfig config = custom(); int64_t id = -1;
    CHECK(repo_insert_practice_exam_tx(services.db,3,&config,&id,NULL),APP_INVALID_STATE);
    assert(id == -1);
    OK(database_begin_immediate(services.db));
    OK(repo_insert_practice_exam_tx(services.db,3,&config,&id,NULL));
    assert(id > 0 && number("SELECT count(*) FROM attempts WHERE exam_id=(SELECT max(id) FROM exams)") == 1);
    assert(number("SELECT room_code IS NULL AND mode='practice' AND started_at IS NULL FROM exams ORDER BY id DESC LIMIT 1") == 1);
    database_rollback(services.db);
    const int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now);
    int64_t count = number("SELECT count(*) FROM exams");
    EventBatch events = {0}; ExamState state = {0};
    OK(database_begin_immediate(services.db));
    CHECK(service_start_practice(&services,&learner,&config,now,&state,&events,NULL),APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db) && number("SELECT count(*) FROM exams") == count);
    database_rollback(services.db);
    assert(!events.count && !state.exam_id);
}

/**
 * @brief Kiểm chứng <code>start</code> <code>total</code> <code>and</code>
 *   <code>shared</code> <code>core</code> bằng dữ liệu thử.
 */
static void test_start_total_and_shared_core(void)
{
    const int64_t now = clock_unix_seconds();
    RequestContext learner = authenticate(3,now), other = authenticate(2,now);
    ExamConfig config = custom(); ExamState state = {0}; EventBatch events = {0};
    int before[5]; memcpy(before,calls,sizeof calls);
    OK(service_start_practice(&services,&learner,&config,now,&state,&events,NULL));
    for (int i=0;i<5;++i) assert(calls[i] == before[i]+1);
    assert(state.mode == MODE_PRACTICE && state.status == STATUS_RUNNING && state.question_count.value == 1);
    assert(state.started_at.value == now && state.deadline_at.value == now+120 && state.section_count == 1);
    assert(state.attempt.answers_revision == 0 && !state.attempt.submitted_at.has_value && state.attempt.answer_count == 0);
    assert(events.count == 0); /* Bắt đầu luyện tập không được phát sự kiện của phòng thi. */
    int64_t id = state.exam_id; exam_state_free(&state);
    CHECK(service_exam_get_state(&services,&other,id,now,&state,&events,NULL),APP_FORBIDDEN);
    QuestionPage groups = {0};
    OK(service_exam_get_section(&services,&learner,&(QuestionPageInput){.exam_id=id,.section_position=1,.limit=10},now,&groups,&events,NULL));
    assert(groups.count == 1 && groups.items[0].question.position == 1);
    question_page_free(&groups);
    /* Đọc đáp án chuẩn từ snapshot đã ghép; không viết lại cách chấm điểm trong test. */
    char query[256]; snprintf(query,sizeof query,"SELECT correct_option_position FROM exam_questions WHERE exam_id=%lld",(long long)id);
    int64_t correct = number(query);
    AnswerMutation mutation = {0};
    OK(service_exam_update_answer(&services,&learner,&(AnswerUpdateInput){id,1,correct},now,&mutation,&events,NULL));
    assert(mutation.answers_revision == 1); event_batch_free(&events);
    OK(service_exam_clear_answer(&services,&learner,&(AnswerClearInput){id,1},now,&mutation,&events,NULL));
    assert(mutation.answers_revision == 2); event_batch_free(&events);
    OK(service_exam_update_answer(&services,&learner,&(AnswerUpdateInput){id,1,correct},now,&mutation,&events,NULL));
    event_batch_free(&events);
    Result result = {0};
    OK(service_exam_submit(&services,&learner,id,now,&result,&events,NULL));
    assert(result.correct_count == 1 && result.question_count == 1 && result.mode == MODE_PRACTICE);
    assert(events.count == 2);
    for(size_t i=0;i<events.count;++i) assert(events.items[i].audience == AUDIENCE_USER && events.items[i].target_id == 3);
    event_batch_free(&events); result_free(&result);
    OK(service_exam_get_state(&services,&learner,id,now,&state,&events,NULL));
    assert(state.status == STATUS_FINISHED && state.has_result);
    exam_state_free(&state); event_batch_free(&events);
}

/**
 * @brief Kiểm chứng <code>by</code> kiểu <code>preserves</code> <code>groups</code>
 *   <code>and</code> bản dữ liệu cố định bằng dữ liệu thử.
 */
static void test_by_type_preserves_questions_and_snapshot(void)
{
    int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now);
    TypeQuota quota = {.question_type=QUESTION_READING_SHORT,.difficulty={true,1},.quantity=1};
    ExamConfig config = {.exam_format=FORMAT_CUSTOM,.selection_mode=SELECT_BY_TYPE,.jlpt_level=LEVEL_N3,
        .duration_seconds={true,120},.type_quotas=&quota,.type_quota_count=1};
    ExamState state = {0}; EventBatch events = {0};
    OK(service_start_practice(&services,&learner,&config,now,&state,&events,NULL));
    assert(state.config.type_quota_count == 1 && state.config.type_quotas != &quota);
    assert(state.question_count.value == 1 && !events.count);
    int64_t id = state.exam_id; exam_state_free(&state);
    QuestionPage before = {0}, after = {0};
    QuestionPageInput input = {.exam_id=id,.section_position=1,.limit=10};
    OK(service_exam_get_section(&services,&learner,&input,now,&before,&events,NULL));
    assert(before.count == 1 && before.items[0].question.position == 1);
    sql("UPDATE questions SET prompt_json='{\"blocks\":[{\"type\":\"text\",\"text\":\"changed bank\"}]}' WHERE question_type='reading_short';");
    OK(service_exam_get_section(&services,&learner,&input,now,&after,&events,NULL));
    assert(before.items[0].question.prompt.json.length == after.items[0].question.prompt.json.length);
    assert(!memcmp(before.items[0].question.prompt.json.data,after.items[0].question.prompt.json.data,before.items[0].question.prompt.json.length));
    question_page_free(&before); question_page_free(&after); event_batch_free(&events);
}

/**
 * @brief Kiểm chứng <code>failures</code> hủy giao dịch <code>every</code>
 *   <code>creation</code> <code>stage</code> bằng dữ liệu thử.
 */
static void test_failures_rollback_every_creation_stage(void)
{
    const int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now);
    ExamConfig config = custom(); EventBatch events = {0}; ExamState state = {0};
    const char *counts[] = {"SELECT count(*) FROM exams","SELECT count(*) FROM attempts","SELECT count(*) FROM exam_snapshots","SELECT count(*) FROM exam_sections","SELECT count(*) FROM exam_type_quotas"};
    int64_t before[5]; for(int i=0;i<5;++i) before[i]=number(counts[i]);
    TypeQuota quota = {.question_type=QUESTION_READING_SHORT,.difficulty={true,1},.quantity=1};
    for(int mode=0;mode<2;++mode) {
        config = mode ? (ExamConfig){.exam_format=FORMAT_CUSTOM,.selection_mode=SELECT_BY_TYPE,.jlpt_level=LEVEL_N3,
            .duration_seconds={true,120},.type_quotas=&quota,.type_quota_count=1} : custom();
        for(int stage=1;stage<=5;++stage) {
            fail_stage=stage;
            CHECK(service_start_practice(&services,&learner,&config,clock_unix_seconds(),&state,&events,NULL),
                  stage == 4 ? APP_PAYLOAD_TOO_LARGE : stage == 5 ? APP_SERVER_BUSY : APP_INTERNAL_ERROR);
            fail_stage=0;
            for(int i=0;i<5;++i) assert(number(counts[i]) == before[i]);
            assert(sqlite3_get_autocommit(services.db) && !state.exam_id && !events.items && !events.count);
        }
    }
    config=custom();
    config.difficulty_quotas[0] = 100000;
    CHECK(service_start_practice(&services,&learner,&config,clock_unix_seconds(),&state,&events,NULL),APP_INSUFFICIENT_QUESTIONS);
    assert(number(counts[0]) == before[0]);
    config=custom(); config.duration_seconds.value = 0;
    CHECK(service_start_practice(&services,&learner,&config,clock_unix_seconds(),&state,&events,NULL),APP_INVALID_PAYLOAD);
    config=custom();
    CHECK(service_start_practice(&services,&learner,&config,NQ_MAX_SAFE_INTEGER,&state,&events,NULL),APP_INVALID_SESSION);
    assert(number(counts[0]) == before[0]);
}

/**
 * @brief Kiểm chứng xác thực <code>and</code> <code>input</code> bằng dữ liệu thử.
 */
static void test_auth_and_input(void)
{
    int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now), missing = {.connection={99,99},.hello_complete=true};
    ExamConfig config = custom(); ExamState state = {0}; EventBatch events = {0};
    CHECK(service_start_practice(&services,&missing,&config,now,&state,&events,NULL),APP_AUTH_REQUIRED);
    CHECK(service_start_practice(&services,&learner,NULL,now,&state,&events,NULL),APP_INVALID_PAYLOAD);
    CHECK(service_start_practice(&services,&learner,&config,-1,&state,&events,NULL),APP_INVALID_PAYLOAD);
    CHECK(service_start_practice(&services,&learner,&config,now,&state,NULL,NULL),APP_INVALID_PAYLOAD);
    DomainEvent sentinel = {0}; events=(EventBatch){.items=&sentinel,.count=1};
    CHECK(service_start_practice(&services,&learner,&config,now,&state,&events,NULL),APP_INVALID_PAYLOAD);
    assert(events.items == &sentinel && events.count == 1); events=(EventBatch){0};
    sql("UPDATE user_sessions SET revoked_at=created_at WHERE user_id=3;");
    CHECK(service_start_practice(&services,&learner,&config,now,&state,&events,NULL),APP_INVALID_SESSION);
}

/**
 * @brief Kiểm chứng hết thời gian chờ <code>uses</code> <code>existing</code>
 *   <code>lifecycle</code> bằng dữ liệu thử.
 */
static void test_timeout_uses_existing_lifecycle(void)
{
    int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now);
    ExamConfig config=custom(); config.duration_seconds.value=1;
    ExamState state={0}; EventBatch events={0};
    OK(service_start_practice(&services,&learner,&config,now,&state,&events,NULL));
    int64_t id=state.exam_id; exam_state_free(&state);
    sleep(2); now=clock_unix_seconds();
    OK(service_exam_get_state(&services,&learner,id,now,&state,&events,NULL));
    assert(state.status == STATUS_FINISHED && state.has_result && state.result.submit_reason == SUBMIT_TIMEOUT);
    assert(state.result.correct_count == 0 && events.count == 2);
    exam_state_free(&state); event_batch_free(&events);
    OK(service_exam_get_state(&services,&learner,id,now,&state,&events,NULL));
    assert(events.count == 0); exam_state_free(&state);
}

/* Mô phỏng ghép đề qua giây mới, không chờ thực hoặc thêm hook đồng hồ vào mã chạy thật. */
/**
 * @brief Tính hoặc chuyển <code>later</code> SQLite <code>clock</code> dùng trong
 *   practice_test.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] argc Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] argv Tham số chung của giao diện. Hàm này bỏ qua.
 */
static void later_sql_clock(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    (void)argc; (void)argv;
    sqlite3_result_int64(context, *(int64_t *)sqlite3_user_data(context));
}

/**
 * @brief Kiểm chứng <code>creation</code> <code>uses</code> <code>one</code>
 *   <code>server</code> <code>timestamp</code> bằng dữ liệu thử.
 */
static void test_creation_uses_one_server_timestamp(void)
{
    int64_t now=clock_unix_seconds(), later=now+2;
    RequestContext learner=authenticate(3,now);
    assert(sqlite3_create_function(services.db,"unixepoch",0,SQLITE_UTF8,&later,later_sql_clock,NULL,NULL) == SQLITE_OK);
    ExamConfig config=custom(); ExamState state={0}; EventBatch events={0};
    OK(service_start_practice(&services,&learner,&config,now,&state,&events,NULL));
    assert(state.created_at == now && state.started_at.value == now && state.deadline_at.value == now+120);
    assert(events.count == 0); exam_state_free(&state);
    assert(sqlite3_create_function(services.db,"unixepoch",0,SQLITE_UTF8,NULL,NULL,NULL,NULL) == SQLITE_OK);
}

/**
 * @brief Kiểm chứng <code>handler</code> dữ liệu trao đổi trên mạng <code>and</code>
 *   <code>extensions</code> bằng dữ liệu thử.
 */
static void test_handler_wire_and_extensions(void)
{
    int64_t now=clock_unix_seconds(); RequestContext learner=authenticate(3,now);
    const char *wire="{\"version\":1,\"type\":\"request\",\"request_id\":\"practice-unicode\",\"action\":\"START_PRACTICE\",\"payload\":{\"config\":{\"exam_format\":\"custom\",\"selection_mode\":\"total\",\"topic_id\":null,\"jlpt_level\":null,\"duration_seconds\":120,\"difficulty_quotas\":{\"1\":1,\"2\":0,\"3\":0,\"4\":0,\"5\":0},\"extension\":\"日本語\"},\"user_id\":2}}";
    ProtocolRequest request={0}; ProtocolResponse response={0}; EventBatch events={0}; bool close=false;
    OK(protocol_parse_request((const unsigned char *)wire,strlen(wire),&request,&close,NULL));
    OK(router_dispatch(&services,&learner,&request,now,&response,&events,NULL));
    protocol_request_free(&request);
    assert(response.ok && !strcmp(response.action_name,"START_PRACTICE") && !strcmp(response.request_id,"practice-unicode"));
    json_t *exam=json_object_get(response.payload,"exam");
    assert(!strcmp(json_string_value(json_object_get(exam,"mode")),"practice"));
    assert(json_integer_value(json_object_get(exam,"question_count")) == 1);
    OwnedBytes bytes={0}; OK(protocol_response_encode(&response,&bytes,NULL));
    assert(bytes.length && bytes.length <= NQ_MAX_FRAME_BYTES+4);
    owned_bytes_free(&bytes); protocol_response_free(&response); event_batch_free(&events);
    request=(ProtocolRequest){.action=ACTION_START_PRACTICE,.payload=json_pack("{s:n}","config")};
    CHECK(handle_start_practice(&services,&learner,&request,now,&response,&events,NULL),APP_INVALID_PAYLOAD);
    protocol_request_free(&request);
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    setup(); test_repository_and_transaction_ownership(); teardown();
    setup(); test_start_total_and_shared_core(); teardown();
    setup(); test_by_type_preserves_questions_and_snapshot(); teardown();
    setup(); test_failures_rollback_every_creation_stage(); teardown();
    setup(); test_auth_and_input(); teardown();
    setup(); test_timeout_uses_existing_lifecycle(); teardown();
    setup(); test_creation_uses_one_server_timestamp(); teardown();
    setup(); test_handler_wire_and_extensions(); teardown();
    puts("T11 practice: 8 groups; shared draft/plan/start/read/answers/score/timeout, auth, standalone questions/snapshots, rollback at every stage and wire OK");
    return 0;
}
