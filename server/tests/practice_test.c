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

static void sql(const char *statement)
{
    char *message = NULL;
    int rc = sqlite3_exec(services.db, statement, NULL, NULL, &message);
    if (rc != SQLITE_OK) fprintf(stderr, "%s\n%s\n", message, statement);
    sqlite3_free(message);
    assert(rc == SQLITE_OK);
}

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

static void setup(void)
{
    services = (ServiceContext){ .config=&config };
    assert(sqlite3_open(":memory:", &services.db) == SQLITE_OK);
    load_sql("../sql/schema.sql");
    load_sql("../sql/demo.sql");
    OK(session_registry_create(&services.sessions, NULL));
}

static void teardown(void)
{
    session_registry_destroy(&services.sessions);
    assert(sqlite3_close(services.db) == SQLITE_OK);
}

static RequestContext authenticate(int64_t user, int64_t now)
{
    RequestContext context = {.connection={(uint64_t)user,(uint64_t)user},.hello_complete=true,.has_session=true};
    SessionRecord session = {0};
    SessionCredentials credentials = {0};
    SessionBindingChange change = {0};
    OK(database_begin_immediate(services.db));
    OK(session_create_tx(services.db, user, now, &session, &credentials, NULL));
    OK(database_commit(services.db));
    OK(session_bind_connection(services.sessions, &session, context.connection, &change, NULL));
    session_credentials_clear(&credentials);
    return context;
}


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
AppErrorCode __real_exam_plan_store_tx(ServiceContext *, int64_t, const ExamPlan *, AppError *);
AppErrorCode __wrap_exam_plan_store_tx(ServiceContext *s, int64_t id, const ExamPlan *p, AppError *e)
{ ++calls[0]; return fail_stage == 1 ? APP_INTERNAL_ERROR : __real_exam_plan_store_tx(s,id,p,e); }
AppErrorCode __real_exam_start_tx(ServiceContext *, int64_t, int64_t, EventBatch *, AppError *);
AppErrorCode __wrap_exam_start_tx(ServiceContext *s, int64_t id, int64_t now, EventBatch *out, AppError *e)
{ ++calls[1]; return fail_stage == 2 ? APP_INTERNAL_ERROR : __real_exam_start_tx(s,id,now,out,e); }
AppErrorCode __real_exam_get_state_tx(ServiceContext *, int64_t, int64_t, int64_t, ExamState *, AppError *);
AppErrorCode __wrap_exam_get_state_tx(ServiceContext *s, int64_t user, int64_t id, int64_t now, ExamState *out, AppError *e)
{ ++calls[2]; return fail_stage == 3 ? APP_INTERNAL_ERROR : __real_exam_get_state_tx(s,user,id,now,out,e); }
AppErrorCode __real_exam_started_response_fits(const ExamState *, const char *);
AppErrorCode __wrap_exam_started_response_fits(const ExamState *state, const char *action)
{ ++calls[3]; assert(!strcmp(action,"START_PRACTICE")); return fail_stage == 4 ? APP_PAYLOAD_TOO_LARGE : __real_exam_started_response_fits(state,action); }
AppErrorCode __real_database_commit(sqlite3 *);
AppErrorCode __wrap_database_commit(sqlite3 *db)
{ ++calls[4]; return fail_stage == 5 ? APP_SERVER_BUSY : __real_database_commit(db); }

static ExamConfig custom(void)
{ return (ExamConfig){.exam_format=FORMAT_CUSTOM,.selection_mode=SELECT_TOTAL,
    .duration_seconds={true,120},.difficulty_quotas={1,0,0,0,0}}; }

static void test_repository_and_transaction_ownership(void)
{
    ExamConfig config = custom(); int64_t id = -1;
    CHECK(practice_exam_insert_tx(services.db,3,&config,&id,NULL),APP_INVALID_STATE);
    assert(id == -1);
    OK(database_begin_immediate(services.db));
    OK(practice_exam_insert_tx(services.db,3,&config,&id,NULL));
    assert(id > 0 && number("SELECT count(*) FROM attempts WHERE exam_id=(SELECT max(id) FROM exams)") == 1);
    assert(number("SELECT room_code IS NULL AND mode='practice' AND started_at IS NULL FROM exams ORDER BY id DESC LIMIT 1") == 1);
    database_rollback(services.db);
    const int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now);
    int64_t count = number("SELECT count(*) FROM exams");
    EventBatch events = {0}; ExamState state = {0};
    OK(database_begin_immediate(services.db));
    CHECK(practice_start(&services,&learner,&config,now,&state,&events,NULL),APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db) && number("SELECT count(*) FROM exams") == count);
    database_rollback(services.db);
    assert(!events.count && !state.exam_id);
}

static void test_start_total_and_shared_core(void)
{
    const int64_t now = clock_unix_seconds();
    RequestContext learner = authenticate(3,now), other = authenticate(2,now);
    ExamConfig config = custom(); ExamState state = {0}; EventBatch events = {0};
    int before[5]; memcpy(before,calls,sizeof calls);
    OK(practice_start(&services,&learner,&config,now,&state,&events,NULL));
    for (int i=0;i<5;++i) assert(calls[i] == before[i]+1);
    assert(state.mode == MODE_PRACTICE && state.status == STATUS_RUNNING && state.question_count.value == 1);
    assert(state.started_at.value == now && state.deadline_at.value == now+120 && state.section_count == 1);
    assert(state.attempt.answers_revision == 0 && !state.attempt.submitted_at.has_value && state.attempt.answer_count == 0);
    assert(events.count == 0); /* Bắt đầu luyện tập không được phát sự kiện của phòng thi. */
    int64_t id = state.exam_id; exam_state_free(&state);
    CHECK(exam_get_state(&services,&other,id,now,&state,&events,NULL),APP_FORBIDDEN);
    GroupPage groups = {0};
    OK(exam_get_section(&services,&learner,&(GroupPageInput){.exam_id=id,.section_position=1,.limit=10},now,&groups,&events,NULL));
    assert(groups.count == 1 && groups.groups[0].question_count == 1);
    group_page_free(&groups);
    /* Đọc đáp án chuẩn từ snapshot đã ghép; không viết lại cách chấm điểm trong test. */
    char query[256]; snprintf(query,sizeof query,"SELECT correct_option_position FROM exam_questions WHERE exam_id=%lld",(long long)id);
    int64_t correct = number(query);
    AnswerMutation mutation = {0};
    OK(exam_update_answer(&services,&learner,&(AnswerUpdateInput){id,1,correct},now,&mutation,&events,NULL));
    assert(mutation.answers_revision == 1); event_batch_free(&events);
    OK(exam_clear_answer(&services,&learner,&(AnswerClearInput){id,1},now,&mutation,&events,NULL));
    assert(mutation.answers_revision == 2); event_batch_free(&events);
    OK(exam_update_answer(&services,&learner,&(AnswerUpdateInput){id,1,correct},now,&mutation,&events,NULL));
    event_batch_free(&events);
    Result result = {0};
    OK(exam_submit(&services,&learner,id,now,&result,&events,NULL));
    assert(result.correct_count == 1 && result.question_count == 1 && result.mode == MODE_PRACTICE);
    assert(events.count == 2);
    for(size_t i=0;i<events.count;++i) assert(events.items[i].audience == AUDIENCE_USER && events.items[i].target_id == 3);
    event_batch_free(&events); result_free(&result);
    OK(exam_get_state(&services,&learner,id,now,&state,&events,NULL));
    assert(state.status == STATUS_FINISHED && state.has_result);
    exam_state_free(&state); event_batch_free(&events);
}

static void test_by_type_preserves_groups_and_snapshot(void)
{
    int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now);
    TypeQuota quota = {.question_type=QUESTION_READING_SHORT,.difficulty={true,2},.quantity=1};
    ExamConfig config = {.exam_format=FORMAT_CUSTOM,.selection_mode=SELECT_BY_TYPE,.jlpt_level=LEVEL_N3,
        .duration_seconds={true,120},.type_quotas=&quota,.type_quota_count=1};
    ExamState state = {0}; EventBatch events = {0};
    OK(practice_start(&services,&learner,&config,now,&state,&events,NULL));
    assert(state.config.type_quota_count == 1 && state.config.type_quotas != &quota);
    assert(state.question_count.value > 1 && !events.count);
    int64_t id = state.exam_id; exam_state_free(&state);
    GroupPage before = {0}, after = {0};
    GroupPageInput input = {.exam_id=id,.section_position=1,.limit=10};
    OK(exam_get_section(&services,&learner,&input,now,&before,&events,NULL));
    assert(before.count == 1 && before.groups[0].question_count > 1);
    sql("UPDATE questions SET prompt_json='{\"blocks\":[{\"type\":\"text\",\"text\":\"changed bank\"}]}' WHERE question_type='reading_short';");
    OK(exam_get_section(&services,&learner,&input,now,&after,&events,NULL));
    assert(before.groups[0].questions[0].prompt.json.length == after.groups[0].questions[0].prompt.json.length);
    assert(!memcmp(before.groups[0].questions[0].prompt.json.data,after.groups[0].questions[0].prompt.json.data,before.groups[0].questions[0].prompt.json.length));
    group_page_free(&before); group_page_free(&after); event_batch_free(&events);
}

static void test_failures_rollback_every_creation_stage(void)
{
    const int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now);
    ExamConfig config = custom(); EventBatch events = {0}; ExamState state = {0};
    const char *counts[] = {"SELECT count(*) FROM exams","SELECT count(*) FROM attempts","SELECT count(*) FROM exam_groups","SELECT count(*) FROM exam_sections","SELECT count(*) FROM exam_type_quotas"};
    int64_t before[5]; for(int i=0;i<5;++i) before[i]=number(counts[i]);
    TypeQuota quota = {.question_type=QUESTION_READING_SHORT,.difficulty={true,2},.quantity=1};
    for(int mode=0;mode<2;++mode) {
        config = mode ? (ExamConfig){.exam_format=FORMAT_CUSTOM,.selection_mode=SELECT_BY_TYPE,.jlpt_level=LEVEL_N3,
            .duration_seconds={true,120},.type_quotas=&quota,.type_quota_count=1} : custom();
        for(int stage=1;stage<=5;++stage) {
            fail_stage=stage;
            CHECK(practice_start(&services,&learner,&config,clock_unix_seconds(),&state,&events,NULL),
                  stage == 4 ? APP_PAYLOAD_TOO_LARGE : stage == 5 ? APP_SERVER_BUSY : APP_INTERNAL_ERROR);
            fail_stage=0;
            for(int i=0;i<5;++i) assert(number(counts[i]) == before[i]);
            assert(sqlite3_get_autocommit(services.db) && !state.exam_id && !events.items && !events.count);
        }
    }
    config=custom();
    config.difficulty_quotas[0] = 100000;
    CHECK(practice_start(&services,&learner,&config,clock_unix_seconds(),&state,&events,NULL),APP_INSUFFICIENT_QUESTIONS);
    assert(number(counts[0]) == before[0]);
    config=custom(); config.duration_seconds.value = 0;
    CHECK(practice_start(&services,&learner,&config,clock_unix_seconds(),&state,&events,NULL),APP_INVALID_PAYLOAD);
    config=custom();
    CHECK(practice_start(&services,&learner,&config,NQ_MAX_SAFE_INTEGER,&state,&events,NULL),APP_INVALID_SESSION);
    assert(number(counts[0]) == before[0]);
}

static void test_auth_and_input(void)
{
    int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now), missing = {.connection={99,99},.hello_complete=true};
    ExamConfig config = custom(); ExamState state = {0}; EventBatch events = {0};
    CHECK(practice_start(&services,&missing,&config,now,&state,&events,NULL),APP_AUTH_REQUIRED);
    CHECK(practice_start(&services,&learner,NULL,now,&state,&events,NULL),APP_INVALID_PAYLOAD);
    CHECK(practice_start(&services,&learner,&config,-1,&state,&events,NULL),APP_INVALID_PAYLOAD);
    CHECK(practice_start(&services,&learner,&config,now,&state,NULL,NULL),APP_INVALID_PAYLOAD);
    DomainEvent sentinel = {0}; events=(EventBatch){.items=&sentinel,.count=1};
    CHECK(practice_start(&services,&learner,&config,now,&state,&events,NULL),APP_INVALID_PAYLOAD);
    assert(events.items == &sentinel && events.count == 1); events=(EventBatch){0};
    sql("UPDATE user_sessions SET revoked_at=created_at WHERE user_id=3;");
    CHECK(practice_start(&services,&learner,&config,now,&state,&events,NULL),APP_INVALID_SESSION);
}

static void test_timeout_uses_existing_lifecycle(void)
{
    int64_t now = clock_unix_seconds(); RequestContext learner = authenticate(3,now);
    ExamConfig config=custom(); config.duration_seconds.value=1;
    ExamState state={0}; EventBatch events={0};
    OK(practice_start(&services,&learner,&config,now,&state,&events,NULL));
    int64_t id=state.exam_id; exam_state_free(&state);
    sleep(2); now=clock_unix_seconds();
    OK(exam_get_state(&services,&learner,id,now,&state,&events,NULL));
    assert(state.status == STATUS_FINISHED && state.has_result && state.result.submit_reason == SUBMIT_TIMEOUT);
    assert(state.result.correct_count == 0 && events.count == 2);
    exam_state_free(&state); event_batch_free(&events);
    OK(exam_get_state(&services,&learner,id,now,&state,&events,NULL));
    assert(events.count == 0); exam_state_free(&state);
}

/* Mô phỏng ghép đề qua giây mới, không chờ thực hoặc thêm hook đồng hồ vào mã chạy thật. */
static void later_sql_clock(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    (void)argc; (void)argv;
    sqlite3_result_int64(context, *(int64_t *)sqlite3_user_data(context));
}

static void test_creation_uses_one_server_timestamp(void)
{
    int64_t now=clock_unix_seconds(), later=now+2;
    RequestContext learner=authenticate(3,now);
    assert(sqlite3_create_function(services.db,"unixepoch",0,SQLITE_UTF8,&later,later_sql_clock,NULL,NULL) == SQLITE_OK);
    ExamConfig config=custom(); ExamState state={0}; EventBatch events={0};
    OK(practice_start(&services,&learner,&config,now,&state,&events,NULL));
    assert(state.created_at == now && state.started_at.value == now && state.deadline_at.value == now+120);
    assert(events.count == 0); exam_state_free(&state);
    assert(sqlite3_create_function(services.db,"unixepoch",0,SQLITE_UTF8,NULL,NULL,NULL,NULL) == SQLITE_OK);
}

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

int main(void)
{
    setup(); test_repository_and_transaction_ownership(); teardown();
    setup(); test_start_total_and_shared_core(); teardown();
    setup(); test_by_type_preserves_groups_and_snapshot(); teardown();
    setup(); test_failures_rollback_every_creation_stage(); teardown();
    setup(); test_auth_and_input(); teardown();
    setup(); test_timeout_uses_existing_lifecycle(); teardown();
    setup(); test_creation_uses_one_server_timestamp(); teardown();
    setup(); test_handler_wire_and_extensions(); teardown();
    puts("T11 practice: 8 groups; shared draft/plan/start/read/answers/score/timeout, auth, whole groups/snapshots, rollback at every stage and wire OK");
    return 0;
}
