#include "../exam/exam_internal.h"
#include "assets.h"
#include "permissions.h"
#include <string.h>

AppErrorCode asset_find_for_section_tx(ServiceContext *services, int64_t exam, int64_t user_id, int64_t section,
                                      StringView id, AssetAccess *out)
{
    if (!id.data || !id.length || id.length > NQ_MAX_FRAME_BYTES || !out) return APP_INVALID_PAYLOAD;
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(services->db,
        "SELECT json_extract(a.value,'$.kind'),json_extract(a.value,'$.storage_key'),"
        "json_extract(a.value,'$.media_type'),json_extract(a.value,'$.sha256'),json_extract(a.value,'$.byte_size') "
        "FROM attempt_groups g CROSS JOIN json_each(g.payload_json,'$.assets') a WHERE g.exam_id=?1 AND g.user_id=?4 "
        "AND (?2=0 OR g.section_position=?2) AND json_extract(a.value,'$.id')=?3 LIMIT 1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, exam);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, section);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 3, id.data, id.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, user_id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AssetAccess result = {0};
    AppErrorCode code = rc == SQLITE_DONE ? APP_ASSET_NOT_FOUND : exam_sql(rc);
    if (rc == SQLITE_ROW) {
        const char *kind = (const char *)sqlite3_column_text(stmt, 0);
        const char *key = (const char *)sqlite3_column_text(stmt, 1);
        const char *mime = (const char *)sqlite3_column_text(stmt, 2);
        const char *sha256 = (const char *)sqlite3_column_text(stmt, 3);
        result.metadata.byte_size = sqlite3_column_int64(stmt, 4);
        code = APP_INTERNAL_ERROR;
        if (kind && (!strcmp(kind,"image") || !strcmp(kind,"audio")) && sha256 &&
            sqlite3_column_bytes(stmt, 3) == 64 && result.metadata.byte_size > 0 &&
            result.metadata.byte_size <= NQ_MAX_SAFE_INTEGER &&
            exam_copy(&result.metadata.id, id.data, id.length) &&
            exam_copy(&result.storage_key, key, (size_t)sqlite3_column_bytes(stmt, 1)) &&
            exam_copy(&result.metadata.media_type, mime, (size_t)sqlite3_column_bytes(stmt, 2))) {
            result.metadata.kind = !strcmp(kind,"audio") ? ASSET_AUDIO : ASSET_IMAGE;
            memcpy(result.metadata.sha256, sha256, 64);
            code = APP_OK;
        }
    }
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else asset_access_free(&result);
    return code;
}

AppErrorCode asset_find_authorized_tx(ServiceContext *services, const RequestContext *context, int64_t exam,
                                      StringView id, int64_t now, AssetAccess *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    User user = {0};
    SectionWindow part = {0};
    AppErrorCode code = require_authenticated_tx(services, context, now, &user, NULL);
    if (code == APP_OK) code = exam_require_active_section_tx(services, user.id, exam, now, &part, NULL);
    if (code == APP_OK) code = asset_find_for_section_tx(services, exam, user.id, part.section.position, id, out);
    user_free(&user);
    return exam_error(error, code);
}
