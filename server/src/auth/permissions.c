/* T07 - Đinh Văn Phạm Việt: kiểm tra danh tính hiện tại, không tin payload. */
#include "auth_internal.h"

AppErrorCode require_authenticated_tx(ServiceContext *services, const RequestContext *context,
    int64_t now, User *out, AppError *error)
{
    if (!services || !context || !out || !services->sessions) return auth_error(error, APP_INVALID_STATE);
    if (!context->hello_complete) return auth_error(error, APP_HANDSHAKE_REQUIRED);
    if (!auth_tx(services->db)) return auth_error(error, APP_INVALID_STATE);
    bool bound = false; SessionRecord session = {0};
    AppErrorCode code = session_binding_lookup(services->sessions, context->connection, &bound, &session, error);
    if (code != APP_OK) return code;
    if (!bound) return auth_error(error, context->has_session ? APP_INVALID_SESSION : APP_AUTH_REQUIRED);
    code = session_check_bound_tx(services->db, services->sessions, context->connection, now, &session, error);
    bool found = false;
    if (code == APP_OK) code = user_find_by_id_tx(services->db, session.user_id, &found, out, error);
    return auth_error(error, code == APP_OK && !found ? APP_INVALID_SESSION : code);
}

AppErrorCode require_authenticated(ServiceContext *services, const RequestContext *context,
    int64_t now, User *out, AppError *error)
{
    if (!services || !out) return auth_error(error, APP_INVALID_STATE);
    AppErrorCode code = database_begin_read(services->db);
    if (code != APP_OK) return auth_error(error, code);
    code = require_authenticated_tx(services, context, now, out, error);
    if (code == APP_OK) code = database_commit(services->db);
    if (code != APP_OK) { database_rollback(services->db); user_free(out); }
    return auth_error(error, code);
}

AppErrorCode require_admin_tx(ServiceContext *services, const RequestContext *context,
    int64_t now, User *out, AppError *error)
{
    AppErrorCode code = require_authenticated_tx(services, context, now, out, error);
    if (code == APP_OK && out->role != ROLE_ADMIN) { user_free(out); code = APP_FORBIDDEN; }
    return auth_error(error, code);
}

/** Kiểm tra resource trước quyền; không có ngoại lệ cho role admin. */
static AppErrorCode require_resource(sqlite3 *db, int64_t user_id, int64_t exam_id, int kind, AppError *error)
{
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (user_id <= 0 || user_id > NQ_MAX_SAFE_INTEGER || exam_id <= 0 || exam_id > NQ_MAX_SAFE_INTEGER)
        return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT mode,owner_id,EXISTS(SELECT 1 FROM attempts WHERE exam_id=exams.id AND user_id=?1) FROM exams WHERE id=?2", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, user_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, exam_id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode missing = kind == 2 ? APP_EXAM_NOT_FOUND : APP_ROOM_NOT_FOUND;
    AppErrorCode code = missing;
    if (rc == SQLITE_ROW) {
        const char *mode = (const char *)sqlite3_column_text(stmt, 0);
        if (kind != 2 && (!mode || strcmp(mode, "room"))) code = missing;
        else code = (kind == 1 ? sqlite3_column_int64(stmt, 1) == user_id : sqlite3_column_int(stmt, 2) != 0) ? APP_OK : APP_FORBIDDEN;
    } else if (rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    return auth_error(error, code);
}

AppErrorCode require_room_member_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error)
{ return require_resource(db, user_id, exam_id, 0, error); }
AppErrorCode require_room_owner_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error)
{ return require_resource(db, user_id, exam_id, 1, error); }
AppErrorCode require_attempt_owner_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error)
{ return require_resource(db, user_id, exam_id, 2, error); }
