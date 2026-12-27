#define _POSIX_C_SOURCE 200809L
#include "question_bank.h"
#include "database.h"
#include "service_context.h"
#include <assert.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define OK(call) assert((call) == APP_OK)
#define EXPECT(call, code) assert((call) == (code))
#define VIEW(text) ((StringView){(text), sizeof(text) - 1})
static const int64_t now = 1000;
static ServiceContext services;
static RequestContext admin, user, anonymous;

/**
 * @brief Tính hoặc chuyển SQLite cơ sở dữ liệu dùng trong bank_catalog_test.
 * @param[in,out] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác
 *   này.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 */
static void sql_db(sqlite3 *db, const char *text)
{
    char *message = NULL;
    int rc = sqlite3_exec(db, text, NULL, NULL, &message);
    if (rc != SQLITE_OK) fprintf(stderr, "Fixture SQL: %s\n", message);
    sqlite3_free(message);
    assert(rc == SQLITE_OK);
}

/**
 * @brief Tính hoặc chuyển SQLite dùng trong bank_catalog_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 */
static void sql(const char *text) { sql_db(services.db, text); }

/**
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong bank_catalog_test.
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
 * @brief Gắn người dùng.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in,out] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền
 *   khi cần.
 */
static void bind_user(int64_t id, RequestContext *context)
{
    SessionRecord record = {0}; SessionCredentials credentials = {0}; SessionBindingChange change = {0};
    OK(database_begin_immediate(services.db));
    OK(repo_create_session_tx(services.db, id, now, &record, &credentials, NULL));
    OK(database_commit(services.db));
    OK(session_bind_connection(services.sessions, &record, context->connection, &change, NULL));
    session_credentials_clear(&credentials);
    context->has_session = true;
}

/**
 * @brief Chuẩn bị <code>setup</code> cho các ca kiểm thử gọi hàm này.
 */
static void setup(void)
{
    services = (ServiceContext){0};
    assert(sqlite3_open(":memory:", &services.db) == SQLITE_OK);
    FILE *file = fopen("../build/test-schema.sql", "rb");
    assert(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file); assert(length > 0); rewind(file);
    char *schema = calloc((size_t)length + 1, 1);
    assert(schema && fread(schema, 1, (size_t)length, file) == (size_t)length);
    fclose(file); sql(schema); free(schema);
    sql("PRAGMA foreign_keys=ON; INSERT INTO users(id,username,display_name,password_hash,role) VALUES"
        "(1,'bank_admin','Admin','test-only-hash','admin'),(2,'bank_user','User','test-only-hash','user');");
    admin = (RequestContext){.hello_complete = true, .connection = {1, 1}};
    user = (RequestContext){.hello_complete = true, .connection = {2, 1}};
    anonymous = (RequestContext){.hello_complete = true, .connection = {3, 1}};
    OK(session_registry_create(&services.sessions, NULL));
    bind_user(1, &admin); bind_user(2, &user);
}

/**
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong bank_catalog_test.
 */
static void teardown(void)
{
    assert(sqlite3_get_autocommit(services.db));
    session_registry_destroy(&services.sessions);
    assert(sqlite3_close(services.db) == SQLITE_OK);
}

/**
 * @brief Tính hoặc chuyển yêu cầu dùng trong bank_catalog_test.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @return Giá trị kiểu <code>ProtocolRequest</code> tương ứng với kết quả xử lý.
 */
static ProtocolRequest request(ProtocolAction action, const char *payload)
{
    json_error_t error;
    json_t *body = json_loads(payload, 0, &error); assert(body);
    json_t *root = json_pack("{s:i,s:s,s:s,s:s,s:o}", "version", 1, "type", "request",
        "request_id", "bank_catalog_1", "action", protocol_action_string(action), "payload", body);
    char *bytes = json_dumps(root, JSON_COMPACT); assert(bytes); json_decref(root);
    ProtocolRequest result = {0}; bool close = true;
    OK(protocol_parse_request((const unsigned char *)bytes, strlen(bytes), &result, &close, NULL));
    assert(!close); free(bytes);
    return result;
}

/**
 * @brief Tính hoặc chuyển <code>encoded</code> dùng trong bank_catalog_test.
 * @param[in] response Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp.
 */
static void encoded(const ProtocolResponse *response)
{
    OwnedBytes bytes = {0};
    OK(protocol_response_encode(response, &bytes, NULL));
    assert(bytes.length <= NQ_MAX_FRAME_BYTES);
    json_error_t error;
    json_t *root = json_loadb((const char *)bytes.data, bytes.length, 0, &error);
    assert(root && json_is_true(json_object_get(root, "ok")));
    assert(json_integer_value(json_object_get(root, "server_time")) == now);
    json_decref(root); owned_bytes_free(&bytes);
}

/**
 * @brief Kiểm chứng <code>repository</code> bằng dữ liệu thử.
 */
static void test_repository(void)
{
    Topic topic = {0}; TopicPage page = {0}; BankTypeCatalog catalog = {0}; Pagination filter = {20, 0};
    EXPECT(repo_bank_create_topic_tx(services.db, VIEW("x"), &topic, NULL), APP_INVALID_STATE);
    EXPECT(repo_bank_list_topics_tx(services.db, &filter, &page, NULL), APP_INVALID_STATE);
    EXPECT(repo_bank_get_type_catalog_tx(services.db, &catalog, NULL), APP_INVALID_STATE);
    OK(database_begin_immediate(services.db));
    char input[] = "  original  ";
    OK(repo_bank_create_topic_tx(services.db, (StringView){input, strlen(input)}, &topic, NULL));
    memset(input, 'x', sizeof input - 1);
    assert(!strcmp(topic.name.data, "original") && topic.name.length == 8);
    const int64_t id = topic.id; topic_free(&topic);
    OK(repo_bank_update_topic_tx(services.db, id, VIEW("changed"), &topic, NULL));
    OK(repo_bank_list_topics_tx(services.db, &filter, &page, NULL));
    assert(page.count == 1 && page.items[0].id == id && !page.has_more);
    OK(database_rollback(services.db));
    assert(!strcmp(topic.name.data, "changed") && scalar("SELECT count(*) FROM topics") == 0);
    topic_free(&topic); topic_free(&topic); topic_page_free(&page);
}

/**
 * @brief Kiểm chứng <code>pagination</code> bằng dữ liệu thử.
 */
static void test_pagination(void)
{
    sql("INSERT INTO topics(id,name) VALUES(1,'one'),(5,'five'),(9,'nine');");
    TopicPage result = {0}; Pagination filter = {2, 0};
    OK(service_bank_list_topics(&services, &admin, &filter, now, &result, NULL));
    assert(result.count == 2 && result.has_more && result.items[0].id == 9 && result.items[1].id == 5);
    assert(result.page.limit == 2 && result.page.offset == 0); topic_page_free(&result);
    filter.offset = 2;
    OK(service_bank_list_topics(&services, &admin, &filter, now, &result, NULL));
    assert(result.count == 1 && result.items[0].id == 1 && !result.has_more); topic_page_free(&result);
    filter.offset = NQ_MAX_SAFE_INTEGER;
    OK(service_bank_list_topics(&services, &admin, &filter, now, &result, NULL));
    assert(result.count == 0 && !result.has_more); topic_page_free(&result);
    const Pagination invalid[] = {{0,0}, {101,0}, {20,-1}, {20,NQ_MAX_SAFE_INTEGER + 1}};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        EXPECT(service_bank_list_topics(&services, &admin, &invalid[i], now, &result, NULL), APP_INVALID_PAYLOAD);
        assert(!result.items && !result.count && sqlite3_get_autocommit(services.db));
    }
}

/**
 * @brief Kiểm chứng danh mục bằng dữ liệu thử.
 */
static void test_catalog(void)
{
    assert(scalar("SELECT count(*) FROM questions") == 0);
    BankTypeCatalog catalog = {0};
    OK(service_bank_get_type_catalog(&services, &admin, now, &catalog, NULL));
    assert(catalog.count == 21);
    size_t level_count = 0;
    for (size_t i = 0; i < catalog.count; ++i) {
        const BankType *type = &catalog.items[i];
        assert(type->code != QUESTION_TYPE_NONE && type->position > 0);
        if (i) assert(type->position > catalog.items[i - 1].position);
        sqlite3_stmt *stmt = NULL;
        assert(sqlite3_prepare_v2(services.db, "SELECT position,option_count FROM jlpt_question_types WHERE code=?1", -1, &stmt, NULL) == SQLITE_OK);
        assert(sqlite3_bind_text(stmt, 1, question_type_string(type->code), -1, SQLITE_STATIC) == SQLITE_OK);
        assert(sqlite3_step(stmt) == SQLITE_ROW);
        assert(type->position == sqlite3_column_int64(stmt, 0) && type->option_count == sqlite3_column_int64(stmt, 1));
        sqlite3_finalize(stmt);
        for (size_t j = 0; j < type->level_count; ++j) {
            assert(type->levels[j] >= LEVEL_N1 && type->levels[j] <= LEVEL_N5);
            if (j) assert(type->levels[j] > type->levels[j - 1]);
            ++level_count;
        }
    }
    assert((int64_t)level_count == scalar("SELECT count(*) FROM jlpt_level_question_types"));
    bank_type_catalog_free(&catalog); bank_type_catalog_free(&catalog);
}

/**
 * @brief Kiểm chứng <code>permissions</code> bằng dữ liệu thử.
 */
static void test_permissions(void)
{
    BankTypeCatalog catalog = {0};
    EXPECT(service_bank_get_type_catalog(&services, &anonymous, now, &catalog, NULL), APP_AUTH_REQUIRED);
    EXPECT(service_bank_get_type_catalog(&services, &user, now, &catalog, NULL), APP_FORBIDDEN);
    RequestContext spoof = user; spoof.user_id = 1;
    EXPECT(service_bank_get_type_catalog(&services, &spoof, now, &catalog, NULL), APP_FORBIDDEN);
    spoof = anonymous; spoof.has_session = true;
    EXPECT(service_bank_get_type_catalog(&services, &spoof, now, &catalog, NULL), APP_INVALID_SESSION);
    spoof = admin; spoof.hello_complete = false;
    EXPECT(service_bank_get_type_catalog(&services, &spoof, now, &catalog, NULL), APP_HANDSHAKE_REQUIRED);
    spoof = admin; ++spoof.connection.generation;
    EXPECT(service_bank_get_type_catalog(&services, &spoof, now, &catalog, NULL), APP_INVALID_SESSION);
    EXPECT(service_bank_get_type_catalog(&services, &admin, now + 86400, &catalog, NULL), APP_INVALID_SESSION);
    sql("UPDATE users SET role='user' WHERE id=1;");
    EXPECT(service_bank_get_type_catalog(&services, &admin, now, &catalog, NULL), APP_FORBIDDEN);
    sql("UPDATE users SET role='admin' WHERE id=1; UPDATE user_sessions SET revoked_at=1001 WHERE user_id=1;");
    EXPECT(service_bank_get_type_catalog(&services, &admin, now + 2, &catalog, NULL), APP_INVALID_SESSION);
    assert(!catalog.items && scalar("SELECT count(*) FROM topics") == 0);
}

/**
 * @brief Kiểm chứng <code>handlers</code> bằng dữ liệu thử.
 */
static void test_handlers(void)
{
    EventBatch events = {0}; ProtocolResponse response = {0};
    sql("INSERT INTO topics(name) VALUES('Từ vựng');");
    ProtocolRequest req;
    req = request(ACTION_BANK_LIST_TOPICS, "{\"extra\":true}");
    OK(handle_bank_list_topics(&services, &admin, &req, now, &response, &events, NULL));
    assert(json_integer_value(json_object_get(response.payload, "limit")) == 20);
    assert(json_integer_value(json_object_get(response.payload, "offset")) == 0);
    assert(json_is_false(json_object_get(response.payload, "has_more")));
    encoded(&response); protocol_request_free(&req); protocol_response_free(&response);
    req = request(ACTION_BANK_GET_TYPE_CATALOG, "{}");
    OK(handle_bank_get_type_catalog(&services, &admin, &req, now, &response, &events, NULL));
    assert(json_array_size(json_object_get(response.payload, "items")) == 21);
    /* Catalog kho không xuất đơn vị chọn của bộ ghép đề. */
    size_t index; json_t *item;
    json_array_foreach(json_object_get(response.payload, "items"), index, item) {
        assert(json_object_get(item, "selection_unit") == NULL);
        assert(json_object_size(item) == 5);
    }
    encoded(&response); protocol_request_free(&req); protocol_response_free(&response);
    assert(!events.count && !events.items);
}

/**
 * @brief Kiểm chứng <code>bad</code> <code>handlers</code> bằng dữ liệu thử.
 */
static void test_bad_handlers(void)
{
    EventBatch events = {0}; ProtocolResponse response = {0};
    ProtocolRequest req = request(ACTION_BANK_LIST_TOPICS, "{}");
    json_object_set_new(req.payload, "limit", json_null());
    EXPECT(handle_bank_list_topics(&services, &admin, &req, now, &response, &events, NULL), APP_INVALID_PAYLOAD);
    protocol_request_free(&req);
    req = request(ACTION_BANK_LIST_TOPICS, "{}");
    req.request_id[0] = 0;
    EXPECT(handle_bank_list_topics(&services, &admin, &req, now, &response, &events, NULL), APP_INVALID_PAYLOAD);
    protocol_request_free(&req);
    assert(!response.payload && !events.count && scalar("SELECT count(*) FROM topics") == 0);
}

/**
 * @brief Kiểm chứng <code>created</code> chủ đề <code>readable</code> <code>at</code> khung
 *   bản tin <code>boundary</code> bằng dữ liệu thử.
 */
static void test_created_topic_readable_at_frame_boundary(void)
{
    /* Ca PR #18: CREATE chấp nhận ở sát trần nhưng ước lượng envelope LIST từ chối. */
    const unsigned char values[] = {'x', '"'};
    for (size_t i = 0; i < sizeof values / sizeof *values; ++i) {
        const size_t length = (NQ_MAX_FRAME_BYTES - 267u) / (values[i] == '"' ? 2u : 1u);
        char *name = malloc(length + 1); assert(name);
        memset(name, values[i], length); name[length] = 0;
        Topic created_topic = {0};
        OK(database_begin_immediate(services.db));
        OK(repo_bank_create_topic_tx(services.db, (StringView){name,length}, &created_topic, NULL));
        OK(database_commit(services.db));
        const int64_t id = created_topic.id;
        topic_free(&created_topic);
        ProtocolResponse response = {0}; EventBatch events = {0};
        ProtocolRequest list = request(ACTION_BANK_LIST_TOPICS, "{\"limit\":1}");
        OK(handle_bank_list_topics(&services, &admin, &list, now, &response, &events, NULL));
        const json_t *items = json_object_get(response.payload, "items");
        const json_t *topic = json_array_get(items, 0), *returned = json_object_get(topic, "name");
        assert(json_array_size(items) == 1 && json_integer_value(json_object_get(topic, "id")) == id);
        assert(json_string_length(returned) == length && !memcmp(json_string_value(returned), name, length));
        assert(json_integer_value(json_object_get(response.payload, "limit")) == 1);
        assert(json_is_true(json_object_get(response.payload, "has_more")) == (i > 0));
        encoded(&response); protocol_response_free(&response);
        /* Metadata dài hơn vẫn được đo đúng theo request thực tế của lần đọc đó. */
        memset(list.request_id, 'a', NQ_MAX_REQUEST_ID_BYTES); list.request_id[NQ_MAX_REQUEST_ID_BYTES] = 0;
        OK(handle_bank_list_topics(&services, &admin, &list, now, &response, &events, NULL));
        encoded(&response);
        protocol_request_free(&list); protocol_response_free(&response); free(name);
        assert(!events.count && sqlite3_get_autocommit(services.db));
    }
    assert(scalar("SELECT count(*) FROM topics") == 2);
}

/**
 * @brief Kiểm chứng <code>actual</code> trang dữ liệu <code>envelope</code>
 *   <code>overflow</code> bằng dữ liệu thử.
 */
static void test_actual_page_envelope_overflow(void)
{
    /* DB v6 có thể chứa tên được import trực tiếp: payload vừa nhưng cộng envelope sẽ vượt. */
    const size_t length = NQ_MAX_FRAME_BYTES - 100u;
    char *name = malloc(length); assert(name); memset(name, 'x', length);
    Topic topic = {0};
    OK(database_begin_immediate(services.db));
    OK(repo_bank_create_topic_tx(services.db, (StringView){name,length}, &topic, NULL));
    OK(database_commit(services.db)); topic_free(&topic); free(name);
    ProtocolRequest req = request(ACTION_BANK_LIST_TOPICS, "{\"limit\":1}");
    ProtocolResponse response = {0}; EventBatch events = {0}; AppError error = {0};
    EXPECT(handle_bank_list_topics(&services, &admin, &req, now, &response, &events, &error), APP_PAYLOAD_TOO_LARGE);
    assert(error.code == APP_PAYLOAD_TOO_LARGE && !response.payload && !response.ok);
    assert(!events.count && !events.items && sqlite3_get_autocommit(services.db));
    assert(scalar("SELECT count(*) FROM topics") == 1);
    protocol_request_free(&req); protocol_response_free(&response);
}

/**
 * @brief Kiểm chứng <code>busy</code> bằng dữ liệu thử.
 */
static void test_busy(void)
{
    char path[] = "/tmp/nihonquiz-bank-XXXXXX";
    int descriptor = mkstemp(path); assert(descriptor >= 0); close(descriptor);
    sqlite3 *file = NULL, *blocker = NULL;
    assert(sqlite3_open(path, &file) == SQLITE_OK);
    sqlite3_backup *backup = sqlite3_backup_init(file, "main", services.db, "main"); assert(backup);
    assert(sqlite3_backup_step(backup, -1) == SQLITE_DONE); assert(sqlite3_backup_finish(backup) == SQLITE_OK);
    assert(sqlite3_open(path, &blocker) == SQLITE_OK);
    ServiceContext target = services; target.db = file;
    TopicPage page = {0}; Pagination filter = {20,0};
    sql_db(blocker, "BEGIN EXCLUSIVE;");
    EXPECT(service_bank_list_topics(&target, &admin, &filter, now, &page, NULL), APP_SERVER_BUSY);
    assert(sqlite3_get_autocommit(file) && !page.items);
    sql_db(blocker, "ROLLBACK;");
    sql_db(file, "BEGIN; SELECT count(*) FROM topics; ROLLBACK;");
    assert(sqlite3_close(blocker) == SQLITE_OK && sqlite3_close(file) == SQLITE_OK); assert(unlink(path) == 0);
}

/**
 * @brief Kiểm chứng cơ sở dữ liệu <code>errors</code> bằng dữ liệu thử.
 */
static void test_db_errors(void)
{
    sql("DROP TABLE topics;");
    TopicPage page = {0}; Pagination filter = {20,0}; AppError error = {0};
    EXPECT(service_bank_list_topics(&services, &admin, &filter, now, &page, &error), APP_INTERNAL_ERROR);
    assert(error.code == APP_INTERNAL_ERROR && error.message && !strstr(error.message, "topics"));
    assert(!page.items && sqlite3_get_autocommit(services.db));
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    assert(sodium_init() >= 0);
    void (*const tests[])(void) = {test_repository, test_pagination,
        test_catalog, test_permissions, test_handlers, test_bad_handlers,
        test_created_topic_readable_at_frame_boundary, test_actual_page_envelope_overflow, test_busy, test_db_errors};
    for (size_t i = 0; i < sizeof tests / sizeof *tests; ++i) { setup(); tests[i](); teardown(); }
    puts("T09.2.2: read-only catalog, admin sessions, pagination, imported Unicode, actual frame boundaries and busy DB OK");
    return 0;
}
