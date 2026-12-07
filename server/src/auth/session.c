/* T07 - Đinh Văn Phạm Việt: phiên DB v6 và registry độc lập với socket. */
#include "auth_internal.h"
#include <sodium.h>

typedef struct { SessionRecord session; ConnectionKey key; } Binding;
struct SessionRegistry { Binding *items; size_t count, capacity; };

/** So khớp cả ID và generation, tránh callback socket cũ gỡ phiên mới. */
static bool same_key(ConnectionKey a, ConnectionKey b) { return a.id == b.id && a.generation == b.generation; }

AppErrorCode session_registry_create(SessionRegistry **out, AppError *error)
{
    if (!out) return auth_error(error, APP_INVALID_PAYLOAD);
    *out = calloc(1, sizeof **out);
    return auth_error(error, *out ? APP_OK : APP_INTERNAL_ERROR);
}

void session_registry_destroy(SessionRegistry **registry)
{
    if (!registry || !*registry) return;
    free((*registry)->items); free(*registry); *registry = NULL;
}

AppErrorCode session_reserve(SessionRegistry *registry, AppError *error)
{
    if (!registry) return auth_error(error, APP_INVALID_STATE);
    if (registry->count < registry->capacity) return auth_error(error, APP_OK);
    if (registry->capacity > SIZE_MAX / 2 / sizeof(Binding)) return auth_error(error, APP_INTERNAL_ERROR);
    size_t capacity = registry->capacity ? registry->capacity * 2 : 16;
    Binding *items = realloc(registry->items, capacity * sizeof *items);
    if (!items) return auth_error(error, APP_INTERNAL_ERROR);
    registry->items = items; registry->capacity = capacity;
    return auth_error(error, APP_OK);
}

AppErrorCode session_bind_connection(SessionRegistry *registry, const SessionRecord *session,
    ConnectionKey key, SessionBindingChange *out, AppError *error)
{
    if (out) *out = (SessionBindingChange){0};
    if (!registry || !session || !out || !key.id || !key.generation || session->id <= 0 || session->user_id <= 0
        || session->id > NQ_MAX_SAFE_INTEGER || session->user_id > NQ_MAX_SAFE_INTEGER
        || !auth_time(session->created_at) || session->created_at > NQ_MAX_SAFE_INTEGER - NQ_SESSION_TTL_SECONDS
        || session->expires_at != session->created_at + NQ_SESSION_TTL_SECONDS)
        return auth_error(error, APP_INVALID_PAYLOAD);
    size_t existing = registry->count;
    /* Bước 1: kiểm tra toàn map trước khi thay đổi để tránh gắn hai phiên vào cùng key. */
    for (size_t i = 0; i < registry->count; ++i) {
        if (same_key(registry->items[i].key, key) && registry->items[i].session.id != session->id)
            return auth_error(error, APP_ALREADY_AUTHENTICATED);
        if (registry->items[i].session.id == session->id) existing = i;
    }
    if (existing < registry->count) {
        /* Bước 2: thay binding cũ ngay trong cùng lượt gọi trên vòng I/O một luồng. */
        Binding *item = &registry->items[existing];
        if (!same_key(item->key, key)) { out->had_previous = true; out->previous = item->key; }
        *item = (Binding){ *session, key };
    } else {
        /* Bước 3: nhánh thêm mới chỉ sửa count sau khi cấp phát thành công. */
        AppErrorCode code = session_reserve(registry, error);
        if (code != APP_OK) return code;
        registry->items[registry->count++] = (Binding){ *session, key };
    }
    return auth_error(error, APP_OK);
}

void session_detach_connection(SessionRegistry *registry, ConnectionKey key)
{
    if (!registry) return;
    for (size_t i = 0; i < registry->count; ++i) {
        if (same_key(registry->items[i].key, key)) {
            registry->items[i] = registry->items[--registry->count]; return;
        }
    }
}

AppErrorCode session_binding_lookup(const SessionRegistry *registry, ConnectionKey key,
    bool *found, SessionRecord *out, AppError *error)
{
    if (found) *found = false;
    if (out) *out = (SessionRecord){0};
    if (!registry || !found || !out || !key.id || !key.generation) return auth_error(error, APP_INVALID_STATE);
    for (size_t i = 0; i < registry->count; ++i) {
        if (same_key(registry->items[i].key, key)) { *found = true; *out = registry->items[i].session; break; }
    }
    return auth_error(error, APP_OK);
}

/** Đọc record từ statement chỉ chứa phiên đã kiểm tra hợp lệ. */
static SessionRecord read_session(sqlite3_stmt *stmt)
{
    return (SessionRecord){sqlite3_column_int64(stmt, 0), sqlite3_column_int64(stmt, 1),
        sqlite3_column_int64(stmt, 2), sqlite3_column_int64(stmt, 3)};
}

AppErrorCode session_create_tx(sqlite3 *db, int64_t user_id, int64_t now,
    SessionRecord *out, SessionCredentials *credentials, AppError *error)
{
    if (out) *out = (SessionRecord){0};
    if (credentials) session_credentials_clear(credentials);
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!out || !credentials || user_id <= 0 || user_id > NQ_MAX_SAFE_INTEGER || !auth_time(now)
        || now > NQ_MAX_SAFE_INTEGER - NQ_SESSION_TTL_SECONDS) return auth_error(error, APP_INVALID_PAYLOAD);
    if (sodium_init() < 0) return auth_error(error, APP_INTERNAL_ERROR);
    /* Bước 1: token gốc chỉ thuộc credentials; digest tính trên chuỗi ASCII, không trên raw bytes. */
    unsigned char random[NQ_SESSION_RANDOM_BYTES], digest[crypto_hash_sha256_BYTES];
    randombytes_buf(random, sizeof random);
    sodium_bin2hex(credentials->resume_token, sizeof credentials->resume_token, random, sizeof random);
    crypto_hash_sha256(digest, (const unsigned char *)credentials->resume_token, NQ_TOKEN_HEX_LENGTH);
    sodium_memzero(random, sizeof random);
    credentials->expires_at = now + NQ_SESSION_TTL_SECONDS;
    /* Bước 2: insert bằng bind BLOB; caller còn phải commit trước khi bind registry. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "INSERT INTO user_sessions(user_id,token_hash,created_at,expires_at) VALUES(?1,?2,?3,?4)", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, user_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_blob(stmt, 2, digest, sizeof digest, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, now);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, credentials->expires_at);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* Bước 3: dọn dữ liệu mật mã tạm ở cả nhánh thành công/lỗi. */
    sqlite3_finalize(stmt); sodium_memzero(digest, sizeof digest);
    if (rc != SQLITE_DONE) { session_credentials_clear(credentials); return auth_error(error, database_sqlite_error_code(rc)); }
    int64_t id = sqlite3_last_insert_rowid(db);
    if (id <= 0 || id > NQ_MAX_SAFE_INTEGER) { session_credentials_clear(credentials); return auth_error(error, APP_INTERNAL_ERROR); }
    *out = (SessionRecord){ id, user_id, now, credentials->expires_at };
    return auth_error(error, APP_OK);
}

AppErrorCode session_lookup_valid_tx(sqlite3 *db, StringView token, int64_t now, SessionRecord *out, AppError *error)
{
    if (out) *out = (SessionRecord){0};
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!out || !auth_time(now) || !token.data || token.length != NQ_TOKEN_HEX_LENGTH)
        return auth_error(error, APP_INVALID_PAYLOAD);
    for (size_t i = 0; i < token.length; ++i)
        if (!((token.data[i] >= '0' && token.data[i] <= '9') || (token.data[i] >= 'a' && token.data[i] <= 'f')))
            return auth_error(error, APP_INVALID_PAYLOAD);
    if (sodium_init() < 0) return auth_error(error, APP_INTERNAL_ERROR);
    unsigned char digest[crypto_hash_sha256_BYTES];
    crypto_hash_sha256(digest, (const unsigned char *)token.data, token.length);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT s.id,s.user_id,s.created_at,s.expires_at FROM user_sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=?1 AND s.revoked_at IS NULL AND ?2<s.expires_at", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_blob(stmt, 1, digest, sizeof digest, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, now);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) *out = read_session(stmt);
    sqlite3_finalize(stmt); sodium_memzero(digest, sizeof digest);
    return auth_error(error, rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_INVALID_SESSION : database_sqlite_error_code(rc));
}

AppErrorCode session_check_bound_tx(sqlite3 *db, const SessionRegistry *registry, ConnectionKey key,
    int64_t now, SessionRecord *out, AppError *error)
{
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!auth_time(now) || !out) return auth_error(error, APP_INVALID_PAYLOAD);
    bool found = false; SessionRecord binding = {0};
    AppErrorCode code = session_binding_lookup(registry, key, &found, &binding, error);
    if (code != APP_OK) return code;
    if (!found) return auth_error(error, APP_INVALID_SESSION);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT s.id,s.user_id,s.created_at,s.expires_at FROM user_sessions s JOIN users u ON u.id=s.user_id WHERE s.id=?1 AND s.user_id=?2 AND s.revoked_at IS NULL AND ?3<s.expires_at", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, binding.id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, binding.user_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, now);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) *out = read_session(stmt);
    sqlite3_finalize(stmt);
    return auth_error(error, rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_INVALID_SESSION : database_sqlite_error_code(rc));
}

AppErrorCode session_revoke_tx(sqlite3 *db, int64_t id, int64_t now, AppError *error)
{
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (id <= 0 || id > NQ_MAX_SAFE_INTEGER || !auth_time(now)) return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "UPDATE user_sessions SET revoked_at=?1 WHERE id=?2 AND revoked_at IS NULL AND created_at<=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, now);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    bool changed = sqlite3_changes(db) == 1;
    sqlite3_finalize(stmt);
    return auth_error(error, rc != SQLITE_DONE ? database_sqlite_error_code(rc) : changed ? APP_OK : APP_INVALID_SESSION);
}

AppErrorCode session_sweep_expired(ServiceContext *context, int64_t now, EventBatch *out, AppError *error)
{
    if (!context || !context->sessions || !out || out->items || out->count || !auth_time(now)) return auth_error(error, APP_INVALID_STATE);
    SessionRegistry *registry = context->sessions;
    AppErrorCode code = database_begin_read(context->db);
    if (code != APP_OK) return auth_error(error, code);
    /* Bước 1: chuẩn bị batch đầy đủ; lỗi DB/cấp phát không được gỡ map một phần. */
    DomainEvent *events = registry->count ? calloc(registry->count, sizeof *events) : NULL;
    if (registry->count && !events) code = APP_INTERNAL_ERROR;
    size_t count = 0;
    for (size_t i = 0; code == APP_OK && i < registry->count; ++i) {
        SessionRecord valid = {0};
        AppErrorCode checked = session_check_bound_tx(context->db, registry, registry->items[i].key, now, &valid, NULL);
        if (checked == APP_OK) continue;
        if (checked != APP_INVALID_SESSION) { code = checked; break; }
        events[count++] = (DomainEvent){ .audience = AUDIENCE_CONNECTION, .connection = registry->items[i].key,
            .payload = { .type = EVENT_SESSION_ENDED, .data.session_ended.reason =
                now >= registry->items[i].session.expires_at ? SESSION_EXPIRED : SESSION_REVOKED } };
    }
    if (code == APP_OK) code = database_commit(context->db);
    if (code != APP_OK) { database_rollback(context->db); free(events); return auth_error(error, code); }
    /* Bước 2: sau snapshot thành công mới vô hiệu quyền; net gửi event rồi đóng socket. */
    for (size_t i = 0; i < count; ++i) session_detach_connection(registry, events[i].connection);
    if (!count) { free(events); events = NULL; }
    *out = (EventBatch){events, count};
    return auth_error(error, APP_OK);
}
