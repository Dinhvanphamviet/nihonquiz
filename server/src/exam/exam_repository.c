#include "exam_internal.h"
#include <stdlib.h>
#include <string.h>

const char *const exam_levels[] = {NULL, "N1", "N2", "N3", "N4", "N5"};
const char *const exam_section_codes[] = {"custom","knowledge_reading","vocabulary","grammar_reading","listening"};
const char *const exam_submit_reasons[] = {NULL, "manual", "timeout", "room_closed"};

AppErrorCode exam_error(AppError *error, AppErrorCode code)
{ app_error_set(error, code); return code; }

AppErrorCode exam_sql(int rc)
{ return rc == SQLITE_DONE ? APP_OK : database_sqlite_error_code(rc); }

bool exam_has_tx(const ServiceContext *services)
{ return services && services->db && !sqlite3_get_autocommit(services->db); }

int exam_enum(const char *text, const char *const *names, size_t count)
{
    if (text)
        for (size_t i = 0; i < count; ++i)
            if (names[i] && strcmp(names[i], text) == 0) return (int)i;
    return -1;
}

QuestionType exam_type(const char *name)
{
    if (name)
        for (QuestionType type = QUESTION_KANJI_READING; type <= QUESTION_LISTENING_INTEGRATED; ++type)
            if (strcmp(name, question_type_string(type)) == 0) return type;
    return QUESTION_TYPE_NONE;
}

bool exam_copy(OwnedString *out, const char *text, size_t length)
{
    if (!text) return false;
    char *value = malloc(length + 1);
    if (!value) return false;
    memcpy(value, text, length);
    value[length] = '\0';
    *out = (OwnedString){value, length};
    return true;
}

NullableInt exam_nullable(sqlite3_stmt *stmt, int column)
{ return (NullableInt){sqlite3_column_type(stmt, column) != SQLITE_NULL, sqlite3_column_int64(stmt, column)}; }

static const char *column_text(sqlite3_stmt *stmt, int column)
{ return (const char *)sqlite3_column_text(stmt, column); }

static bool optional_text(sqlite3_stmt *stmt, int column, OwnedString *out)
{
    if (sqlite3_column_type(stmt, column) == SQLITE_NULL) return true;
    const char *text = column_text(stmt, column);
    return exam_copy(out, text, (size_t)sqlite3_column_bytes(stmt, column));
}

static int bound_query(sqlite3 *db, const char *sql, int64_t id, sqlite3_stmt **stmt)
{
    int rc = sqlite3_prepare_v2(db, sql, -1, stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*stmt, 1, id);
    return rc;
}

static AppErrorCode load_quotas(sqlite3 *db, int64_t id, ExamConfig *config)
{
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(db, "SELECT question_type,difficulty,quantity FROM exam_type_quotas "
                            "WHERE exam_id=?1 ORDER BY question_type,difficulty", id, &stmt);
    const size_t capacity = QUESTION_LISTENING_INTEGRATED * 6u;
    if (rc == SQLITE_OK) {
        config->type_quotas = calloc(capacity, sizeof *config->type_quotas);
        if (!config->type_quotas) rc = SQLITE_NOMEM;
    }
    if (rc == SQLITE_OK)
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            QuestionType type = exam_type(column_text(stmt, 0));
            if (!type || config->type_quota_count == capacity) { rc = SQLITE_ERROR; break; }
            config->type_quotas[config->type_quota_count++] = (TypeQuota){
                type, exam_nullable(stmt, 1), sqlite3_column_int64(stmt, 2)};
        }
    sqlite3_finalize(stmt);
    return exam_sql(rc);
}

AppErrorCode exam_find_tx(ServiceContext *services, int64_t id, ExamRecord *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!out || id <= 0 || id > NQ_MAX_SAFE_INTEGER) return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(services->db, "SELECT owner_id,mode,room_code,exam_format,selection_mode,topic_id,jlpt_level,"
        "duration_seconds,easy_count,level_2_count,medium_count,level_4_count,hard_count,question_count,"
        "created_at,started_at,deadline_at,closed_at FROM exams WHERE id=?1", id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    ExamRecord result = { .exam_id = id };
    AppErrorCode code = rc == SQLITE_DONE ? APP_EXAM_NOT_FOUND : exam_sql(rc);
    if (rc == SQLITE_ROW) {
        code = APP_OK;
        result.owner_id = sqlite3_column_int64(stmt, 0);
        result.mode = strcmp(column_text(stmt, 1), "room") == 0 ? MODE_ROOM : MODE_PRACTICE;
        if (!optional_text(stmt, 2, &result.room_code)) code = APP_INTERNAL_ERROR;
        result.config.exam_format = strcmp(column_text(stmt, 3), "jlpt") == 0 ? FORMAT_JLPT : FORMAT_CUSTOM;
        result.config.selection_mode = strcmp(column_text(stmt, 4), "by_type") == 0 ? SELECT_BY_TYPE : SELECT_TOTAL;
        result.config.topic_id = exam_nullable(stmt, 5);
        int level = exam_enum(column_text(stmt, 6), exam_levels, 6);
        result.config.jlpt_level = level < 0 ? LEVEL_NONE : (JlptLevel)level;
        result.config.duration_seconds = exam_nullable(stmt, 7);
        for (size_t i = 0; i < 5; ++i) result.config.difficulty_quotas[i] = sqlite3_column_int64(stmt, 8 + (int)i);
        result.question_count = exam_nullable(stmt, 13);
        result.created_at = sqlite3_column_int64(stmt, 14);
        result.started_at = exam_nullable(stmt, 15);
        result.deadline_at = exam_nullable(stmt, 16);
        result.closed_at = exam_nullable(stmt, 17);
        result.status = result.closed_at.has_value ? STATUS_FINISHED : result.started_at.has_value ? STATUS_RUNNING : STATUS_WAITING;
    }
    sqlite3_finalize(stmt);
    if (code == APP_OK && result.config.selection_mode == SELECT_BY_TYPE)
        code = load_quotas(services->db, id, &result.config);
    if (code == APP_OK) *out = result;
    else exam_record_free(&result);
    return exam_error(error, code);
}

AppErrorCode attempt_find_tx(ServiceContext *services, int64_t exam_id, int64_t user_id,
                             AttemptRecord *out, AppError *error)
{
    if (!exam_has_tx(services) || !out) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(services->db, "SELECT joined_at,submitted_at,submit_reason,answers_revision,"
        "(SELECT count(*) FROM answers WHERE exam_id=?1 AND user_id=?2) FROM attempts WHERE exam_id=?1 AND user_id=?2", exam_id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user_id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        int reason = exam_enum(column_text(stmt, 2), exam_submit_reasons, 4);
        *out = (AttemptRecord){ .exam_id = exam_id, .user_id = user_id, .state = {
            .joined_at = sqlite3_column_int64(stmt, 0), .submitted_at = exam_nullable(stmt, 1),
            .submit_reason = reason < 0 ? SUBMIT_NONE : (SubmitReason)reason,
            .answers_revision = sqlite3_column_int64(stmt, 3), .answer_count = sqlite3_column_int64(stmt, 4)} };
    }
    sqlite3_finalize(stmt);
    return exam_error(error, rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_FORBIDDEN : exam_sql(rc));
}

AppErrorCode exam_sections_load_tx(ServiceContext *services, int64_t id, SectionList *out, AppError *error)
{
    if (!exam_has_tx(services) || !out) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(services->db, "SELECT position,section_code,duration_seconds,start_offset_seconds "
        "FROM exam_section_payload WHERE exam_id=?1 ORDER BY position", id, &stmt);
    SectionList result = { .items = calloc(3, sizeof *result.items) };
    if (!result.items && rc == SQLITE_OK) rc = SQLITE_NOMEM;
    if (rc == SQLITE_OK)
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            int section = exam_enum(column_text(stmt, 1), exam_section_codes, 5);
            if (section < 0 || result.count == 3) { rc = SQLITE_ERROR; break; }
            result.items[result.count++] = (Section){sqlite3_column_int64(stmt, 0), (SectionCode)section,
                sqlite3_column_int64(stmt, 2), sqlite3_column_int64(stmt, 3)};
        }
    sqlite3_finalize(stmt);
    AppErrorCode code = exam_sql(rc);
    if (code == APP_OK) *out = result;
    else section_list_free(&result);
    return exam_error(error, code);
}

AppErrorCode exam_answer_target_tx(ServiceContext *services, int64_t id, int64_t user_id, int64_t section,
                                   int64_t position, NullableInt option)
{
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(services->db, "SELECT section_position, EXISTS(SELECT 1 FROM json_each(options_json) "
        "WHERE json_extract(value,'$.position')=?3) FROM attempt_questions WHERE exam_id=?1 AND user_id=?4 AND position=?2", id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, position);
    if (rc == SQLITE_OK && option.has_value) rc = sqlite3_bind_int64(stmt, 3, option.value);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, user_id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_DONE ? APP_QUESTION_NOT_FOUND : exam_sql(rc);
    if (rc == SQLITE_ROW) {
        code = APP_OK;
        if (sqlite3_column_int64(stmt, 0) != section) code = APP_SECTION_NOT_ACTIVE;
        else if (option.has_value && !sqlite3_column_int(stmt, 1)) code = APP_INVALID_OPTION;
    }
    sqlite3_finalize(stmt);
    return code;
}

static AppErrorCode mutate_answer(ServiceContext *services, int64_t user, int64_t id,
                                  int64_t position, NullableInt option, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(services->db, option.has_value
        ? "INSERT INTO answers VALUES(?1,?2,?3,?4) ON CONFLICT(exam_id,user_id,position) "
          "DO UPDATE SET selected_option_position=excluded.selected_option_position "
          "WHERE selected_option_position<>excluded.selected_option_position"
        : "DELETE FROM answers WHERE exam_id=?1 AND user_id=?2 AND position=?3", id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, position);
    if (rc == SQLITE_OK && option.has_value) rc = sqlite3_bind_int64(stmt, 4, option.value);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return exam_error(error, exam_sql(rc));
}

AppErrorCode answer_upsert_tx(ServiceContext *services, int64_t user, const AnswerUpdateInput *in, AppError *error)
{
    if (!in) return exam_error(error, APP_INVALID_PAYLOAD);
    return mutate_answer(services, user, in->exam_id, in->position, (NullableInt){true, in->selected_option_position}, error);
}

AppErrorCode answer_delete_tx(ServiceContext *services, int64_t user, const AnswerClearInput *in, AppError *error)
{
    if (!in) return exam_error(error, APP_INVALID_PAYLOAD);
    return mutate_answer(services, user, in->exam_id, in->position, (NullableInt){0}, error);
}

AppErrorCode attempt_submit_tx(ServiceContext *services, int64_t id, int64_t user,
                                SubmitReason reason, int64_t at, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (reason <= SUBMIT_NONE || reason > SUBMIT_ROOM_CLOSED) return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(services->db, "UPDATE attempts SET submitted_at=?3,submit_reason=?4 "
        "WHERE exam_id=?1 AND user_id=?2 AND submitted_at IS NULL", id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, at);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 4, exam_submit_reasons[reason], -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return exam_error(error, rc == SQLITE_DONE && !sqlite3_changes(services->db) ? APP_ATTEMPT_SUBMITTED : exam_sql(rc));
}

AppErrorCode attempt_result_load_tx(ServiceContext *services, int64_t id, int64_t user, Result *out, AppError *error)
{
    if (!exam_has_tx(services) || !out) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(services->db, "SELECT mode,room_code,started_at,submitted_at,submit_reason,correct_count,question_count "
        "FROM attempt_history WHERE exam_id=?1 AND user_id=?2", id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_DONE ? APP_INVALID_STATE : exam_sql(rc);
    if (rc == SQLITE_ROW) {
        Result result = {.exam_id=id,.user_id=user,
            .mode=strcmp(column_text(stmt, 0), "room") == 0 ? MODE_ROOM : MODE_PRACTICE,
            .started_at=sqlite3_column_int64(stmt, 2),.submitted_at=sqlite3_column_int64(stmt, 3),
            .submit_reason=(SubmitReason)exam_enum(column_text(stmt, 4), exam_submit_reasons, 4),
            .correct_count=sqlite3_column_int64(stmt, 5),.question_count=sqlite3_column_int64(stmt, 6)};
        code = optional_text(stmt, 1, &result.room_code) ? APP_OK : APP_INTERNAL_ERROR;
        if (code == APP_OK) *out = result;
    }
    sqlite3_finalize(stmt);
    return exam_error(error, code);
}

AppErrorCode exam_close_tx(ServiceContext *services, int64_t id, int64_t closed_at, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    int rc = bound_query(services->db, "UPDATE exams SET closed_at=?2 WHERE id=?1 AND started_at IS NOT NULL "
                                     "AND closed_at IS NULL", id, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, closed_at);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return exam_error(error, rc == SQLITE_DONE && !sqlite3_changes(services->db) ? APP_INVALID_STATE : exam_sql(rc));
}
