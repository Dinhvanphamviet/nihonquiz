#include "clock.h"
#include "database.h"
#include "exam_plan.h"
#include "router.h"
#include "service_context.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ServiceContext services;
#define OK(call) assert((call) == APP_OK)

/**
 * @brief Tính hoặc chuyển SQLite dùng trong exam_plan_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 */
static void sql(const char *text)
{
    char *message = NULL;
    int rc = sqlite3_exec(services.db, text, NULL, NULL, &message);
    if (rc != SQLITE_OK) fprintf(stderr, "Fixture SQL: %s\n", message);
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
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong exam_plan_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @return Giá trị số đã tính cho <code>scalar</code>.
 */
static int64_t scalar(const char *text)
{
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(services.db, text, -1, &stmt, NULL) == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_ROW);
    int64_t value = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    return value;
}

/**
 * @brief Kiểm chứng danh mục bằng dữ liệu thử.
 */
static void test_catalog(void)
{
    const int64_t now = clock_unix_seconds();
    RequestContext context = { .connection = {1, 1}, .hello_complete = true };
    Pagination page = {1, 0};
    TopicPage topics = {0};
    assert(service_topic_list(&services, &context, &page, &topics, NULL) == APP_AUTH_REQUIRED);
    SessionCredentials credentials = {0};
    SessionBindingChange change = {0};
    SessionRecord session = {0};
    OK(database_begin_immediate(services.db));
    OK(repo_create_session_tx(services.db, 1, now, &session, &credentials, NULL));
    OK(database_commit(services.db));
    OK(session_bind_connection(services.sessions, &session, context.connection, &change, NULL));
    session_credentials_clear(&credentials);
    context.has_session = true;
    OK(service_topic_list(&services, &context, &page, &topics, NULL));
    assert(topics.count == 1 && topics.has_more && topics.items[0].id == 1);
    topic_page_free(&topics);
    page.offset = 4;
    OK(service_topic_list(&services, &context, &page, &topics, NULL));
    assert(topics.count == 0 && !topics.has_more);
    topic_page_free(&topics);

    CatalogFilter filter = { .jlpt_level = LEVEL_N3, .topic_id = {true, 3}, .page = {1, 0} };
    QuestionTypePage types = {0};
    OK(service_question_type_list_available(&services, &context, &filter, &types, NULL));
    assert(types.count == 1 && types.has_more && types.items[0].question_type == QUESTION_READING_SHORT);
    assert(types.items[0].selection_unit == UNIT_QUESTION && types.items[0].available_count == 5);
    assert(types.items[0].level_counts[0] == 2 && types.items[0].level_counts[2] == 2 && types.items[0].level_counts[4] == 1);
    question_type_page_free(&types);

    const char request_json[] = "{\"version\":1,\"type\":\"request\",\"request_id\":\"catalog\","
        "\"action\":\"LIST_QUESTION_TYPES\",\"payload\":{\"jlpt_level\":\"N3\",\"topic_id\":3,\"limit\":1}}";
    ProtocolRequest request = {0};
    ProtocolResponse response = {0};
    EventBatch events = {0};
    bool close = false;
    OK(protocol_parse_request((const unsigned char *)request_json, sizeof request_json - 1, &request, &close, NULL));
    OK(router_dispatch(&services, &context, &request, now, &response, &events, NULL));
    json_t *item = json_array_get(json_object_get(response.payload, "items"), 0);
    assert(strcmp(json_string_value(json_object_get(item, "question_type")), "reading_short") == 0);
    assert(json_integer_value(json_object_get(item, "level_5_count")) == 1);
    assert(json_is_true(json_object_get(response.payload, "has_more")));
    protocol_request_free(&request);
    protocol_response_free(&response);
    event_batch_free(&events);
    session_detach_connection(services.sessions, context.connection);
}

/**
 * @brief Kiểm chứng bản dữ liệu cố định <code>and</code> hủy giao dịch bằng dữ liệu thử.
 */
static void test_snapshot_and_rollback(void)
{
    ExamConfig total = { .duration_seconds = {true, 900}, .difficulty_quotas = {2, 0, 0, 0, 0} };
    ExamPlan plan = {0};
    assert(service_exam_plan_build_tx(&services, &total, &plan, NULL) == APP_INVALID_STATE);
    OK(database_begin_immediate(services.db));
    OK(service_exam_plan_build_tx(&services, &total, &plan, NULL));
    assert(plan.section_count == 1 && plan.question_count == 2);
    OK(repo_exam_plan_store_tx(&services, 11, &plan, NULL));
    assert(scalar("SELECT count(*) FROM exam_snapshots WHERE exam_id=11") > 0);
    /* A stale payload must leave the previous draft in place inside the caller transaction. */
    const int64_t first = scalar("SELECT entry_id FROM exam_snapshots WHERE exam_id=11 AND position=1");
    char *snapshot = plan.snapshots[0].snapshot_json.data;
    assert(snapshot[0] == '{');
    char *value = strstr(snapshot, "\"difficulty\":");
    assert(value);
    value[1] = 'X';
    assert(repo_exam_plan_store_tx(&services, 11, &plan, NULL) == APP_INSUFFICIENT_QUESTIONS);
    assert(!sqlite3_get_autocommit(services.db));
    assert(scalar("SELECT entry_id FROM exam_snapshots WHERE exam_id=11 AND position=1") == first);
    OK(database_rollback(services.db));
    assert(scalar("SELECT count(*) FROM exam_snapshots WHERE exam_id=11") == 0);
    exam_plan_free(&plan);

    TypeQuota quotas[] = {
        { QUESTION_READING_SHORT, {false, 0}, 1 },
        { QUESTION_SENTENCE_COMPOSITION, {true, 3}, 1 },
        { QUESTION_READING_SHORT, {true, 1}, 1 }
    };
    ExamConfig by_type = { .selection_mode = SELECT_BY_TYPE, .jlpt_level = LEVEL_N3,
        .duration_seconds = {true, 1800}, .type_quotas = quotas, .type_quota_count = 3 };
    OK(database_begin_immediate(services.db));
    ExamConfig copy = {0};
    OK(service_exam_config_validate_tx(&services, &by_type, &copy, NULL));
    assert(copy.type_quotas != quotas && copy.type_quota_count == 3);
    exam_config_free(&copy);
    OK(service_exam_plan_build_tx(&services, &by_type, &plan, NULL));
    assert(plan.snapshot_count == 3 && plan.question_count == 3);
    assert(plan.snapshots[0].placement.entry_id == 31);
    OK(repo_exam_plan_store_tx(&services, 12, &plan, NULL));
    sql("UPDATE exams SET started_at=unixepoch() WHERE id=12");
    assert(scalar("SELECT count(*) FROM exam_payload WHERE exam_id=12") == 3);
    assert(repo_exam_plan_store_tx(&services, 12, &plan, NULL) == APP_INVALID_STATE);
    exam_plan_free(&plan);
    OK(database_rollback(services.db));

    OK(database_begin_immediate(services.db));
    quotas[0].quantity = 5;
    assert(service_exam_plan_build_tx(&services, &by_type, &plan, NULL) == APP_INSUFFICIENT_QUESTIONS);
    quotas[0] = quotas[2];
    assert(service_exam_plan_build_tx(&services, &by_type, &plan, NULL) == APP_INVALID_PAYLOAD);
    OK(database_rollback(services.db));
}

/**
 * @brief Kiểm chứng <code>jlpt</code> bằng dữ liệu thử.
 */
static void test_jlpt(void)
{
    ExamConfig config = { .exam_format = FORMAT_JLPT, .jlpt_level = LEVEL_N3,
        .difficulty_quotas = {1, 0, 1, 0, 0} };
    ExamConfig normalized = {0};
    SectionList sections = {0};
    CandidateList candidates = {0};
    OK(database_begin_read(services.db));
    OK(service_exam_config_validate_tx(&services, &config, &normalized, NULL));
    assert(normalized.duration_seconds.value == 8400);
    OK(service_exam_sections_build_tx(&services, &normalized, &sections, NULL));
    assert(sections.count == 3 && sections.items[1].start_offset_seconds == 1800);
    assert(sections.items[2].start_offset_seconds == 6000 && sections.items[2].section_code == SECTION_LISTENING);
    OK(repo_question_candidates_load_tx(&services, &normalized, &sections, &candidates, NULL));
    bool seen_listening = false;
    for (size_t i = 0; i < candidates.count; ++i)
        if (candidates.items[i].entry_id == 32) seen_listening = candidates.items[i].section_position == 3;
    assert(seen_listening);
    ExamPlan plan = {0};
    assert(service_exam_plan_build_tx(&services, &config, &plan, NULL) == APP_INSUFFICIENT_QUESTIONS);
    candidate_list_free(&candidates);
    section_list_free(&sections);
    exam_config_free(&normalized);
    OK(database_rollback(services.db));

    OK(database_begin_immediate(services.db));
    sql("INSERT INTO bank_question_ids VALUES(100); INSERT INTO bank_question_details(id) VALUES(100);"
        "INSERT INTO questions(id,entry_id,position,topic_id,jlpt_level,question_type,difficulty,"
        "prompt_json,correct_option_position) "
        "SELECT 100,100,1,topic_id,'N3',question_type,difficulty,prompt_json,correct_option_position "
        "FROM questions WHERE id=1;"
        "INSERT INTO question_options(question_id,position,content_json) "
        "SELECT 100,position,content_json FROM question_options WHERE question_id=1;");
    config.difficulty_quotas[0] = 2;
    OK(service_exam_plan_build_tx(&services, &config, &plan, NULL));
    assert(plan.snapshot_count == 3 && plan.question_count == 3);
    for (size_t i = 0; i < plan.snapshot_count; ++i)
        assert(plan.snapshots[i].placement.section_position == (int64_t)i + 1);
    assert(plan.snapshots[0].placement.entry_id == 100 && plan.snapshots[2].placement.entry_id == 32);
    exam_plan_free(&plan);
    OK(database_rollback(services.db));
}

/**
 * @brief Kiểm tra <code>subset</code>.
 * @param[in] groups Giá trị <code>groups</code> do bên gọi truyền vào.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @param[in] mask Giá trị <code>mask</code> do bên gọi truyền vào.
 * @param[in] easy Giá trị <code>easy</code> do bên gọi truyền vào.
 * @param[in] medium Giá trị <code>medium</code> do bên gọi truyền vào.
 * @return Giá trị số đã tính cho <code>check</code> <code>subset</code>.
 */
static int check_subset(const QuestionCandidate groups[], size_t count, unsigned mask, int64_t easy, int64_t medium)
{
    unsigned sections = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!(mask & (1u << i))) continue;
        sections |= 1u << (groups[i].section_position - 1);
        easy -= (groups[i].difficulty == 1);
        medium -= (groups[i].difficulty == 3);
    }
    return sections == 7 && easy == 0 && medium == 0;
}

/**
 * @brief Kiểm chứng <code>exact</code> <code>selection</code> bằng dữ liệu thử.
 */
static void test_exact_selection(void)
{
    QuestionCandidate groups[8] = {
        {.entry_id=1,.section_position=1,.difficulty=1},
        {.entry_id=2,.section_position=1,.difficulty=1},
        {.entry_id=3,.section_position=2,.difficulty=3},
        {.entry_id=4,.section_position=2,.difficulty=1},
        {.entry_id=5,.section_position=2,.difficulty=1},
        {.entry_id=6,.section_position=3,.difficulty=3},
        {.entry_id=7,.section_position=3,.difficulty=1},
        {.entry_id=8,.section_position=3,.difficulty=3}
    };
    CandidateList list = { groups, 8 };
    for (int easy = 0; easy <= 7; ++easy) {
        for (int medium = 0; medium <= 8; ++medium) {
            if (!easy && !medium) continue;
            bool possible = false;
            for (unsigned mask = 0; mask < 256; ++mask)
                if (check_subset(groups, list.count, mask, easy, medium)) possible = true;
            QuestionSelection selected = {0};
            const int64_t quotas[5] = {easy, 0, medium};
            AppErrorCode code = select_questions_total(&list, quotas, 3, &selected, NULL);
            assert(code == (possible ? APP_OK : APP_INSUFFICIENT_QUESTIONS));
            if (possible) {
                unsigned mask = 0;
                for (size_t i = 0; i < selected.count; ++i)
                    mask |= 1u << (selected.items[i].entry_id - 1);
                assert(check_subset(groups, list.count, mask, easy, medium));
            }
            question_selection_free(&selected);
        }
    }
    QuestionCandidate *singletons = calloc(1500, sizeof *singletons);
    assert(singletons);
    for (size_t i = 0; i < 1500; ++i) {
        singletons[i].entry_id = (int64_t)i + 1;
        singletons[i].section_position = (int64_t)(i % 3) + 1;
        singletons[i].difficulty = (int64_t)(i % 5) + 1;
    }
    list = (CandidateList){ singletons, 1500 };
    QuestionSelection selected = {0};
    const int64_t quotas[5] = {120, 120, 120, 120, 120};
    OK(select_questions_total(&list, quotas, 3, &selected, NULL));
    assert(selected.count == 600);
    question_selection_free(&selected);
    free(singletons);
}

/**
 * @brief Kiểm chứng kích thước bằng dữ liệu thử.
 */
static void test_size(void)
{
    OK(database_begin_read(services.db));
    ExamConfig config = { .duration_seconds = {true, 900}, .difficulty_quotas = {2, 0, 0, 0, 0} };
    ExamPlan plan = {0};
    OK(service_exam_plan_build_tx(&services, &config, &plan, NULL));
    PlannedQuestion *group = &plan.snapshots[0];
    json_t *snapshot = json_loads(group->snapshot_json.data, 0, NULL);
    assert(snapshot);
    char *large = malloc(NQ_MAX_FRAME_BYTES + 1);
    assert(large);
    memset(large, 'x', NQ_MAX_FRAME_BYTES);
    large[NQ_MAX_FRAME_BYTES] = 0;
    owned_string_free(&group->snapshot_json);
    assert(json_object_set_new(snapshot, "transcript", json_string(large)) == 0);
    group->snapshot_json.data = json_dumps(snapshot, JSON_COMPACT);
    assert(group->snapshot_json.data);
    group->snapshot_json.length = strlen(group->snapshot_json.data);
    assert(group->snapshot_json.length > NQ_MAX_FRAME_BYTES);
    OK(exam_plan_validate_payload_sizes(&plan, NULL));
    assert(json_object_set_new(snapshot, "instructions", json_pack("{s:[{s:s,s:s}]}", "blocks", "type", "text",
                                                                    "text", large)) == 0);
    owned_string_free(&group->snapshot_json);
    group->snapshot_json.data = json_dumps(snapshot, JSON_COMPACT);
    assert(group->snapshot_json.data);
    group->snapshot_json.length = strlen(group->snapshot_json.data);
    assert(exam_plan_validate_payload_sizes(&plan, NULL) == APP_PAYLOAD_TOO_LARGE);
    free(large);
    json_decref(snapshot);
    exam_plan_free(&plan);
    OK(database_rollback(services.db));
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    assert(sqlite3_open(":memory:", &services.db) == SQLITE_OK);
    load_sql("../build/test-schema.sql");
    load_sql("../sql/demo.sql");
    OK(session_registry_create(&services.sessions, NULL));
    test_catalog();
    test_snapshot_and_rollback();
    test_jlpt();
    test_exact_selection();
    test_size();
    session_registry_destroy(&services.sessions);
    assert(sqlite3_close(services.db) == SQLITE_OK);
    puts("T09.1: catalog, exact fit, by-type inventory, sizing and snapshot rollback OK");
    return 0;
}
