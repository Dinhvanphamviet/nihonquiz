#include "room_internal.h"
#include <stdlib.h>

const char *const room_status_names[] = {"waiting", "running", "finished"};

static bool room_tx(sqlite3 *db)
{ return db && !sqlite3_get_autocommit(db); }

static bool page_valid(Pagination page)
{ return page.limit >= 1 && page.limit <= 100 && page.offset >= 0 && page.offset <= NQ_MAX_SAFE_INTEGER; }

static AppErrorCode copy_column(sqlite3_stmt *stmt, int column, OwnedString *out)
{
    const char *text = (const char *)sqlite3_column_text(stmt, column);
    return exam_copy(out, text, (size_t)sqlite3_column_bytes(stmt, column)) ? APP_OK : APP_INTERNAL_ERROR;
}

static int bind_optional(sqlite3_stmt *stmt, int index, NullableInt value)
{ return value.has_value ? sqlite3_bind_int64(stmt, index, value.value) : sqlite3_bind_null(stmt, index); }

static AppErrorCode insert_quotas(sqlite3 *db, int64_t id, const ExamConfig *config)
{
    if (!config->type_quota_count) return APP_OK;
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "INSERT INTO exam_type_quotas(exam_id,question_type,difficulty,quantity) "
                                   "VALUES(?1,?2,?3,?4)", -1, &stmt, NULL);
    for (size_t i = 0; rc == SQLITE_OK && i < config->type_quota_count; ++i) {
        const TypeQuota *quota = &config->type_quotas[i];
        rc = sqlite3_bind_int64(stmt, 1, id);
        if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 2, question_type_string(quota->question_type), -1, SQLITE_STATIC);
        if (rc == SQLITE_OK) rc = bind_optional(stmt, 3, quota->difficulty);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, quota->quantity);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) rc = sqlite3_reset(stmt);
    }
    sqlite3_finalize(stmt);
    return exam_sql(rc);
}

AppErrorCode room_insert_tx(sqlite3 *db, int64_t owner, StringView code, const ExamConfig *config,
                            int64_t *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!out || !config || !code.data || !code.length || (unsigned)config->jlpt_level > LEVEL_N5 ||
        !config->duration_seconds.has_value || (config->type_quota_count && !config->type_quotas))
        return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "INSERT INTO exams(mode,owner_id,room_code,topic_id,exam_format,jlpt_level,"
        "selection_mode,easy_count,level_2_count,medium_count,level_4_count,hard_count,duration_seconds) "
        "VALUES('room',?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12)", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, owner);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 2, code.data, code.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = bind_optional(stmt, 3, config->topic_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 4, config->exam_format == FORMAT_JLPT ? "jlpt" : "custom", -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 5, exam_levels[config->jlpt_level], -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 6, config->selection_mode == SELECT_BY_TYPE ? "by_type" : "total", -1, SQLITE_STATIC);
    for (int i = 0; rc == SQLITE_OK && i < 5; ++i) rc = sqlite3_bind_int64(stmt, 7 + i, config->difficulty_quotas[i]);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 12, config->duration_seconds.value);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    const bool collision = (rc & 0xff) == SQLITE_CONSTRAINT && sqlite3_extended_errcode(db) == SQLITE_CONSTRAINT_UNIQUE;
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return exam_error(error, collision ? APP_INVALID_STATE : exam_sql(rc));
    int64_t id = sqlite3_last_insert_rowid(db);
    AppErrorCode result = insert_quotas(db, id, config);
    if (result == APP_OK) *out = id;
    return exam_error(error, result);
}

AppErrorCode room_find_by_code_tx(sqlite3 *db, StringView code, int64_t *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!out || !code.data || !code.length) return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT id FROM exams WHERE mode='room' AND room_code=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 1, code.data, code.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) *out = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    return exam_error(error, rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_ROOM_NOT_FOUND : exam_sql(rc));
}

#define SUMMARY_COLUMNS "exam_id,room_code,owner_id,owner_name,status,member_count,question_count," \
                        "duration_seconds,deadline_at,exam_format,jlpt_level,selection_mode"
static AppErrorCode summary_row(sqlite3_stmt *stmt, void *out)
{
    RoomSummary *room = out;
    const int status = exam_enum((const char *)sqlite3_column_text(stmt, 4), room_status_names, 3);
    const int level = exam_enum((const char *)sqlite3_column_text(stmt, 10), exam_levels, 6);
    if (status < 0) return APP_INTERNAL_ERROR;
    *room = (RoomSummary){
        .exam_id = sqlite3_column_int64(stmt, 0), .owner_id = sqlite3_column_int64(stmt, 2),
        .status = (ExamStatus)status, .member_count = sqlite3_column_int64(stmt, 5),
        .question_count = exam_nullable(stmt, 6), .duration_seconds = sqlite3_column_int64(stmt, 7),
        .deadline_at = exam_nullable(stmt, 8), .jlpt_level = level < 0 ? LEVEL_NONE : (JlptLevel)level,
        .exam_format = sqlite3_column_text(stmt, 9)[0] == 'j' ? FORMAT_JLPT : FORMAT_CUSTOM,
        .selection_mode = sqlite3_column_text(stmt, 11)[0] == 'b' ? SELECT_BY_TYPE : SELECT_TOTAL
    };
    AppErrorCode code = copy_column(stmt, 1, &room->room_code);
    if (code == APP_OK) code = copy_column(stmt, 3, &room->owner_name);
    return code;
}

AppErrorCode room_summary_load_tx(sqlite3 *db, int64_t id, RoomSummary *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT " SUMMARY_COLUMNS " FROM room_list WHERE exam_id=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    RoomSummary result = {0};
    AppErrorCode code = rc == SQLITE_ROW ? summary_row(stmt, &result)
        : rc == SQLITE_DONE ? APP_ROOM_NOT_FOUND : exam_sql(rc);
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else room_summary_free(&result);
    return exam_error(error, code);
}

typedef AppErrorCode (*ReadRow)(sqlite3_stmt *, void *);

static AppErrorCode read_page(sqlite3_stmt *stmt, int rc, Pagination page, void *items, size_t item_size,
                              ReadRow read, size_t *count, bool *more)
{
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, page.limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, page.offset);
    if (rc != SQLITE_OK) return exam_sql(rc);
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (*count == (size_t)page.limit) {
            *more = true;
            return APP_OK;
        }
        AppErrorCode code = read(stmt, (unsigned char *)items + (*count)++ * item_size);
        if (code != APP_OK) return code;
    }
    return exam_sql(rc);
}

AppErrorCode room_list_tx(sqlite3 *db, const RoomFilter *filter, RoomPage *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!filter || !out || !page_valid(filter->page) ||
        (filter->has_status && (unsigned)filter->status > STATUS_FINISHED)) return exam_error(error, APP_INVALID_PAYLOAD);
    RoomPage result = {.page = filter->page, .items = calloc((size_t)filter->page.limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(db, "SELECT " SUMMARY_COLUMNS " FROM room_list "
        "WHERE ?1 IS NULL OR status=?1 ORDER BY exam_id DESC LIMIT ?2 OFFSET ?3", -1, &stmt, NULL) : SQLITE_NOMEM;
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, filter->has_status ? room_status_names[filter->status] : NULL, -1, SQLITE_STATIC);
    AppErrorCode code = read_page(stmt, rc, result.page, result.items, sizeof *result.items,
                                  summary_row, &result.count, &result.has_more);
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else room_page_free(&result);
    return exam_error(error, code);
}

static AppErrorCode member_row(sqlite3_stmt *stmt, void *out)
{
    Member *item = out;
    *item = (Member){.user_id=sqlite3_column_int64(stmt, 0),.is_owner=sqlite3_column_int(stmt, 2)!=0,
        .joined_at=sqlite3_column_int64(stmt, 3),.submitted_at=exam_nullable(stmt, 4)};
    return copy_column(stmt, 1, &item->display_name);
}

AppErrorCode room_members_page_tx(sqlite3 *db, const RoomPageInput *in, MemberPage *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!in || !out || !page_valid(in->page)) return exam_error(error, APP_INVALID_PAYLOAD);
    MemberPage result = {.page = in->page, .items = calloc((size_t)in->page.limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(db, "SELECT a.user_id,u.display_name,a.user_id=e.owner_id,a.joined_at,a.submitted_at "
        "FROM attempts a JOIN users u ON u.id=a.user_id JOIN exams e ON e.id=a.exam_id "
        "WHERE a.exam_id=?1 AND e.mode='room' ORDER BY a.user_id LIMIT ?2 OFFSET ?3", -1, &stmt, NULL) : SQLITE_NOMEM;
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, in->exam_id);
    AppErrorCode code = read_page(stmt, rc, result.page, result.items, sizeof *result.items,
                                  member_row, &result.count, &result.has_more);
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else member_page_free(&result);
    return exam_error(error, code);
}

static AppErrorCode membership_write(sqlite3 *db, const char *query, int64_t id, int64_t user, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, query, -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return exam_error(error, exam_sql(rc));
}

AppErrorCode room_member_insert_tx(sqlite3 *db, int64_t id, int64_t user, AppError *error)
{
    return membership_write(db, "INSERT INTO attempts(exam_id,user_id) "
        "SELECT id,?2 FROM exams WHERE id=?1 AND mode='room' AND started_at IS NULL "
        "ON CONFLICT(exam_id,user_id) DO NOTHING", id, user, error);
}

AppErrorCode room_member_delete_tx(sqlite3 *db, int64_t id, int64_t user, AppError *error)
{
    return membership_write(db, "DELETE FROM attempts WHERE exam_id=?1 AND user_id=?2 AND EXISTS("
        "SELECT 1 FROM exams WHERE id=?1 AND mode='room' AND started_at IS NULL AND owner_id<>?2)", id, user, error);
}

static AppErrorCode result_row(sqlite3_stmt *stmt, void *out)
{
    RoomResult *item = out;
    int reason = exam_enum((const char *)sqlite3_column_text(stmt, 5), exam_submit_reasons, 4);
    if (reason < SUBMIT_MANUAL) return APP_INTERNAL_ERROR;
    item->result = (Result){.exam_id=sqlite3_column_int64(stmt, 0),.user_id=sqlite3_column_int64(stmt, 1),
        .mode=MODE_ROOM,.started_at=sqlite3_column_int64(stmt, 3),.submitted_at=sqlite3_column_int64(stmt, 4),
        .submit_reason=(SubmitReason)reason,.correct_count=sqlite3_column_int64(stmt, 6),
        .question_count=sqlite3_column_int64(stmt, 7)};
    AppErrorCode code = copy_column(stmt, 2, &item->result.room_code);
    if (code == APP_OK) code = copy_column(stmt, 8, &item->display_name);
    return code;
}

AppErrorCode room_results_page_tx(sqlite3 *db, const RoomPageInput *in, RoomResultPage *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!in || !out || !page_valid(in->page)) return exam_error(error, APP_INVALID_PAYLOAD);
    RoomSummary room = {0};
    AppErrorCode code = room_summary_load_tx(db, in->exam_id, &room, NULL);
    if (code == APP_OK && room.status != STATUS_FINISHED) code = APP_RESULTS_NOT_READY;
    if (code == APP_OK && !room.question_count.has_value) code = APP_INTERNAL_ERROR;
    int64_t question_count = room.question_count.value;
    room_summary_free(&room);
    if (code != APP_OK) return exam_error(error, code);
    RoomResultPage result = {.exam_id=in->exam_id, .question_count=question_count, .page=in->page,
        .items=calloc((size_t)in->page.limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(db, "SELECT exam_id,user_id,room_code,started_at,submitted_at,submit_reason,"
        "correct_count,question_count,display_name FROM room_results WHERE exam_id=?1 ORDER BY user_id LIMIT ?2 OFFSET ?3",
        -1, &stmt, NULL) : SQLITE_NOMEM;
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, in->exam_id);
    code = read_page(stmt, rc, result.page, result.items, sizeof *result.items,
                     result_row, &result.count, &result.has_more);
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else room_result_page_free(&result);
    return exam_error(error, code);
}
