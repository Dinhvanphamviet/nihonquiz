#define _POSIX_C_SOURCE 200809L
#include "answer_reader.h"
#include "../src/net/net_internal.h"
#include "clock.h"
#include "config.h"
#include "database.h"
#include "assets.h"
#include "auth.h"
#include "content.h"
#include "errors.h"
#include "events.h"
#include "exam_plan.h"
#include "exam.h"
#include "history.h"
#include "models.h"
#include "logger.h"
#include "net.h"
#include "password.h"
#include "permissions.h"
#include "practice.h"
#include "protocol.h"
#include "questions.h"
#include "question_bank.h"
#include "rooms.h"
#include "router.h"
#include "service_context.h"
#include "session.h"
#include "users.h"
#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/*
 * Kiểm tra khi biên dịch: chữ ký handler phải khớp kiểu callback của router.
 * _Generic không thực thi địa chỉ hàm, nên không cần stub giả cho handler.
 */
#define CHECK_HANDLER(name) _Static_assert(_Generic(&handle_##name, ProtocolHandler: 1, default: 0), "handler signature: " #name);
NQ_VIET_HANDLERS(CHECK_HANDLER)
NQ_QUAN_HANDLERS(CHECK_HANDLER)
#define CHECK_BANK_HANDLER(action, name) CHECK_HANDLER(name)
NQ_BANK_ACTIONS(CHECK_BANK_HANDLER)
#undef CHECK_BANK_HANDLER
#undef CHECK_HANDLER

#define COUNT_HANDLER(name) + 1
_Static_assert(0 NQ_VIET_HANDLERS(COUNT_HANDLER) == 10, "10 Viet handlers");
_Static_assert(0 NQ_QUAN_HANDLERS(COUNT_HANDLER) == 19, "19 Quan handlers");
_Static_assert(0 NQ_VIET_HANDLERS(COUNT_HANDLER) NQ_QUAN_HANDLERS(COUNT_HANDLER) == 29, "29 core action handlers");
_Static_assert(0 NQ_ACTIONS(COUNT_HANDLER) == 42, "42 shared protocol actions");
#undef COUNT_HANDLER
#define COUNT_BANK_HANDLER(action, name) + 1
_Static_assert(0 NQ_BANK_ACTIONS(COUNT_BANK_HANDLER) == 13, "13 bank handlers");
#undef COUNT_BANK_HANDLER

/**
 * @brief Sao chép chuỗi.
 * @param[in] s Chuỗi hoặc dãy byte <code>s</code> do bên gọi cung cấp.
 * @return Giá trị kiểu <code>OwnedString</code> tương ứng với kết quả xử lý.
 */
static OwnedString copy_string(const char *s)
{
    size_t n = strlen(s);
    char *data = malloc(n + 1);
    assert(data != NULL);
    memcpy(data, s, n + 1);
    return (OwnedString){data, n};
}

/**
 * @brief Kiểm chứng dữ liệu trao đổi trên mạng <code>names</code> bằng dữ liệu thử.
 */
static void test_wire_names(void)
{
#define HANDLER_NAME(name) #name,
#define BANK_HANDLER_NAME(action, name) #name,
    const char *handlers[] = {
        NQ_VIET_HANDLERS(HANDLER_NAME) NQ_QUAN_HANDLERS(HANDLER_NAME)
        NQ_BANK_ACTIONS(BANK_HANDLER_NAME)
    };
#undef BANK_HANDLER_NAME
#undef HANDLER_NAME
    bool covered[ACTION_BANK_UPLOAD_ABORT + 1] = {false};
    for (size_t i = 0; i < sizeof handlers / sizeof *handlers; ++i) {
        char action[65] = {0}; size_t length = strlen(handlers[i]);
        assert(length < sizeof action);
        for (size_t j = 0; j < length; ++j) action[j] = (char)toupper((unsigned char)handlers[i][j]);
        ProtocolAction parsed = protocol_action_parse((StringView){action, length});
        assert(parsed != ACTION_UNKNOWN && !covered[parsed]);
        covered[parsed] = true;
    }
#define CHECK_COVERED(name) assert(covered[ACTION_##name]);
    NQ_ACTIONS(CHECK_COVERED)
#undef CHECK_COVERED
    assert(app_error_code_string(APP_OK) == NULL);
#define CHECK_ERROR(name) assert(strcmp(app_error_code_string(APP_##name), #name) == 0);
    APP_ERROR_CODES(CHECK_ERROR)
#undef CHECK_ERROR
    assert(strcmp(app_error_code_string((AppErrorCode)-1), "INTERNAL_ERROR") == 0);
#define CHECK_ACTION(name) do { \
    assert(strcmp(protocol_action_string(ACTION_##name), #name) == 0); \
    assert(protocol_action_parse((StringView){#name, sizeof(#name) - 1}) == ACTION_##name); \
} while (0);
    NQ_ACTIONS(CHECK_ACTION)
#undef CHECK_ACTION
    /* Buffer không phải chuỗi C; parser phải dùng đúng độ dài byte truyền vào. */
    const char action_bytes[] = {'P', 'I', 'N', 'G', 'X'};
    assert(protocol_action_parse((StringView){action_bytes, 4}) == ACTION_PING);
    assert(protocol_action_parse((StringView){action_bytes, 5}) == ACTION_UNKNOWN);
    assert(protocol_action_parse((StringView){NULL, 0}) == ACTION_UNKNOWN);
    assert(protocol_action_parse((StringView){"ping", 4}) == ACTION_UNKNOWN);
#define CHECK_QUESTION(symbol, wire) assert(strcmp(question_type_string(QUESTION_##symbol), #wire) == 0);
    NQ_QUESTION_TYPES(CHECK_QUESTION)
#undef CHECK_QUESTION
    assert(question_type_string(QUESTION_TYPE_NONE) == NULL);
}

/**
 * @brief Kiểm chứng <code>validation</code> bằng dữ liệu thử.
 */
static void test_validation(void)
{
    assert(validate_safe_integer(NQ_MAX_SAFE_INTEGER, 0, NQ_MAX_SAFE_INTEGER) == APP_OK);
    assert(validate_safe_integer(NQ_MAX_SAFE_INTEGER + 1, 0, NQ_MAX_SAFE_INTEGER) == APP_INVALID_PAYLOAD);
    assert(validate_safe_integer(-1, 0, 100) == APP_INVALID_PAYLOAD);
    assert(validate_safe_integer(1, 2, 1) == APP_INVALID_PAYLOAD);
    Pagination page = {0}; PaginationInput input = {0};
    assert(validate_pagination(&input, &page) == APP_OK && page.limit == 20 && page.offset == 0);
    input = (PaginationInput){.has_limit = true, .limit = 100, .has_offset = true, .offset = NQ_MAX_SAFE_INTEGER};
    assert(validate_pagination(&input, &page) == APP_OK && page.offset == NQ_MAX_SAFE_INTEGER);
    const int64_t bad_limits[] = {0, -1, 101, NQ_MAX_SAFE_INTEGER + 1};
    for (size_t i = 0; i < sizeof bad_limits / sizeof *bad_limits; ++i) {
        input.limit = bad_limits[i];
        assert(validate_pagination(&input, &page) == APP_INVALID_PAYLOAD && page.limit == 0);
    }
    int64_t cursor = 0, limit = 0;
    assert(validate_cursor_page(false, -1, false, -1, 5, 10, &cursor, &limit) == APP_OK && limit == 5);
    assert(validate_cursor_page(true, 20, true, 10, 5, 10, &cursor, &limit) == APP_OK && cursor == 20);
    assert(validate_cursor_page(true, -1, false, 0, 100, 100, &cursor, &limit) == APP_INVALID_PAYLOAD);
    assert(validate_cursor_page(false, 0, true, 101, 100, 100, &cursor, &limit) == APP_INVALID_PAYLOAD);
    assert(validate_cursor_page(false, 0, false, 0, 11, 10, &cursor, &limit) == APP_INVALID_PAYLOAD);

    const char *bad_json[] = {"{\"n\":null}", "{\"n\":true}", "{\"n\":1.5}", "{\"n\":\"1\"}", "{\"n\":9007199254740992}"};
    bool present = true; int64_t number = -1;
    for (size_t i = 0; i < sizeof bad_json / sizeof *bad_json; ++i) {
        json_t *object = json_loads(bad_json[i], 0, NULL); assert(object);
        assert(protocol_read_integer(object, "n", true, 0, NQ_MAX_SAFE_INTEGER, &present, &number) == APP_INVALID_PAYLOAD);
        assert(!present && number == 0); json_decref(object);
    }
    json_t *object = json_object(); assert(object);
    assert(protocol_read_integer(object, "n", false, 0, 100, &present, &number) == APP_OK && !present);
    assert(protocol_read_integer(object, "n", true, 0, 100, &present, &number) == APP_INVALID_PAYLOAD);
    assert(json_object_set_new(object, "n", json_integer(0)) == 0);
    assert(protocol_read_integer(object, "n", true, 0, 100, &present, &number) == APP_OK && present && number == 0);
    json_decref(object);
}

/**
 * @brief Kiểm chứng thuộc quyền sở hữu <code>outputs</code> bằng dữ liệu thử.
 */
static void test_owned_outputs(void)
{
    /* Kiểm tra giải phóng dữ liệu lồng nhau và kết quả mới tạo được một phần. */
    QuestionPage page = {0};
    page.count = 1; page.items = calloc(1, sizeof *page.items); assert(page.items);
    ExamItem *group = page.items;
    group->instructions.json = copy_string("{\"blocks\":[]}");
    ExamQuestion *question = &group->question;
    question->prompt.json = copy_string("{\"blocks\":[]}");
    question->target_ref_id = copy_string("target-1");
    question->option_count = 2; question->options = calloc(2, sizeof *question->options); assert(question->options);
    question->options[0].content.json = copy_string("{\"blocks\":[]}");
    question->options[1].presentation = OPTION_NUMBER_ONLY;
    group->stimulus_count = 1; group->stimuli = calloc(1, sizeof *group->stimuli); assert(group->stimuli);
    group->stimuli[0].content.json = copy_string("{\"blocks\":[]}");
    group->asset_count = 1; group->assets = calloc(1, sizeof *group->assets); assert(group->assets);
    group->assets[0].id = copy_string("asset-1"); group->assets[0].media_type = copy_string("image/png");
    question_page_free(&page); question_page_free(&page); assert(!page.items && page.count == 0);
    question_page_free(NULL);

    ExamState exam = {0};
    exam.config.type_quota_count = 1; exam.config.type_quotas = calloc(1, sizeof(TypeQuota)); assert(exam.config.type_quotas);
    exam.sections = calloc(1, sizeof(Section)); assert(exam.sections);
    exam.result.room_code = copy_string("ABC123");
    exam_state_free(&exam); exam_state_free(&exam); assert(!exam.sections && !exam.result.room_code.data);
    ExamPlan plan = {0}; plan.snapshot_count = 1;
    plan.snapshots = calloc(1, sizeof *plan.snapshots); assert(plan.snapshots);
    plan.snapshots[0].snapshot_json = copy_string("private snapshot");
    exam_plan_free(&plan); exam_plan_free(&plan);
    HistoryPage history = {0}; history.count = 1;
    history.items = calloc(1, sizeof *history.items); assert(history.items);
    history.items[0].room_code = copy_string("ABC123");
    history_page_free(&history); history_page_free(&history);

    EventBatch events = {0}; events.count = 2;
    events.items = calloc(2, sizeof *events.items); assert(events.items);
    events.items[0].payload.type = EVENT_ATTEMPT_SUBMITTED;
    events.items[0].payload.data.attempt_submitted.room_code = copy_string("ABC123");
    events.items[1].payload.type = EVENT_ROOM_LIST_UPDATED;
    event_batch_free(&events); event_batch_free(&events);

    LoginResult login = {0};
    memset(login.session.resume_token, 'a', NQ_TOKEN_HEX_LENGTH);
    login.session.expires_at = 86400; login.user.username = copy_string("viet");
    login_result_free(&login); login_result_free(&login);
    for (size_t i = 0; i < sizeof login.session.resume_token; ++i) assert(login.session.resume_token[i] == 0);
    assert(login.session.expires_at == 0);
    UserAuthRecord private_user = {0}; private_user.password_hash = copy_string("encoded-test-hash");
    user_auth_record_free(&private_user); user_auth_record_free(&private_user);

    /* Request/response sở hữu mỗi bên một tham chiếu JSON; tham chiếu ngoài vẫn còn hợp lệ. */
    json_t *shared = json_object(); assert(shared);
    ProtocolRequest request = {.payload = json_incref(shared)};
    ProtocolResponse response = {.payload = json_incref(shared)};
    protocol_request_free(&request); protocol_response_free(&response);
    protocol_request_free(&request); protocol_response_free(&response);
    assert(json_object_set_new(shared, "still_alive", json_true()) == 0);
    json_decref(shared);
}

/**
 * @brief Kiểm chứng <code>quan</code> <code>outputs</code> bằng dữ liệu thử.
 */
static void test_quan_outputs(void)
{
    ServerConfig config = {0};
    config.host = copy_string("127.0.0.1");
    config.database_path = copy_string("test.sqlite");
    config.certificate_path = copy_string("server.crt");
    config.private_key_path = copy_string("server.key");
    config.log_path = copy_string("server.log");
    config.media_root = copy_string("/tmp/media");
    config_free(&config); config_free(&config); assert(!config.host.data);
    ExamRecord record = {0}; record.room_code = copy_string("ABC123");
    record.config.type_quotas = calloc(1, sizeof(TypeQuota)); assert(record.config.type_quotas);
    exam_record_free(&record); exam_record_free(&record);
    RoomDetails details = {0}; details.room.owner_name = copy_string("Quan");
    details.config.type_quotas = calloc(1, sizeof(TypeQuota)); assert(details.config.type_quotas);
    room_details_free(&details); room_details_free(&details);
    RoomPage rooms = {0}; rooms.count = 1; rooms.items = calloc(1, sizeof *rooms.items); assert(rooms.items);
    rooms.items[0].room_code = copy_string("ABC123"); rooms.items[0].owner_name = copy_string("Quan");
    room_page_free(&rooms); room_page_free(&rooms); assert(!rooms.items && !rooms.count);
    MemberPage members = {0}; members.count = 1; members.items = calloc(1, sizeof *members.items); assert(members.items);
    members.items[0].display_name = copy_string("Viet");
    member_page_free(&members); member_page_free(&members);
    RoomResultPage results = {0}; results.count = 1; results.items = calloc(1, sizeof *results.items); assert(results.items);
    results.items[0].result.room_code = copy_string("ABC123");
    results.items[0].display_name = copy_string("Viet");
    room_result_page_free(&results); room_result_page_free(&results);
    config_free(NULL); exam_record_free(NULL); room_details_free(NULL);
    room_page_free(NULL); member_page_free(NULL); room_result_page_free(NULL);
}

/**
 * @brief Tính hoặc chuyển số mục <code>rows</code> dùng trong interfaces_test.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @return Giá trị số đã tính cho số mục <code>rows</code>.
 */
static int64_t count_rows(sqlite3 *db, const char *query)
{
    sqlite3_stmt *statement = NULL;
    assert(sqlite3_prepare_v2(db, query, -1, &statement, NULL) == SQLITE_OK);
    assert(sqlite3_step(statement) == SQLITE_ROW);
    int64_t count = sqlite3_column_int64(statement, 0);
    assert(sqlite3_finalize(statement) == SQLITE_OK);
    return count;
}

/**
 * @brief Kiểm chứng <code>transactions</code> bằng dữ liệu thử.
 */
static void test_transactions(void)
{
    sqlite3 *db = NULL;
    assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "CREATE TABLE items(id INTEGER PRIMARY KEY)", NULL, NULL, NULL) == SQLITE_OK);
    assert(database_commit(db) == APP_INVALID_STATE);
    assert(database_rollback(db) == APP_OK);
    assert(database_begin_immediate(db) == APP_OK);
    assert(sqlite3_exec(db, "INSERT INTO items VALUES(1)", NULL, NULL, NULL) == SQLITE_OK);
    assert(database_begin_immediate(db) == APP_INVALID_STATE);
    assert(database_begin_read(db) == APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(db)); /* Từ chối BEGIN lồng không được kết thúc transaction. */
    assert(database_commit(db) == APP_OK);
    assert(database_begin_read(db) == APP_OK);
    assert(count_rows(db, "SELECT count(*) FROM items") == 1);
    assert(database_commit(db) == APP_OK);
    assert(database_begin_immediate(db) == APP_OK);
    assert(sqlite3_exec(db, "INSERT INTO items VALUES(2)", NULL, NULL, NULL) == SQLITE_OK);
    assert(database_rollback(db) == APP_OK);
    assert(database_rollback(db) == APP_OK);
    assert(count_rows(db, "SELECT count(*) FROM items") == 1);

    /*
     * COMMIT có thể thất bại; helper không được báo đã commit hoặc tự rollback
     * transaction vẫn thuộc bên gọi. Bên gọi phải chủ động rollback.
     */
    assert(sqlite3_exec(db, "PRAGMA foreign_keys=ON; CREATE TABLE children(parent_id INTEGER REFERENCES items(id) DEFERRABLE INITIALLY DEFERRED)", NULL, NULL, NULL) == SQLITE_OK);
    assert(database_begin_immediate(db) == APP_OK);
    assert(sqlite3_exec(db, "INSERT INTO children VALUES(99)", NULL, NULL, NULL) == SQLITE_OK);
    assert(database_commit(db) == APP_INTERNAL_ERROR);
    assert(!sqlite3_get_autocommit(db));
    assert(database_rollback(db) == APP_OK);
    assert(count_rows(db, "SELECT count(*) FROM children") == 0);
    assert(database_begin_immediate(db) == APP_OK);
    assert(sqlite3_exec(db, "INSERT OR ROLLBACK INTO items VALUES(1)", NULL, NULL, NULL) == SQLITE_CONSTRAINT);
    assert(sqlite3_get_autocommit(db));
    assert(database_rollback(db) == APP_OK); /* SQLite đã tự rollback. */
    assert(sqlite3_close(db) == SQLITE_OK);

    /* Kiểm tra tranh khóa thật giữa hai kết nối trên DB tạm riêng ở /tmp. */
    char filename[] = "/tmp/nihonquiz-t01-XXXXXX";
    int fd = mkstemp(filename); assert(fd >= 0); assert(close(fd) == 0);
    sqlite3 *first = NULL, *second = NULL;
    assert(sqlite3_open(filename, &first) == SQLITE_OK);
    assert(sqlite3_open(filename, &second) == SQLITE_OK);
    assert(database_begin_immediate(first) == APP_OK);
    assert(database_begin_immediate(second) == APP_SERVER_BUSY);
    assert(sqlite3_get_autocommit(second));
    assert(database_rollback(first) == APP_OK);
    assert(database_begin_immediate(second) == APP_OK);
    assert(database_commit(second) == APP_OK);
    assert(sqlite3_close(second) == SQLITE_OK); assert(sqlite3_close(first) == SQLITE_OK);
    assert(unlink(filename) == 0);
    assert(database_sqlite_error_code(SQLITE_BUSY_SNAPSHOT) == APP_SERVER_BUSY);
    assert(database_sqlite_error_code(SQLITE_LOCKED_SHAREDCACHE) == APP_SERVER_BUSY);
    assert(database_begin_read(NULL) == APP_INTERNAL_ERROR);
    assert(database_begin_immediate(NULL) == APP_INTERNAL_ERROR);
    assert(database_commit(NULL) == APP_INTERNAL_ERROR);
    assert(database_rollback(NULL) == APP_INTERNAL_ERROR);
}

/**
 * @brief Kiểm chứng ngân hàng câu hỏi <code>ownership</code> bằng dữ liệu thử.
 */
static void test_bank_ownership(void)
{
    assert(NQ_BANK_UPLOAD_DEFAULT_LIMITS.maximum_file_bytes == INT64_C(100) * 1024 * 1024);
    assert(NQ_BANK_UPLOAD_DEFAULT_LIMITS.idle_timeout_seconds == 120);
    assert(NQ_BANK_UPLOAD_DEFAULT_LIMITS.maximum_uploads == 2);
    BankEntryDetail group = {0};
    group.instructions.json = copy_string("{\"blocks\":[]}");
    group.transcript = copy_string("audio transcript");
    group.stimulus_count = 1; group.stimuli = calloc(1, sizeof *group.stimuli); assert(group.stimuli);
    group.stimuli[0].label = copy_string("A");
    group.stimuli[0].content.json = copy_string("{\"blocks\":[]}");
    group.question = calloc(1, sizeof *group.question); assert(group.question);
    group.question->prompt.json = copy_string("{\"blocks\":[]}");
    group.question->target_ref_id = copy_string("ref1");
    group.question->option_count = 2;
    group.question->options = calloc(2, sizeof(QuestionOption)); assert(group.question->options);
    group.question->options[0].content.json = copy_string("{\"blocks\":[]}");
    group.question->options[1].presentation = OPTION_NUMBER_ONLY;
    group.asset_count = 1; group.assets = calloc(1, sizeof *group.assets); assert(group.assets);
    group.assets[0].id = copy_string("image-v1"); group.assets[0].media_type = copy_string("image/png");
    bank_entry_detail_free(&group); bank_entry_detail_free(&group);
    assert(!group.question && !group.stimuli && !group.assets);
    BankValidation issues = {0}; issues.count = 1; issues.items = calloc(1, sizeof *issues.items); assert(issues.items);
    issues.items[0].field = copy_string("questions[0].options"); issues.items[0].message = copy_string("Invalid options");
    bank_validation_free(&issues); bank_validation_free(&issues); assert(!issues.items);
    BankAssetPage assets = {0}; assets.count = 1; assets.items = calloc(1, sizeof *assets.items); assert(assets.items);
    assets.items[0].id = copy_string("audio-v2"); assets.items[0].media_type = copy_string("audio/wav");
    bank_asset_page_free(&assets); bank_asset_page_free(&assets);
    BankUploadState upload = {.upload_id = copy_string("upload-test"), .next_offset = 12};
    bank_upload_state_free(&upload); bank_upload_state_free(&upload); assert(!upload.upload_id.data && !upload.next_offset);
    BankAssetChunk chunk = {.asset_id = copy_string("image-v1"), .data_base64 = copy_string("YQ==")};
    bank_asset_chunk_free(&chunk); bank_asset_chunk_free(&chunk);
    BankQuestionPage page = {.count = 1}; page.items = calloc(1, sizeof *page.items); assert(page.items);
    bank_question_page_free(&page); bank_question_page_free(&page);
    BankTypeCatalog catalog = {.count = 1}; catalog.items = calloc(1, sizeof *catalog.items); assert(catalog.items);
    bank_type_catalog_free(&catalog); bank_type_catalog_free(&catalog);
    Topic topic = {.id = 1, .name = copy_string("Grammar")}; topic_free(&topic); topic_free(&topic);
    bank_entry_detail_free(NULL); bank_question_free(NULL); bank_question_page_free(NULL);
    bank_asset_page_free(NULL); bank_validation_free(NULL); bank_asset_chunk_free(NULL);
    bank_upload_state_free(NULL); bank_type_catalog_free(NULL); topic_free(NULL); asset_metadata_free(NULL);
    asset_chunk_data_free(NULL);
}

/**
 * @brief Kiểm chứng <code>server</code> <code>foundation</code> bằng dữ liệu thử.
 */
static void test_server_foundation(void)
{
    char log_path[] = "/tmp/nihonquiz-log-XXXXXX";
    int fd = mkstemp(log_path);
    assert(fd >= 0 && close(fd) == 0);

    ServerConfig config = {0};
    AppError error = {0};
    char *defaults[] = { "server" };
    assert(config_load(1, defaults, &config, &error) == APP_OK);
    assert(strcmp(config.host.data, "127.0.0.1") == 0 && config.port == 8443);
    assert(config.max_clients == NQ_MAX_CLIENTS && config.log_path.data == NULL);
    config_free(&config);

    char *invalid_port[] = { "server", "--port", "65536" };
    char *missing_key[] = { "server", "--tls-cert", "cert.pem" };
    assert(config_load(3, invalid_port, &config, &error) == APP_INVALID_PAYLOAD);
    assert(config_load(3, missing_key, &config, &error) == APP_INVALID_PAYLOAD);
    assert(config.host.data == NULL);

    char *argv[] = { "server", "db.sqlite", "--log", log_path, "--port", "65535",
                     "--max-clients", "1", "--tls-cert", "cert.pem", "--tls-key", "key.pem" };
    assert(config_load(sizeof argv / sizeof argv[0], argv, &config, &error) == APP_OK);
    assert(strcmp(config.database_path.data, "db.sqlite") == 0);
    assert(config.port == 65535 && config.max_clients == 1);
    assert(strcmp(config.private_key_path.data, "key.pem") == 0);

    Logger *logger = NULL;
    assert(logger_open(&config, &logger, &error) == APP_OK);
    config_free(&config);
    LogContext context = {
        .timestamp = 123,
        .connection = { .id = 10, .generation = 2 },
        .request_id = { "request-1", sizeof "request-1" - 1 },
        .action = { "LOGIN", sizeof "LOGIN" - 1 },
        .user_id = { .has_value = true, .value = 7 },
        .exam_id = { .has_value = true, .value = 11 },
    };
    assert(logger_request_result(logger, &context, APP_INVALID_CREDENTIALS) == APP_OK);
    context.request_id = (StringView){ "invalid\nrequest", sizeof "invalid\nrequest" - 1 };
    const char text[] = "line one\nline two";
    assert(logger_write(logger, LOG_INFO, LOG_SESSION, &context,
                        (StringView){ text, sizeof text - 1 }) == APP_OK);
    logger_close(&logger);
    logger_close(&logger);

    FILE *log = fopen(log_path, "r");
    assert(log != NULL);
    char line[1024];
    assert(fgets(line, sizeof line, log) != NULL);
    json_t *record = json_loads(line, 0, NULL);
    assert(record != NULL);
    assert(json_integer_value(json_object_get(record, "timestamp")) == 123);
    assert(json_integer_value(json_object_get(record, "connection_id")) == 10);
    assert(json_integer_value(json_object_get(record, "user_id")) == 7);
    assert(json_integer_value(json_object_get(record, "exam_id")) == 11);
    assert(strcmp(json_string_value(json_object_get(record, "request_id")), "request-1") == 0);
    assert(strcmp(json_string_value(json_object_get(record, "action")), "LOGIN") == 0);
    assert(strcmp(json_string_value(json_object_get(record, "message")), "INVALID_CREDENTIALS") == 0);
    json_decref(record);

    assert(fgets(line, sizeof line, log) != NULL);
    record = json_loads(line, 0, NULL);
    assert(record != NULL && json_object_get(record, "request_id") == NULL);
    assert(strcmp(json_string_value(json_object_get(record, "message")), text) == 0);
    json_decref(record);
    assert(fgets(line, sizeof line, log) == NULL);
    assert(fclose(log) == 0 && unlink(log_path) == 0);

    assert(clock_unix_seconds() > 0);
    int64_t monotonic = clock_monotonic_ms();
    assert(monotonic >= 0 && clock_monotonic_ms() >= monotonic);
}

static BankUploadRegistry *application_uploads;
static bool fail_upload_registry;
static int upload_registry_creates, upload_registry_destroys, upload_registry_expires;

AppErrorCode __real_bank_upload_registry_create(const BankUploadLimits *, BankUploadRegistry **, AppError *);
void __real_bank_upload_registry_destroy(BankUploadRegistry **);
void __real_bank_upload_expire(BankUploadRegistry *, int64_t);

/**
 * @brief Thay <code>bank_upload_registry_create()</code> trong bài test để điều khiển hoặc
 *   quan sát lời gọi thật.
 * @param[in] limits Giá trị <code>limits</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode __wrap_bank_upload_registry_create(const BankUploadLimits *limits, BankUploadRegistry **out, AppError *error)
{
    ++upload_registry_creates;
    assert(limits == &NQ_BANK_UPLOAD_DEFAULT_LIMITS);
    if (fail_upload_registry) {
        app_error_set(error, APP_INTERNAL_ERROR);
        return APP_INTERNAL_ERROR;
    }
    AppErrorCode code = __real_bank_upload_registry_create(limits, out, error);
    if (code == APP_OK) application_uploads = *out;
    return code;
}

/**
 * @brief Thay <code>bank_upload_registry_destroy()</code> trong bài test để điều khiển hoặc
 *   quan sát lời gọi thật.
 * @param[out] value Ô nhận <code>value</code> do hàm tính từ dữ liệu đầu vào.
 */
void __wrap_bank_upload_registry_destroy(BankUploadRegistry **value)
{
    if (value && *value) {
        assert(*value == application_uploads);
        ++upload_registry_destroys;
        application_uploads = NULL;
    }
    __real_bank_upload_registry_destroy(value);
}

/**
 * @brief Thay <code>bank_upload_expire()</code> trong bài test để điều khiển hoặc quan sát
 *   lời gọi thật.
 * @param[in,out] registry Giá trị bảng đăng ký của bên gọi, được cập nhật trong lượt này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 */
void __wrap_bank_upload_expire(BankUploadRegistry *registry, int64_t now)
{
    assert(registry == application_uploads);
    assert(now >= clock_unix_seconds() - 1 && now <= clock_unix_seconds());
    ++upload_registry_expires;
    __real_bank_upload_expire(registry, now);
}

/**
 * @brief Kiểm chứng lượt tải tệp lên <code>timer</code> bằng dữ liệu thử.
 */
static void test_upload_timer(void)
{
    int descriptors[2];
    assert(pipe(descriptors) == 0);
    ServiceContext services = {.bank_uploads = application_uploads};
    /* An idle descriptor lets the real network tick run without accepting a connection. */
    NetServer server = {.listener = descriptors[0], .services = &services};
    assert(net_server_run_once(&server, 0, NULL) == APP_OK);
    assert(upload_registry_expires == 1);
    server.next_tick_ms = clock_monotonic_ms() + 10000;
    assert(net_server_run_once(&server, 0, NULL) == APP_OK);
    assert(upload_registry_expires == 1);
    assert(close(descriptors[0]) == 0 && close(descriptors[1]) == 0);
}

/**
 * @brief Kiểm chứng <code>application</code> <code>lifecycle</code> bằng dữ liệu thử.
 */
static void test_application_lifecycle(void)
{
    char db_path[] = "/tmp/nihonquiz-app-db-XXXXXX";
    char log_path[] = "/tmp/nihonquiz-app-log-XXXXXX";
    int db_fd = mkstemp(db_path);
    int log_fd = mkstemp(log_path);
    assert(db_fd >= 0 && log_fd >= 0);
    assert(close(db_fd) == 0 && close(log_fd) == 0);

    sqlite3 *db = NULL;
    assert(sqlite3_open(db_path, &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "PRAGMA user_version = 7", NULL, NULL, NULL) == SQLITE_OK);
    assert(database_open(db_path) == NULL);
    assert(sqlite3_exec(db, "PRAGMA user_version = 8", NULL, NULL, NULL) == SQLITE_OK);
    assert(database_open(db_path) == NULL);
    assert(sqlite3_exec(db, "PRAGMA user_version = 9", NULL, NULL, NULL) == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);

    char *args[] = { "server", "--db", db_path, "--log", log_path };
    AppError error = {0};
    Application *app = NULL;
    ServerConfig config = {0};
    assert(config_load(5, args, &config, &error) == APP_OK);
    assert(app_init(&config, &app, &error) == APP_OK);
    assert(application_uploads && upload_registry_creates == 1);
    test_upload_timer();
    config_free(&config);
    assert(app_run(app, &error) == APP_OK);
    assert(app_run(app, &error) == APP_INVALID_STATE);
    app_shutdown(&app);
    app_shutdown(&app);
    assert(app == NULL && !application_uploads && upload_registry_destroys == 1);

    assert(config_load(5, args, &config, &error) == APP_OK);
    fail_upload_registry = true;
    assert(app_init(&config, &app, &error) == APP_INTERNAL_ERROR && app == NULL);
    assert(error.code == APP_INTERNAL_ERROR && upload_registry_creates == 2);
    fail_upload_registry = false;
    config_free(&config);
    assert(upload_registry_destroys == 1);

    /* A later TLS startup failure must release the already-created registry. */
    char *tls_args[] = { "server", "--db", db_path, "--log", log_path,
                         "--tls-cert", "/nonexistent/nihonquiz-cert.pem",
                         "--tls-key", "/nonexistent/nihonquiz-key.pem" };
    assert(config_load(9, tls_args, &config, &error) == APP_OK);
    assert(app_init(&config, &app, &error) == APP_INTERNAL_ERROR && app == NULL);
    assert(!application_uploads && upload_registry_creates == 3 && upload_registry_destroys == 2);
    config_free(&config);

    assert(unlink(db_path) == 0);
    assert(config_load(5, args, &config, &error) == APP_OK);
    assert(app_init(&config, &app, &error) == APP_INTERNAL_ERROR && app == NULL);
    config_free(&config);
    assert(unlink(log_path) == 0);
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    test_wire_names(); test_validation(); test_owned_outputs();
    test_quan_outputs(); test_transactions();
    test_bank_ownership(); test_server_foundation(); test_application_lifecycle();
    puts("C interfaces and server foundation: OK");
    return 0;
}
