/* T07 - Đinh Văn Phạm Việt: điều phối transaction, không thao tác socket. */
#include "auth_internal.h"
#include "clock.h"
#include <sodium.h>

/** Chuẩn hóa username ASCII thành chữ thường, không trim mật khẩu/username. */
static AppErrorCode username_normalize(StringView input, char out[NQ_USERNAME_MAX_BYTES + 1])
{
    if (!input.data || input.length < NQ_USERNAME_MIN_BYTES || input.length > NQ_USERNAME_MAX_BYTES) return APP_INVALID_PAYLOAD;
    for (size_t i = 0; i < input.length; ++i) {
        unsigned char c = (unsigned char)input.data[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return APP_INVALID_PAYLOAD;
        out[i] = (char)c;
    }
    out[input.length] = 0; return APP_OK;
}

/** Nhận diện Unicode White_Space và BOM theo quy tắc trim của client. */
static bool whitespace(uint32_t c)
{
    return (c >= 9 && c <= 13) || c == 32 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a)
        || c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000 || c == 0xfeff;
}

/** Trim tên sau kiểm tra UTF-8; trả view mượn và đo giới hạn theo byte. */
static AppErrorCode name_normalize(StringView input, StringView *out)
{
    if (input.length > NQ_MAX_FRAME_BYTES || !auth_text(input)) return APP_INVALID_PAYLOAD;
    size_t start = input.length, end = 0;
    for (size_t i = 0; i < input.length;) {
        size_t begin = i;
        unsigned char c = (unsigned char)input.data[i++];
        uint32_t point = c;
        size_t extra = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (extra) point = c & ((1u << (6u - extra)) - 1u);
        while (extra--) point = (point << 6) | ((unsigned char)input.data[i++] & 0x3f);
        if (!whitespace(point)) { if (start == input.length) start = begin; end = i; }
    }
    if (end <= start || end - start > NQ_DISPLAY_NAME_MAX_BYTES) return APP_INVALID_PAYLOAD;
    *out = (StringView){input.data + start, end - start}; return APP_OK;
}

/**
 * Kiểm tra handshake, binding và hiệu lực DB trước khi kết luận đã đăng nhập.
 * @param services DB/registry mượn, guard tự mở snapshot đọc nếu còn binding.
 * @param context Key hiện tại; has_session chỉ dùng nhận biết snapshot đã mất binding.
 * @param request_time Thời gian LOGIN/RESUME; NULL cho REGISTER dùng đồng hồ UTC hiện tại.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK khi chưa gắn phiên; ALREADY_AUTHENTICATED chỉ khi phiên còn hợp lệ.
 */
static AppErrorCode unauthenticated(ServiceContext *services, const RequestContext *context,
    const int64_t *request_time, AppError *error)
{
    if (!services || !services->db || !services->sessions || !context || !context->connection.id || !context->connection.generation)
        return auth_error(error, APP_INVALID_STATE);
    if (!context->hello_complete) return auth_error(error, APP_HANDSHAKE_REQUIRED);
    if (request_time && !auth_time(*request_time)) return auth_error(error, APP_INVALID_PAYLOAD);
    bool found = false; SessionRecord record = {0};
    AppErrorCode code = session_binding_lookup(services->sessions, context->connection, &found, &record, error);
    if (code != APP_OK) return code;
    if (!found) return auth_error(error, context->has_session ? APP_INVALID_SESSION : APP_OK);
    /* Bước 1: binding chỉ xác định key; phải kiểm tra hạn/thu hồi/tài khoản từ DB. */
    const int64_t now = request_time ? *request_time : clock_unix_seconds();
    if (!auth_time(now)) return auth_error(error, APP_INTERNAL_ERROR);
    code = database_begin_read(services->db);
    if (code != APP_OK) return auth_error(error, code);
    code = session_check_bound_tx(services->db, services->sessions, context->connection, now, &record, error);
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) database_rollback(services->db);
    /* Bước 2: giữ map để net trả INVALID_SESSION rồi đóng/gỡ theo key; không tự đổi phiên. */
    return auth_error(error, code == APP_OK ? APP_ALREADY_AUTHENTICATED : code);
}

AppErrorCode auth_register(ServiceContext *services, const RequestContext *context,
    const RegisterInput *input, User *out, AppError *error)
{
    AppErrorCode code = unauthenticated(services, context, NULL, error);
    if (code != APP_OK) return code;
    if (!input || !out) return auth_error(error, APP_INVALID_PAYLOAD);
    char username[NQ_USERNAME_MAX_BYTES + 1]; StringView name = {0}; OwnedString hash = {0};
    code = username_normalize(input->username, username);
    if (code == APP_OK) code = name_normalize(input->display_name, &name);
    /* Bước 1: băm ngoài transaction để không giữ khóa ghi trong lúc tính Argon2id. */
    if (code == APP_OK) code = password_hash(input->password, &hash, error);
    if (code == APP_OK) code = database_begin_immediate(services->db);
    if (code == APP_OK) {
        code = user_insert_tx(services->db, (StringView){username, input->username.length}, name,
            (StringView){hash.data, hash.length}, out, error);
        if (code == APP_OK) code = database_commit(services->db);
        if (code != APP_OK) { database_rollback(services->db); user_free(out); }
    }
    password_hash_clear(&hash);
    return auth_error(error, code);
}

/**
 * Xác minh bằng hash thật hoặc dummy cho username không có/marker demo bị vô hiệu hóa.
 * Chỉ nhận đúng marker đã dùng trong demo.sql; hash khác bị hỏng vẫn là lỗi nội bộ.
 */
static AppErrorCode verify_credentials(StringView password, const UserAuthRecord *record, bool found, bool *matches, AppError *error)
{
    const char disabled_marker[] = "disabled-demo-account";
    const bool disabled = found && record->password_hash.length == sizeof disabled_marker - 1
        && memcmp(record->password_hash.data, disabled_marker, sizeof disabled_marker - 1) == 0;
    const bool can_authenticate = found && !disabled;
    static OwnedString dummy;
    if (!can_authenticate && !dummy.data) {
        const char text[] = "dummy-password-not-an-account";
        AppErrorCode code = password_hash((StringView){text, sizeof text - 1}, &dummy, error);
        if (code != APP_OK) return code;
    }
    const OwnedString *hash = can_authenticate ? &record->password_hash : &dummy;
    AppErrorCode code = password_verify(password, (StringView){hash->data, hash->length}, matches, error);
    if (!can_authenticate) *matches = false;
    return code;
}

/** Sau commit, bind dùng slot đã reserve; không còn cấp phát có thể lỗi. */
static AppErrorCode finish_binding(ServiceContext *services, const RequestContext *context, const SessionRecord *record,
    EventBatch *events, DomainEvent *event, AppError *error)
{
    SessionBindingChange change = {0};
    AppErrorCode code = session_bind_connection(services->sessions, record, context->connection, &change, error);
    if (code == APP_OK && change.had_previous) {
        *event = (DomainEvent){ .audience = AUDIENCE_CONNECTION, .connection = change.previous,
            .payload = {.type = EVENT_SESSION_ENDED, .data.session_ended.reason = SESSION_REPLACED} };
        *events = (EventBatch){event, 1};
    } else free(event);
    return code;
}

AppErrorCode auth_login(ServiceContext *services, const RequestContext *context, const LoginInput *input,
    int64_t now, LoginResult *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = unauthenticated(services, context, &now, error);
    if (code != APP_OK) return code;
    if (!input || !out || !events || events->count || events->items || !auth_time(now)
        || now > NQ_MAX_SAFE_INTEGER - NQ_SESSION_TTL_SECONDS) return auth_error(error, APP_INVALID_PAYLOAD);
    char username[NQ_USERNAME_MAX_BYTES + 1];
    code = username_normalize(input->username, username);
    if (code != APP_OK) return auth_error(error, code);
    UserAuthRecord record = {0}; bool found = false, matches = false;
    code = database_begin_read(services->db);
    if (code != APP_OK) return auth_error(error, code);
    /* Bước 1: đọc hash rồi nhả snapshot trước khi xác minh mật khẩu. */
    code = user_find_by_username_tx(services->db, (StringView){username, input->username.length}, &found, &record, error);
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) { database_rollback(services->db); goto done; }
    code = verify_credentials(input->password, &record, found, &matches, error);
    if (code != APP_OK) goto done;
    if (!matches) { code = APP_INVALID_CREDENTIALS; goto done; }
    code = session_reserve(services->sessions, error);
    if (code != APP_OK) goto done;
    code = database_begin_immediate(services->db);
    if (code != APP_OK) goto done;
    /* Bước 2: đọc lại role/user ở transaction ghi, lưu phiên rồi mới chuyển map. */
    code = user_find_by_id_tx(services->db, record.user.id, &found, &out->user, error);
    SessionRecord session = {0};
    if (code == APP_OK && !found) code = APP_INVALID_CREDENTIALS;
    if (code == APP_OK) code = session_create_tx(services->db, record.user.id, now, &session, &out->session, error);
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) { database_rollback(services->db); goto done; }
    SessionBindingChange change = {0};
    code = session_bind_connection(services->sessions, &session, context->connection, &change, error);
done:
    user_auth_record_free(&record);
    if (code != APP_OK) login_result_free(out);
    return auth_error(error, code);
}

AppErrorCode auth_resume(ServiceContext *services, const RequestContext *context, StringView token,
    int64_t now, ResumeResult *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = unauthenticated(services, context, &now, error);
    if (code != APP_OK) return code;
    if (!out || !events || events->items || events->count || !auth_time(now)) return auth_error(error, APP_INVALID_PAYLOAD);
    code = session_reserve(services->sessions, error);
    if (code != APP_OK) return code;
    DomainEvent *event = calloc(1, sizeof *event);
    if (!event) return auth_error(error, APP_INTERNAL_ERROR);
    code = database_begin_read(services->db);
    if (code != APP_OK) { free(event); return auth_error(error, code); }
    SessionRecord record = {0}; bool found = false;
    /* Bước 1: tra token và profile trong cùng snapshot, không tạo/gia hạn token. */
    code = session_lookup_valid_tx(services->db, token, now, &record, error);
    if (code == APP_OK) code = user_find_by_id_tx(services->db, record.user_id, &found, &out->user, error);
    if (code == APP_OK && !found) code = APP_INVALID_SESSION;
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) { database_rollback(services->db); free(event); resume_result_free(out); return auth_error(error, code); }
    /* Bước 2: map cũ mất quyền trước khi trả SESSION_REPLACED cho net. */
    out->session.expires_at = record.expires_at;
    code = finish_binding(services, context, &record, events, event, error);
    if (code != APP_OK) resume_result_free(out);
    return auth_error(error, code);
}

AppErrorCode auth_logout(ServiceContext *services, const RequestContext *context, int64_t now, AppError *error)
{
    if (!services || !context) return auth_error(error, APP_INVALID_STATE);
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return auth_error(error, code);
    User user = {0}; SessionRecord session = {0};
    code = require_authenticated_tx(services, context, now, &user, error);
    if (code == APP_OK) code = session_check_bound_tx(services->db, services->sessions, context->connection, now, &session, error);
    if (code == APP_OK) code = session_revoke_tx(services->db, session.id, now, error);
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) database_rollback(services->db);
    else session_detach_connection(services->sessions, context->connection);
    user_free(&user);
    return auth_error(error, code);
}

AppErrorCode auth_get_profile(ServiceContext *services, const RequestContext *context, int64_t now, User *out, AppError *error)
{ return require_authenticated(services, context, now, out, error); }

AppErrorCode auth_update_profile(ServiceContext *services, const RequestContext *context, StringView display_name,
    int64_t now, User *out, EventBatch *events, AppError *error)
{
    if (!services || !context || !out || !events || events->count || events->items) return auth_error(error, APP_INVALID_STATE);
    StringView name = {0}; AppErrorCode code = name_normalize(display_name, &name);
    if (code != APP_OK) return auth_error(error, code);
    code = database_begin_immediate(services->db);
    if (code != APP_OK) return auth_error(error, code);
    User current = {0}; bool found = false; DomainEvent *event = NULL;
    code = require_authenticated_tx(services, context, now, &current, error);
    if (code != APP_OK) goto done;
    bool changed = current.display_name.length != name.length || memcmp(current.display_name.data, name.data, name.length);
    /* Bước 1: chỉ tạo invalidation khi tên đổi và user đang sở hữu phòng. */
    if (changed) {
        sqlite3_stmt *stmt = NULL;
        int rc = sqlite3_prepare_v2(services->db, "SELECT 1 FROM exams WHERE mode='room' AND owner_id=?1 LIMIT 1", -1, &stmt, NULL);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, current.id);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) { event = calloc(1, sizeof *event); if (!event) code = APP_INTERNAL_ERROR; }
        else if (rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
        sqlite3_finalize(stmt);
    }
    if (code == APP_OK) code = user_update_display_name_tx(services->db, current.id, name, &found, out, error);
    if (code == APP_OK && !found) code = APP_INVALID_SESSION;
done:
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) { database_rollback(services->db); user_free(out); free(event); }
    else if (event) {
        /* Bước 2: bàn giao sự kiện sau commit; net gửi response trước event. */
        *event = (DomainEvent){ .audience = AUDIENCE_ALL_AUTHENTICATED, .payload.type = EVENT_ROOM_LIST_UPDATED };
        *events = (EventBatch){event, 1};
    }
    user_free(&current);
    return auth_error(error, code);
}
