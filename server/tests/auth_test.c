#define _POSIX_C_SOURCE 200809L
#include "auth.h"
#include "clock.h"
#include "database.h"
#include "password.h"
#include "permissions.h"
#include "protocol.h"
#include "service_context.h"
#include "users.h"
#include <assert.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define VIEW(s) ((StringView){(s), sizeof(s) - 1})
#define OK(call) assert((call) == APP_OK)
#define EXPECT(call, value) assert((call) == (value))

static ServiceContext services;
static RequestContext first = {.hello_complete = true, .connection = {1, 1}};
static RequestContext second = {.hello_complete = true, .connection = {2, 1}};
static RequestContext third = {.hello_complete = true, .connection = {3, 1}};
static AppError error;
static int64_t now = 1000;
static int tests;

/**
 * @brief Tính hoặc chuyển SQLite dùng trong auth_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 */
static void sql(const char *text)
{
    char *message = NULL;
    int rc = sqlite3_exec(services.db, text, NULL, NULL, &message);
    if (rc != SQLITE_OK) fprintf(stderr, "Fixture SQL: %s\n", message);
    sqlite3_free(message); assert(rc == SQLITE_OK);
}

/**
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong auth_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @return Giá trị số đã tính cho <code>scalar</code>.
 */
static int64_t scalar(const char *text)
{
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(services.db, text, -1, &stmt, NULL) == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_ROW);
    int64_t result = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt); return result;
}

/**
 * @brief Nạp SQLite <code>file</code>.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 */
static void load_sql_file(const char *path)
{
    FILE *file = fopen(path, "rb"); assert(file);
    assert(fseek(file, 0, SEEK_END) == 0); long length = ftell(file); assert(length > 0); rewind(file);
    char *text = calloc((size_t)length + 1, 1); assert(text);
    assert(fread(text, 1, (size_t)length, file) == (size_t)length); fclose(file); sql(text); free(text);
}

/**
 * @brief Tính hoặc chuyển <code>init</code> dùng trong auth_test.
 */
static void init(void)
{
    assert(sqlite3_open(":memory:", &services.db) == SQLITE_OK);
    load_sql_file("../build/test-schema.sql");
    OK(session_registry_create(&services.sessions, &error));
}

/**
 * @brief Kiểm chứng mật khẩu bằng dữ liệu thử.
 */
static void test_password(void)
{
    OwnedString a = {0}, b = {0}; bool matches = true;
    OK(password_hash(VIEW(" pass word "), &a, &error));
    OK(password_hash(VIEW(" pass word "), &b, &error));
    assert(strncmp(a.data, "$argon2id$", 10) == 0); assert(strcmp(a.data, b.data) != 0);
    OK(password_verify(VIEW(" pass word "), (StringView){a.data, a.length}, &matches, &error)); assert(matches);
    OK(password_verify(VIEW("pass word"), (StringView){a.data, a.length}, &matches, &error)); assert(!matches);
    EXPECT(password_verify(VIEW("password"), VIEW("corrupt-hash"), &matches, &error), APP_INTERNAL_ERROR);
    EXPECT(password_hash(VIEW("short"), &b, &error), APP_INVALID_PAYLOAD);
    EXPECT(password_hash(VIEW("long\0password"), &b, &error), APP_INVALID_PAYLOAD);
    EXPECT(password_hash(VIEW("bad-utf8\xff"), &b, &error), APP_INVALID_PAYLOAD);
    char maximum[129]; memset(maximum, 'x', sizeof maximum);
    password_hash_clear(&b);
    EXPECT(password_hash((StringView){maximum, 129}, &b, &error), APP_INVALID_PAYLOAD);
    OK(password_hash((StringView){maximum, 128}, &b, &error));
    password_hash_clear(&a); password_hash_clear(&a); password_hash_clear(&b); ++tests;
}

/**
 * @brief Kiểm chứng <code>register</code> bằng dữ liệu thử.
 */
static void test_register(void)
{
    RegisterInput input = {VIEW("ViEt_01"), VIEW(" \t\xe3\x80\x80Việt\xc2\xa0 "), VIEW("Password123!")};
    User user = {0};
    OK(service_register(&services, &first, &input, &user, &error));
    assert(user.id == 1 && user.role == ROLE_USER); assert(strcmp(user.username.data, "viet_01") == 0);
    assert(strcmp(user.display_name.data, "Việt") == 0); user_free(&user);
    assert(scalar("SELECT count(*) FROM user_sessions") == 0);
    EXPECT(service_register(&services, &first, &input, &user, &error), APP_USERNAME_TAKEN);
    input.username = VIEW("bad name"); EXPECT(service_register(&services, &first, &input, &user, &error), APP_INVALID_PAYLOAD);
    input.username = VIEW("ab"); EXPECT(service_register(&services, &first, &input, &user, &error), APP_INVALID_PAYLOAD);
    input.username = VIEW("second"); input.display_name = VIEW("\xe3\x80\x80 \t");
    EXPECT(service_register(&services, &first, &input, &user, &error), APP_INVALID_PAYLOAD);
    char long_name[201]; memset(long_name, 'a', sizeof long_name);
    input.display_name = (StringView){long_name, sizeof long_name};
    EXPECT(service_register(&services, &first, &input, &user, &error), APP_INVALID_PAYLOAD);
    input.display_name = VIEW("Another");
    RequestContext no_hello = first; no_hello.hello_complete = false;
    EXPECT(service_register(&services, &no_hello, &input, &user, &error), APP_HANDSHAKE_REQUIRED);
    assert(scalar("SELECT count(*) FROM users") == 1); ++tests;
}

/**
 * @brief Tính hoặc chuyển <code>login</code> dùng trong auth_test.
 * @param[in,out] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền
 *   khi cần.
 * @return Giá trị kiểu <code>LoginResult</code> tương ứng với kết quả xử lý.
 */
static LoginResult login(RequestContext *context)
{
    LoginInput input = {VIEW("VIET_01"), VIEW("Password123!")};
    LoginResult result = {0}; EventBatch events = {0};
    OK(service_login(&services, context, &input, now, &result, &events, &error));
    assert(!events.count); event_batch_free(&events);
    return result;
}

/**
 * @brief Kiểm chứng <code>login</code> token bằng dữ liệu thử.
 */
static void test_login_token(void)
{
    LoginInput wrong = {VIEW("viet_01"), VIEW("Wrong-password")};
    LoginResult result = {0}; EventBatch events = {0};
    EXPECT(service_login(&services, &first, &wrong, now, &result, &events, &error), APP_INVALID_CREDENTIALS);
    wrong.username = VIEW("unknown");
    EXPECT(service_login(&services, &first, &wrong, now, &result, &events, &error), APP_INVALID_CREDENTIALS);
    assert(scalar("SELECT count(*) FROM user_sessions") == 0);
    result = login(&first);
    assert(strlen(result.session.resume_token) == 64); assert(result.session.expires_at == now + 86400);
    for (size_t i = 0; i < 64; ++i) assert((result.session.resume_token[i] >= '0' && result.session.resume_token[i] <= '9')
        || (result.session.resume_token[i] >= 'a' && result.session.resume_token[i] <= 'f'));
    unsigned char digest[32]; crypto_hash_sha256(digest, (const unsigned char *)result.session.resume_token, 64);
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(services.db, "SELECT token_hash,typeof(token_hash),length(token_hash) FROM user_sessions", -1, &stmt, NULL) == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_ROW); assert(!memcmp(digest, sqlite3_column_blob(stmt, 0), sizeof digest));
    assert(!strcmp((const char *)sqlite3_column_text(stmt, 1), "blob") && sqlite3_column_int(stmt, 2) == 32);
    sqlite3_finalize(stmt);
    /* Không tin user/session ID trong RequestContext; registry là nguồn danh tính. */
    RequestContext forged = first; forged.user_id = 999; forged.session_id = 999;
    User profile = {0}; OK(service_get_profile(&services, &forged, now, &profile, &error));
    assert(profile.id == result.user.id); user_free(&profile);
    LoginResult duplicate = {0};
    LoginInput valid = {VIEW("viet_01"), VIEW("Password123!")};
    EXPECT(service_login(&services, &first, &valid, now, &duplicate, &events, &error), APP_ALREADY_AUTHENTICATED);
    EXPECT(service_resume_session(&services, &first, (StringView){result.session.resume_token, 64}, now, &(ResumeResult){0}, &events, &error), APP_ALREADY_AUTHENTICATED);
    RegisterInput reg = {VIEW("admin"), VIEW("Admin"), VIEW("Password123!")};
    /* REGISTER không nhận now: dùng một phiên theo đồng hồ thật cho ca còn hiệu lực. */
    RequestContext live = {.hello_complete = true, .connection = {10, 1}};
    LoginResult live_result = {0};
    OK(service_login(&services, &live, &valid, clock_unix_seconds(), &live_result, &events, &error));
    EXPECT(service_register(&services, &live, &reg, &profile, &error), APP_ALREADY_AUTHENTICATED);
    OK(service_logout(&services, &live, clock_unix_seconds(), &error)); login_result_free(&live_result);
    login_result_free(&result); ++tests;
}

/**
 * @brief Kiểm chứng <code>resume</code> <code>and</code> <code>logout</code> bằng dữ liệu
 *   thử.
 */
static void test_resume_and_logout(void)
{
    session_detach_connection(services.sessions, first.connection);
    LoginResult initial = login(&first), independent = login(&third);
    assert(strcmp(initial.session.resume_token, independent.session.resume_token));
    int64_t count = scalar("SELECT count(*) FROM user_sessions");
    ResumeResult resumed = {0}; EventBatch events = {0};
    OK(service_resume_session(&services, &second, (StringView){initial.session.resume_token, 64}, now + 1, &resumed, &events, &error));
    assert(resumed.session.expires_at == initial.session.expires_at && events.count == 1);
    assert(events.items[0].payload.type == EVENT_SESSION_ENDED && events.items[0].payload.data.session_ended.reason == SESSION_REPLACED);
    assert(events.items[0].connection.id == first.connection.id && events.items[0].audience == AUDIENCE_CONNECTION);
    assert(scalar("SELECT count(*) FROM user_sessions") == count);
    event_batch_free(&events); resume_result_free(&resumed);
    first.has_session = true;
    User user = {0}; EXPECT(service_get_profile(&services, &first, now + 2, &user, &error), APP_INVALID_SESSION);
    /* EOF cũ không gỡ nhầm liên kết sau resume; detach mới không thu hồi token. */
    session_detach_connection(services.sessions, first.connection);
    OK(service_get_profile(&services, &second, now + 2, &user, &error)); user_free(&user);
    session_detach_connection(services.sessions, second.connection);
    OK(service_resume_session(&services, &second, (StringView){initial.session.resume_token, 64}, now + 3, &resumed, &events, &error));
    assert(!events.count); resume_result_free(&resumed);
    OK(service_logout(&services, &second, now + 4, &error));
    EXPECT(service_resume_session(&services, &second, (StringView){initial.session.resume_token, 64}, now + 5, &resumed, &events, &error), APP_INVALID_SESSION);
    OK(service_get_profile(&services, &third, now + 5, &user, &error)); user_free(&user);
    first.has_session = false;
    EXPECT(service_resume_session(&services, &second, VIEW("BAD_TOKEN"), now, &resumed, &events, &error), APP_INVALID_PAYLOAD);
    EXPECT(service_resume_session(&services, &second, VIEW("0000000000000000000000000000000000000000000000000000000000000000"), now, &resumed, &events, &error), APP_INVALID_SESSION);
    OK(service_logout(&services, &third, now + 6, &error));
    login_result_free(&initial); login_result_free(&independent); ++tests;
}

/**
 * @brief Tính hoặc chuyển <code>reject</code> chốt giao dịch dùng trong auth_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>reject</code> chốt giao dịch.
 */
static int reject_commit(void *unused) { (void)unused; return 1; }

/**
 * @brief Kiểm chứng hủy giao dịch bằng dữ liệu thử.
 */
static void test_rollback(void)
{
    int64_t before = scalar("SELECT count(*) FROM users"); User user = {0};
    RegisterInput reg = {VIEW("rollback"), VIEW("Rollback"), VIEW("Password123!")};
    sqlite3_commit_hook(services.db, reject_commit, NULL);
    EXPECT(service_register(&services, &first, &reg, &user, &error), APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db, NULL, NULL);
    assert(scalar("SELECT count(*) FROM users") == before && !user.username.data);
    int64_t sessions = scalar("SELECT count(*) FROM user_sessions");
    LoginInput input = {VIEW("viet_01"), VIEW("Password123!")}; LoginResult failed = {0}; EventBatch events = {0};
    sqlite3_commit_hook(services.db, reject_commit, NULL);
    EXPECT(service_login(&services, &first, &input, now, &failed, &events, &error), APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db, NULL, NULL);
    assert(!failed.session.resume_token[0] && !failed.user.username.data);
    assert(scalar("SELECT count(*) FROM user_sessions") == sessions);
    SessionRecord record = {0}; bool found = true;
    OK(session_binding_lookup(services.sessions, first.connection, &found, &record, &error)); assert(!found);
    LoginResult current = login(&first);
    sqlite3_commit_hook(services.db, reject_commit, NULL);
    EXPECT(service_logout(&services, &first, now, &error), APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db, NULL, NULL);
    OK(service_get_profile(&services, &first, now, &user, &error)); user_free(&user);
    assert(events.count == 0);
    OK(service_logout(&services, &first, now, &error)); login_result_free(&current); ++tests;
}

/**
 * @brief Kiểm chứng <code>expiry</code> <code>and</code> <code>sweep</code> bằng dữ liệu thử.
 */
static void test_expiry_and_sweep(void)
{
    LoginResult result = login(&first); ResumeResult resumed = {0}; EventBatch events = {0};
    int64_t expiry = result.session.expires_at;
    OK(service_resume_session(&services, &second, (StringView){result.session.resume_token, 64}, expiry - 1, &resumed, &events, &error));
    assert(resumed.session.expires_at == expiry); resume_result_free(&resumed); event_batch_free(&events);
    User user = {0};
    EXPECT(service_get_profile(&services, &second, expiry, &user, &error), APP_INVALID_SESSION);
    EXPECT(service_resume_session(&services, &third, (StringView){result.session.resume_token, 64}, expiry, &resumed, &events, &error), APP_INVALID_SESSION);
    OK(session_sweep_expired(&services, expiry, &events, &error));
    assert(events.count == 1 && events.items[0].connection.id == second.connection.id);
    assert(events.items[0].payload.data.session_ended.reason == SESSION_EXPIRED); event_batch_free(&events);
    OK(session_sweep_expired(&services, expiry, &events, &error)); assert(!events.count);
    login_result_free(&result);
    result = login(&first);
    sql("UPDATE user_sessions SET revoked_at=1001 WHERE revoked_at IS NULL AND expires_at>1001");
    OK(session_sweep_expired(&services, now + 2, &events, &error));
    assert(events.count == 1 && events.items[0].payload.data.session_ended.reason == SESSION_REVOKED);
    event_batch_free(&events); login_result_free(&result); ++tests;
}

/**
 * @brief Kiểm chứng <code>permissions</code> <code>and</code> <code>profile</code> bằng dữ
 *   liệu thử.
 */
static void test_permissions_and_profile(void)
{
    sql("INSERT INTO users(id,username,display_name,password_hash,role) VALUES(2,'other','Other','fixture','user'),(3,'admin','Admin','fixture','admin')");
    sql("INSERT INTO exams(id,mode,room_code,owner_id,easy_count,duration_seconds,created_at) VALUES(1,'room','ROOM01',1,1,60,1000),(2,'practice',NULL,2,1,60,1000)");
    LoginResult result = login(&first); User user = {0}; EventBatch events = {0};
    OK(service_update_profile(&services, &first, VIEW("  新しい名前  "), now, &user, &events, &error));
    assert(!strcmp(user.display_name.data, "新しい名前"));
    assert(events.count == 1 && events.items[0].payload.type == EVENT_ROOM_LIST_UPDATED);
    assert(events.items[0].audience == AUDIENCE_ALL_AUTHENTICATED); user_free(&user); event_batch_free(&events);
    OK(service_update_profile(&services, &first, VIEW("新しい名前"), now, &user, &events, &error));
    assert(!events.count); user_free(&user);
    sqlite3_commit_hook(services.db, reject_commit, NULL);
    EXPECT(service_update_profile(&services, &first, VIEW("Rollback"), now, &user, &events, &error), APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db, NULL, NULL); assert(!events.count && !user.username.data);
    OK(service_get_profile(&services, &first, now, &user, &error)); assert(!strcmp(user.display_name.data, "新しい名前")); user_free(&user);
    OK(database_begin_read(services.db));
    EXPECT(require_admin_tx(&services, &first, now, &user, &error), APP_FORBIDDEN); assert(!user.username.data);
    OK(require_room_owner_tx(services.db, 1, 1, &error));
    OK(require_room_member_tx(services.db, 1, 1, &error));
    EXPECT(require_room_owner_tx(services.db, 3, 1, &error), APP_FORBIDDEN);
    EXPECT(require_room_member_tx(services.db, 3, 1, &error), APP_FORBIDDEN);
    EXPECT(require_attempt_owner_tx(services.db, 3, 1, &error), APP_FORBIDDEN);
    EXPECT(require_room_owner_tx(services.db, 1, 2, &error), APP_ROOM_NOT_FOUND);
    EXPECT(require_room_member_tx(services.db, 1, 999, &error), APP_ROOM_NOT_FOUND);
    EXPECT(require_attempt_owner_tx(services.db, 1, 999, &error), APP_EXAM_NOT_FOUND);
    OK(database_commit(services.db));
    sql("UPDATE users SET role='admin' WHERE id=1");
    OK(database_begin_read(services.db)); OK(require_admin_tx(&services, &first, now, &user, &error));
    assert(user.role == ROLE_ADMIN); user_free(&user); OK(database_commit(services.db));
    sql("UPDATE users SET role='user' WHERE id=1");
    OK(service_get_profile(&services, &first, now, &user, &error)); assert(user.role == ROLE_USER); user_free(&user);
    OK(service_logout(&services, &first, now, &error)); login_result_free(&result); ++tests;
}

/**
 * @brief Kiểm chứng bảng đăng ký <code>generation</code> bằng dữ liệu thử.
 */
static void test_registry_generation(void)
{
    SessionRegistry *registry = NULL; OK(session_registry_create(&registry, &error));
    SessionRecord record = {99, 1, 1000, 87400}; SessionBindingChange change = {0};
    OK(session_bind_connection(registry, &record, (ConnectionKey){7, 1}, &change, &error)); assert(!change.had_previous);
    OK(session_bind_connection(registry, &record, (ConnectionKey){7, 2}, &change, &error));
    assert(change.had_previous && change.previous.generation == 1);
    session_detach_connection(registry, (ConnectionKey){7, 1});
    bool found = false; SessionRecord actual = {0};
    OK(session_binding_lookup(registry, (ConnectionKey){7, 2}, &found, &actual, &error)); assert(found && actual.id == 99);
    SessionRecord another = {100, 1, 1000, 87400};
    EXPECT(session_bind_connection(registry, &another, (ConnectionKey){7, 2}, &change, &error), APP_ALREADY_AUTHENTICATED);
    session_registry_destroy(&registry); session_registry_destroy(&registry); ++tests;
}

/**
 * @brief Kiểm chứng cơ sở dữ liệu <code>busy</code> <code>and</code> <code>transaction</code>
 *   <code>contract</code> bằng dữ liệu thử.
 */
static void test_db_busy_and_transaction_contract(void)
{
    char path[] = "/tmp/nihonquiz-t07-busy-XXXXXX";
    int fd = mkstemp(path); assert(fd >= 0); close(fd);
    sqlite3 *memory = services.db, *copy = NULL, *locker = NULL;
    assert(sqlite3_open(path, &copy) == SQLITE_OK);
    sqlite3_backup *backup = sqlite3_backup_init(copy, "main", memory, "main"); assert(backup);
    assert(sqlite3_backup_step(backup, -1) == SQLITE_DONE); assert(sqlite3_backup_finish(backup) == SQLITE_OK);
    assert(sqlite3_open(path, &locker) == SQLITE_OK);
    assert(sqlite3_exec(locker, "BEGIN IMMEDIATE", NULL, NULL, NULL) == SQLITE_OK);
    services.db = copy;
    RegisterInput reg = {VIEW("busy_user"), VIEW("Busy"), VIEW("Password123!")}; User user = {0};
    EXPECT(service_register(&services, &first, &reg, &user, &error), APP_SERVER_BUSY);
    LoginInput input = {VIEW("viet_01"), VIEW("Password123!")}; LoginResult result = {0}; EventBatch events = {0};
    EXPECT(service_login(&services, &first, &input, now, &result, &events, &error), APP_SERVER_BUSY);
    assert(!result.user.username.data && !result.session.resume_token[0] && !events.count);
    assert(sqlite3_get_autocommit(copy));
    assert(sqlite3_exec(locker, "ROLLBACK", NULL, NULL, NULL) == SQLITE_OK);
    assert(sqlite3_close(locker) == SQLITE_OK); assert(sqlite3_close(copy) == SQLITE_OK); unlink(path);
    services.db = memory;
    bool found = true; SessionRecord record = {0};
    OK(session_binding_lookup(services.sessions, first.connection, &found, &record, &error)); assert(!found);
    EXPECT(repo_find_user_by_id_tx(memory, 1, &found, &user, &error), APP_INVALID_STATE);
    OK(database_begin_read(memory));
    EXPECT(service_get_profile(&services, &first, now, &user, &error), APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(memory)); OK(database_rollback(memory));
    ++tests;
}

/**
 * @brief Kiểm chứng <code>restart</code> <code>and</code> <code>time</code>
 *   <code>bounds</code> bằng dữ liệu thử.
 */
static void test_restart_and_time_bounds(void)
{
    LoginInput input = {VIEW("viet_01"), VIEW("Password123!")}; LoginResult result = {0}; EventBatch events = {0};
    EXPECT(service_login(&services, &first, &input, -1, &result, &events, &error), APP_INVALID_PAYLOAD);
    EXPECT(service_login(&services, &first, &input, NQ_MAX_SAFE_INTEGER, &result, &events, &error), APP_INVALID_PAYLOAD);
    result = login(&first);
    session_registry_destroy(&services.sessions); OK(session_registry_create(&services.sessions, &error));
    ResumeResult resume = {0};
    OK(service_resume_session(&services, &second, (StringView){result.session.resume_token, 64}, now + 1, &resume, &events, &error));
    assert(!events.count && resume.session.expires_at == result.session.expires_at);
    OK(service_logout(&services, &second, now + 1, &error));
    resume_result_free(&resume); login_result_free(&result); ++tests;
}

/**
 * @brief Đọc <code>deny</code> phiên đăng nhập.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in] table Chuỗi hoặc dãy byte <code>table</code> do bên gọi cung cấp.
 * @param[in] column Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] database Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] source Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int deny_session_read(void *unused, int action, const char *table, const char *column,
    const char *database, const char *source)
{
    (void)unused; (void)column; (void)database; (void)source;
    return action == SQLITE_READ && table && !strcmp(table, "user_sessions") ? SQLITE_DENY : SQLITE_OK;
}

/**
 * @brief Kiểm chứng bị lỗi <code>sweep</code> <code>preserves</code> <code>map</code> bằng dữ
 *   liệu thử.
 */
static void test_failed_sweep_preserves_map(void)
{
    LoginResult result = login(&first); EventBatch events = {0};
    assert(sqlite3_set_authorizer(services.db, deny_session_read, NULL) == SQLITE_OK);
    EXPECT(session_sweep_expired(&services, result.session.expires_at, &events, &error), APP_INTERNAL_ERROR);
    assert(!events.items && !events.count && sqlite3_get_autocommit(services.db));
    assert(sqlite3_set_authorizer(services.db, NULL, NULL) == SQLITE_OK);
    SessionRecord record = {0}; bool found = false;
    OK(session_binding_lookup(services.sessions, first.connection, &found, &record, &error)); assert(found);
    User user = {0}; OK(service_get_profile(&services, &first, now, &user, &error)); user_free(&user);
    OK(service_logout(&services, &first, now, &error)); login_result_free(&result); ++tests;
}

/**
 * @brief Kiểm chứng <code>bound</code> không hợp lệ phiên đăng nhập <code>before</code>
 *   <code>sweep</code> bằng dữ liệu thử.
 */
static void test_bound_invalid_session_before_sweep(void)
{
    LoginInput credentials = {VIEW("viet_01"), VIEW("Password123!")};
    RegisterInput registration = {VIEW("not_created"), VIEW("No write"), VIEW("Password123!")};
    for (int revoked = 0; revoked < 2; ++revoked) {
        LoginResult active = login(&first), independent = login(&third);
        int64_t checked_at = active.session.expires_at;
        if (revoked) {
            OK(database_begin_immediate(services.db));
            SessionRecord session = {0}; bool found = false;
            OK(session_binding_lookup(services.sessions, first.connection, &found, &session, &error)); assert(found);
            OK(repo_revoke_session_tx(services.db, session.id, now + 1, &error)); OK(database_commit(services.db));
            checked_at = now + 2;
        }
        int64_t users_before = scalar("SELECT count(*) FROM users"), sessions_before = scalar("SELECT count(*) FROM user_sessions");
        for (int cached = 0; cached < 2; ++cached) {
            RequestContext stale = first; stale.has_session = cached != 0;
            stale.user_id = 999; stale.session_id = 999;
            LoginResult denied = {0}; ResumeResult resumed = {0}; EventBatch events = {0}; User user = {0};
            EXPECT(service_login(&services, &stale, &credentials, checked_at, &denied, &events, &error), APP_INVALID_SESSION);
            EXPECT(service_resume_session(&services, &stale, (StringView){independent.session.resume_token, 64}, checked_at,
                &resumed, &events, &error), APP_INVALID_SESSION);
            EXPECT(service_register(&services, &stale, &registration, &user, &error), APP_INVALID_SESSION);
            assert(!denied.user.username.data && !denied.session.resume_token[0] && !resumed.user.username.data && !user.username.data);
            assert(!events.items && !events.count && sqlite3_get_autocommit(services.db));
            SessionRecord bound = {0}; bool found = false;
            OK(session_binding_lookup(services.sessions, first.connection, &found, &bound, &error)); assert(found);
            OK(session_binding_lookup(services.sessions, third.connection, &found, &bound, &error)); assert(found);
        }
        assert(scalar("SELECT count(*) FROM users") == users_before && scalar("SELECT count(*) FROM user_sessions") == sessions_before);
        EventBatch swept = {0}; OK(session_sweep_expired(&services, checked_at, &swept, &error));
        assert(swept.count == (revoked ? 1u : 2u));
        event_batch_free(&swept);
        if (revoked) OK(service_logout(&services, &third, checked_at, &error));
        login_result_free(&active); login_result_free(&independent);
    }
    ++tests;
}

/**
 * @brief Kiểm chứng <code>unbound</code> <code>stale</code> ngữ cảnh <code>and</code> cơ sở
 *   dữ liệu lỗi <code>guard</code> bằng dữ liệu thử.
 */
static void test_unbound_stale_context_and_db_error_guard(void)
{
    LoginInput credentials = {VIEW("viet_01"), VIEW("Password123!")};
    LoginResult active = login(&first), denied = {0}; ResumeResult resumed = {0}; EventBatch events = {0};
    RequestContext stale = second; stale.has_session = true;
    EXPECT(service_login(&services, &stale, &credentials, now, &denied, &events, &error), APP_INVALID_SESSION);
    EXPECT(service_resume_session(&services, &stale, (StringView){active.session.resume_token, 64}, now, &resumed, &events, &error), APP_INVALID_SESSION);
    assert(sqlite3_set_authorizer(services.db, deny_session_read, NULL) == SQLITE_OK);
    EXPECT(service_login(&services, &first, &credentials, now, &denied, &events, &error), APP_INTERNAL_ERROR);
    EXPECT(service_resume_session(&services, &first, (StringView){active.session.resume_token, 64}, now, &resumed, &events, &error), APP_INTERNAL_ERROR);
    assert(sqlite3_get_autocommit(services.db)); assert(!events.items && !events.count);
    assert(sqlite3_set_authorizer(services.db, NULL, NULL) == SQLITE_OK);
    /* Guard không được rollback transaction do caller mở trước. */
    OK(database_begin_read(services.db));
    EXPECT(service_login(&services, &first, &credentials, now, &denied, &events, &error), APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db)); OK(database_rollback(services.db));
    /* Phiên hợp lệ vẫn là ALREADY_AUTHENTICATED sau lỗi DB, không đổi map. */
    EXPECT(service_login(&services, &first, &credentials, now, &denied, &events, &error), APP_ALREADY_AUTHENTICATED);
    EXPECT(service_resume_session(&services, &first, (StringView){active.session.resume_token, 64}, now, &resumed, &events, &error), APP_ALREADY_AUTHENTICATED);
    OK(service_logout(&services, &first, now, &error)); login_result_free(&active); ++tests;
}

/**
 * @brief Tính hoặc chuyển yêu cầu dùng trong auth_test.
 * @param[in] action Chuỗi hoặc dãy byte lệnh do bên gọi cung cấp.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @return Giá trị kiểu <code>ProtocolRequest</code> tương ứng với kết quả xử lý.
 */
static ProtocolRequest request(const char *action, const char *payload)
{
    char buffer[2048];
    int size = snprintf(buffer, sizeof buffer, "{\"version\":1,\"type\":\"request\",\"request_id\":\"auth-test\",\"action\":\"%s\",\"payload\":%s}", action, payload);
    ProtocolRequest req = {0}; bool close = false;
    OK(protocol_parse_request((const unsigned char *)buffer, (size_t)size, &req, &close, &error));
    assert(!close); return req;
}

/**
 * @brief Kiểm chứng <code>handlers</code> bằng dữ liệu thử.
 */
static void test_handlers(void)
{
    ProtocolResponse response = {0}; EventBatch events = {0};
    ProtocolRequest req = request("REGISTER", "{\"username\":\"new_user\",\"display_name\":\"Name\",\"password\":\"Password123!\",\"role\":\"admin\"}");
    OK(handle_register(&services, &first, &req, now, &response, &events, &error));
    assert(!strcmp(json_string_value(json_object_get(json_object_get(response.payload, "user"), "role")), "user"));
    protocol_response_free(&response); protocol_request_free(&req);
    req = request("LOGIN", "{\"username\":\"new_user\",\"password\":\"Password123!\"}");
    OK(handle_login(&services, &first, &req, now, &response, &events, &error));
    json_t *session = json_object_get(response.payload, "session");
    char token[65]; snprintf(token, sizeof token, "%s", json_string_value(json_object_get(session, "resume_token")));
    assert(!json_object_get(json_object_get(response.payload, "user"), "password_hash"));
    OwnedBytes bytes = {0}; OK(protocol_response_encode(&response, &bytes, &error)); assert(bytes.length < NQ_MAX_FRAME_BYTES);
    owned_bytes_free(&bytes); protocol_response_free(&response); protocol_request_free(&req);
    req = request("UPDATE_PROFILE", "{\"display_name\":\"Updated\",\"role\":\"admin\",\"user_id\":3}");
    OK(handle_update_profile(&services, &first, &req, now, &response, &events, &error));
    assert(!events.count); assert(!json_object_get(response.payload, "session"));
    protocol_response_free(&response); protocol_request_free(&req);
    req = request("GET_PROFILE", "{}"); OK(handle_get_profile(&services, &first, &req, now, &response, &events, &error));
    assert(!json_object_get(response.payload, "session")); protocol_response_free(&response); protocol_request_free(&req);
    char payload[128]; snprintf(payload, sizeof payload, "{\"resume_token\":\"%s\"}", token);
    req = request("RESUME_SESSION", payload); OK(handle_resume_session(&services, &second, &req, now, &response, &events, &error));
    assert(json_object_size(json_object_get(response.payload, "session")) == 1 && events.count == 1);
    event_batch_free(&events); protocol_response_free(&response); protocol_request_free(&req);
    req = request("LOGOUT", "{}"); OK(handle_logout(&services, &second, &req, now, &response, &events, &error));
    assert(json_object_size(response.payload) == 0 && !events.count);
    protocol_response_free(&response); protocol_request_free(&req); ++tests;
}

/**
 * @brief Kiểm chứng <code>disabled</code> <code>demo</code> <code>accounts</code> bằng dữ
 *   liệu thử.
 */
static void test_disabled_demo_accounts(void)
{
    /* Nạp nguyên dữ liệu demo thật trong DB RAM riêng, không đổi fixture của các test khác. */
    ServiceContext saved = services;
    services = (ServiceContext){0}; init(); load_sql_file("../sql/demo.sql");
    RequestContext client = {.hello_complete = true, .connection = {100, 1}};
    const char *usernames[] = {"demo_host", "DEMO_MEMBER", "demo_learner"};
    const char *passwords[] = {"Password123!", "dummy-password-not-an-account"};
    assert(scalar("SELECT count(*) FROM users WHERE password_hash='disabled-demo-account'") == 3);
    for (size_t i = 0; i < sizeof usernames / sizeof usernames[0]; ++i) {
        for (size_t j = 0; j < sizeof passwords / sizeof passwords[0]; ++j) {
            LoginInput input = {{usernames[i], strlen(usernames[i])}, {passwords[j], strlen(passwords[j])}};
            LoginResult result = {0}; EventBatch events = {0};
            EXPECT(service_login(&services, &client, &input, now, &result, &events, &error), APP_INVALID_CREDENTIALS);
            assert(error.code == APP_INVALID_CREDENTIALS && !result.user.username.data && !result.session.resume_token[0]);
            assert(!events.count && !events.items && sqlite3_get_autocommit(services.db));
            SessionRecord bound = {0}; bool found = true;
            OK(session_binding_lookup(services.sessions, client.connection, &found, &bound, &error)); assert(!found);
            assert(scalar("SELECT count(*) FROM user_sessions") == 0);
        }
    }
    /* Kiểm tra cả handler; marker chỉ được nhận diện tại auth, không tại password_verify. */
    ProtocolRequest req = request("LOGIN", "{\"username\":\"demo_host\",\"password\":\"Password123!\"}");
    ProtocolResponse response = {0}; EventBatch events = {0};
    EXPECT(handle_login(&services, &client, &req, now, &response, &events, &error), APP_INVALID_CREDENTIALS);
    assert(!response.payload && !events.count); protocol_response_free(&response); protocol_request_free(&req);
    bool matches = true;
    EXPECT(password_verify(VIEW("Password123!"), VIEW("disabled-demo-account"), &matches, &error), APP_INTERNAL_ERROR);
    assert(!matches);
    /* Chuỗi gần giống marker và hash Argon2id thật bị hỏng không được che thành lỗi xác thực. */
    sql("UPDATE users SET password_hash='disabled-demo-account-extra' WHERE username='demo_host'");
    LoginInput corrupt = {VIEW("demo_host"), VIEW("Password123!")}; LoginResult denied = {0};
    EXPECT(service_login(&services, &client, &corrupt, now, &denied, &events, &error), APP_INTERNAL_ERROR);
    OwnedString hash = {0}; OK(password_hash(VIEW("Password123!"), &hash, &error)); hash.data[0] = '!';
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(services.db, "UPDATE users SET password_hash=?1 WHERE username='demo_host'", -1, &stmt, NULL) == SQLITE_OK);
    assert(sqlite3_bind_text(stmt, 1, hash.data, (int)hash.length, SQLITE_TRANSIENT) == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_DONE); sqlite3_finalize(stmt); password_hash_clear(&hash);
    EXPECT(service_login(&services, &client, &corrupt, now, &denied, &events, &error), APP_INTERNAL_ERROR);
    assert(!denied.user.username.data && !denied.session.resume_token[0] && !events.count);
    assert(scalar("SELECT count(*) FROM user_sessions") == 0);
    /* Không chặn username có tiền tố demo_ nếu tài khoản có hash hợp lệ. */
    RegisterInput enabled = {VIEW("demo_enabled"), VIEW("Enabled"), VIEW("Password123!")}; User user = {0};
    OK(service_register(&services, &client, &enabled, &user, &error)); user_free(&user);
    LoginInput credentials = {VIEW("demo_enabled"), VIEW("Password123!")}; LoginResult valid = {0};
    OK(service_login(&services, &client, &credentials, now, &valid, &events, &error));
    assert(valid.session.resume_token[0]); OK(service_logout(&services, &client, now, &error)); login_result_free(&valid);
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db) == SQLITE_OK);
    services = saved; ++tests;
}

/**
 * @brief Kiểm tra chính sách chung giữa C/TypeScript và đăng nhập tài khoản cũ.
 */
static void test_registration_password_policy(void)
{
    ServiceContext saved = services;
    services = (ServiceContext){0}; init();
    RequestContext client = {.hello_complete = true, .connection = {200, 1}};
    json_error_t json_error;
    /* Chỉ fixture cho phép NUL để kiểm tra chính sách từ chối, không nới parser wire. */
    json_t *cases = json_load_file("registration_password_cases.json", JSON_ALLOW_NUL, &json_error);
    assert(json_is_array(cases) && json_array_size(cases) > 0);
    size_t index; json_t *item;
    json_array_foreach(cases, index, item) {
        const json_t *value = json_object_get(item, "password");
        StringView password = {json_string_value(value), json_string_length(value)};
        bool valid = json_is_true(json_object_get(item, "valid"));
        assert(password_registration_valid(password) == valid);
        json_t *payload = json_pack("{s:s,s:s,s:O}", "username", "policy_user", "display_name", "Policy", "password", value);
        assert(payload);
        EXPECT(protocol_validate_request_payload(ACTION_REGISTER, payload), valid ? APP_OK : APP_INVALID_PAYLOAD);
        json_decref(payload);
        if (!valid) {
            int64_t before = scalar("SELECT count(*) FROM users");
            RegisterInput input = {VIEW("policy_user"), VIEW("Policy"), password}; User user = {0};
            EXPECT(service_register(&services, &client, &input, &user, &error), APP_INVALID_PAYLOAD);
            assert(!user.username.data && sqlite3_get_autocommit(services.db));
            assert(scalar("SELECT count(*) FROM users") == before);
            assert(scalar("SELECT count(*) FROM user_sessions") == 0);
        }
    }
    json_decref(cases);
    char maximum[129]; memset(maximum, 'x', sizeof maximum); maximum[0] = '1'; maximum[1] = '!';
    assert(password_registration_valid((StringView){maximum, 128}));
    assert(!password_registration_valid((StringView){maximum, 129}));
    assert(!password_registration_valid(VIEW("abcdefg1!\xff")));

    /* Tạo hash bằng API cũ như DB đã có, không đi qua đăng ký mới. */
    OwnedString hash = {0}; OK(password_hash(VIEW("oldpass8"), &hash, &error));
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(services.db, "INSERT INTO users(username,display_name,password_hash) VALUES('legacy_user','Legacy',?1)", -1, &stmt, NULL) == SQLITE_OK);
    assert(sqlite3_bind_text(stmt, 1, hash.data, (int)hash.length, SQLITE_TRANSIENT) == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_DONE); sqlite3_finalize(stmt); password_hash_clear(&hash);
    LoginInput legacy = {VIEW("legacy_user"), VIEW("oldpass8")}; LoginResult result = {0}; EventBatch events = {0};
    OK(service_login(&services, &client, &legacy, now, &result, &events, &error));
    assert(result.user.id > 0 && result.session.resume_token[0]);
    OK(service_logout(&services, &client, now, &error)); login_result_free(&result); event_batch_free(&events);

    RegisterInput valid = {VIEW("policy_user"), VIEW("Policy"), VIEW("abcdefg1!")}; User user = {0};
    OK(service_register(&services, &client, &valid, &user, &error)); user_free(&user);
    LoginInput credentials = {VIEW("policy_user"), VIEW("abcdefg1!")};
    OK(service_login(&services, &client, &credentials, now, &result, &events, &error));
    OK(service_logout(&services, &client, now, &error)); login_result_free(&result); event_batch_free(&events);
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db) == SQLITE_OK);
    services = saved; ++tests;
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    init(); test_password(); test_register(); test_login_token(); test_resume_and_logout(); test_rollback();
    test_expiry_and_sweep(); test_permissions_and_profile(); test_registry_generation();
    test_db_busy_and_transaction_contract(); test_restart_and_time_bounds(); test_failed_sweep_preserves_map();
    test_bound_invalid_session_before_sweep(); test_unbound_stale_context_and_db_error_guard(); test_handlers();
    test_disabled_demo_accounts(); test_registration_password_policy();
    assert(sqlite3_get_autocommit(services.db));
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db) == SQLITE_OK);
    printf("T07: %d test groups on current schema, auth handlers, password, sessions, rollback and permissions OK\n", tests);
    return 0;
}
