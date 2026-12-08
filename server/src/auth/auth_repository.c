/* T07 - Đinh Văn Phạm Việt: truy vấn tài khoản bằng statement có bind. */
#include "auth_internal.h"

/** Đọc profile công khai từ bốn cột đầu; lỗi giải phóng kết quả dở. */
static AppErrorCode read_user(sqlite3_stmt *stmt, User *out)
{
    out->id = sqlite3_column_int64(stmt, 0);
    const char *role = (const char *)sqlite3_column_text(stmt, 3);
    AppErrorCode code = out->id > 0 && out->id <= NQ_MAX_SAFE_INTEGER && role
        && (!strcmp(role, "user") || !strcmp(role, "admin")) ? APP_OK : APP_INTERNAL_ERROR;
    if (code == APP_OK) out->role = !strcmp(role, "admin") ? ROLE_ADMIN : ROLE_USER;
    if (code == APP_OK) code = auth_column(stmt, 1, &out->username);
    if (code == APP_OK) code = auth_column(stmt, 2, &out->display_name);
    if (code != APP_OK) user_free(out);
    return code;
}

AppErrorCode user_insert_tx(sqlite3 *db, StringView username, StringView name,
    StringView hash, User *out, AppError *error)
{
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!out || username.length > NQ_USERNAME_MAX_BYTES || name.length > NQ_DISPLAY_NAME_MAX_BYTES || hash.length > 1024
        || !auth_text(username) || !auth_text(name) || !auth_text(hash))
        return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "INSERT INTO users(username,display_name,password_hash,role) VALUES(?1,?2,?3,'user')", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, username.data, (int)username.length, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 2, name.data, (int)name.length, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 3, hash.data, (int)hash.length, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    int extended = sqlite3_extended_errcode(db);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return auth_error(error, extended == SQLITE_CONSTRAINT_UNIQUE ? APP_USERNAME_TAKEN : database_sqlite_error_code(rc));
    bool found = false;
    AppErrorCode code = user_find_by_id_tx(db, sqlite3_last_insert_rowid(db), &found, out, error);
    return auth_error(error, code == APP_OK && !found ? APP_INTERNAL_ERROR : code);
}

AppErrorCode user_find_by_username_tx(sqlite3 *db, StringView username, bool *found, UserAuthRecord *out, AppError *error)
{
    if (found) *found = false;
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!found || !out || username.length > NQ_USERNAME_MAX_BYTES || !auth_text(username)) return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT id,username,display_name,role,password_hash FROM users WHERE username=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, username.data, (int)username.length, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = APP_OK;
    if (rc == SQLITE_ROW) {
        code = read_user(stmt, &out->user);
        if (code == APP_OK) code = auth_column(stmt, 4, &out->password_hash);
        if (code == APP_OK) *found = true;
    } else if (rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    if (code != APP_OK) user_auth_record_free(out);
    return auth_error(error, code);
}

AppErrorCode user_find_by_id_tx(sqlite3 *db, int64_t id, bool *found, User *out, AppError *error)
{
    if (found) *found = false;
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!out || !found || id <= 0 || id > NQ_MAX_SAFE_INTEGER) return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT id,username,display_name,role FROM users WHERE id=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = APP_OK;
    if (rc == SQLITE_ROW) { code = read_user(stmt, out); if (code == APP_OK) *found = true; }
    else if (rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    return auth_error(error, code);
}

AppErrorCode user_update_display_name_tx(sqlite3 *db, int64_t id, StringView name, bool *found, User *out, AppError *error)
{
    if (found) *found = false;
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!found || !out || id <= 0 || id > NQ_MAX_SAFE_INTEGER || name.length > NQ_DISPLAY_NAME_MAX_BYTES || !auth_text(name))
        return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "UPDATE users SET display_name=?1 WHERE id=?2", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, name.data, (int)name.length, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return auth_error(error, database_sqlite_error_code(rc));
    return user_find_by_id_tx(db, id, found, out, error);
}
