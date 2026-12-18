#include "exam_internal.h"
#include "exam_plan.h"
#include <stdlib.h>

AppErrorCode exam_add_event(EventBatch *batch, DomainEvent event)
{
    if (batch->count >= SIZE_MAX / sizeof event - 1) return APP_INTERNAL_ERROR;
    DomainEvent *items = realloc(batch->items, (batch->count + 1) * sizeof *items);
    if (!items) return APP_INTERNAL_ERROR;
    batch->items = items;
    batch->items[batch->count++] = event;
    return APP_OK;
}

static AppErrorCode add_close_events(const ExamRecord *exam, int64_t at, CloseReason reason, EventBatch *out)
{
    DomainEvent event = {
        .audience = exam->mode == MODE_ROOM ? AUDIENCE_ROOM_MEMBERS : AUDIENCE_USER,
        .target_id = exam->mode == MODE_ROOM ? exam->exam_id : exam->owner_id,
        .payload = {.type = EVENT_EXAM_CLOSED, .data.exam_closed = {exam->exam_id, at, reason}}
    };
    AppErrorCode code = exam_add_event(out, event);
    if (code == APP_OK && exam->mode == MODE_ROOM)
        code = exam_add_event(out, (DomainEvent){.audience = AUDIENCE_ALL_AUTHENTICATED,
                                               .payload.type = EVENT_ROOM_LIST_UPDATED});
    return code;
}

AppErrorCode exam_emit_practice_closed(const ExamRecord *exam, int64_t at, EventBatch *out)
{ return add_close_events(exam, at, CLOSE_PRACTICE_SUBMITTED, out); }

AppErrorCode exam_emit_result_tx(ServiceContext *services, int64_t id, int64_t user, EventBatch *out)
{
    DomainEvent event = {.audience = AUDIENCE_USER, .target_id = user, .payload.type = EVENT_ATTEMPT_SUBMITTED};
    Result *result = &event.payload.data.attempt_submitted;
    AppErrorCode code = attempt_result_load_tx(services, id, user, result, NULL);
    if (code == APP_OK) code = exam_add_event(out, event);
    if (code != APP_OK) result_free(result);
    return code;
}

AppErrorCode exam_close_with_events_tx(ServiceContext *services, const ExamRecord *exam, int64_t at,
                                           CloseReason reason, EventBatch *out)
{
    if (!exam_has_tx(services)) return APP_INVALID_STATE;
    if (!exam || !out) return APP_INVALID_PAYLOAD;
    const int64_t id = exam->exam_id;
    AppErrorCode code = APP_OK;
    /* Giữ ID người chưa nộp trước khi trigger hoàn tất các lượt còn mở. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(services->db, "SELECT user_id FROM attempts WHERE exam_id=?1 "
                                              "AND submitted_at IS NULL ORDER BY user_id", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    size_t first = out->count;
    if (rc == SQLITE_OK)
        while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW)
            code = exam_add_event(out, (DomainEvent){
                .audience = AUDIENCE_USER, .target_id = sqlite3_column_int64(stmt, 0),
                .payload.type = EVENT_ATTEMPT_SUBMITTED});
    sqlite3_finalize(stmt);
    if (code == APP_OK) code = exam_sql(rc);
    if (code == APP_OK) code = exam_close_tx(services, id, at, NULL);
    for (size_t i = first; code == APP_OK && i < out->count; ++i)
        code = attempt_result_load_tx(services, id, out->items[i].target_id,
                                      &out->items[i].payload.data.attempt_submitted, NULL);
    if (code == APP_OK) code = add_close_events(exam, at, reason, out);
    if (code != APP_OK) {
        for (size_t i = first; i < out->count; ++i)
            if (out->items[i].payload.type == EVENT_ATTEMPT_SUBMITTED)
                result_free(&out->items[i].payload.data.attempt_submitted);
        out->count = first;
    }
    return code;
}

AppErrorCode exam_finalize_due_tx(ServiceContext *services, int64_t id, int64_t now, EventBatch *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!out || now < 0 || now > NQ_MAX_SAFE_INTEGER) return exam_error(error, APP_INVALID_PAYLOAD);
    ExamRecord exam = {0};
    AppErrorCode code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK && exam.status == STATUS_RUNNING && exam.deadline_at.has_value && now >= exam.deadline_at.value)
        code = exam_close_with_events_tx(services, &exam, exam.deadline_at.value, CLOSE_TIMEOUT, out);
    exam_record_free(&exam);
    return exam_error(error, code);
}

static AppErrorCode draft_groups_fit(ServiceContext *services, int64_t id)
{
    sqlite3_stmt *stmt = NULL;
    const char *query = "SELECT g.position,g.payload_json,s.position,s.section_code,s.duration_seconds,"
        "coalesce((SELECT sum(x.duration_seconds) FROM exam_sections x WHERE x.exam_id=s.exam_id "
        "AND x.position<s.position),0) FROM exam_groups g JOIN exam_sections s ON s.exam_id=g.exam_id "
        "AND s.position=g.section_position WHERE g.exam_id=?1";
    int rc = sqlite3_prepare_v2(services->db, query, -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    AppErrorCode code = APP_OK;
    if (rc == SQLITE_OK)
        while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            int section = exam_enum((const char *)sqlite3_column_text(stmt, 3), exam_section_codes, 5);
            if (section < 0) { code = APP_INTERNAL_ERROR; break; }
            Section part = {sqlite3_column_int64(stmt, 2), (SectionCode)section,
                            sqlite3_column_int64(stmt, 4), sqlite3_column_int64(stmt, 5)};
            const char *payload = (const char *)sqlite3_column_text(stmt, 1);
            code = exam_plan_group_fits((StringView){payload, (size_t)sqlite3_column_bytes(stmt, 1)},
                                        sqlite3_column_int64(stmt, 0), &part);
        }
    sqlite3_finalize(stmt);
    return code == APP_OK ? exam_sql(rc) : code;
}

AppErrorCode exam_start_tx(ServiceContext *services, int64_t id, int64_t now, EventBatch *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!out || now < 0 || now > NQ_MAX_SAFE_INTEGER) return exam_error(error, APP_INVALID_PAYLOAD);
    ExamRecord exam = {0};
    AppErrorCode code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK && (exam.status != STATUS_WAITING || now < exam.created_at ||
                          exam.config.duration_seconds.value > NQ_MAX_SAFE_INTEGER - now))
        code = APP_INVALID_STATE;
    sqlite3_stmt *stmt = NULL;
    int rc = SQLITE_OK;
    if (code == APP_OK) code = draft_groups_fit(services, id);
    if (code == APP_OK) {
        rc = sqlite3_prepare_v2(services->db, "UPDATE exams SET started_at=?2 WHERE id=?1", -1, &stmt, NULL);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, now);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        code = (rc & 0xff) == SQLITE_CONSTRAINT ? APP_INVALID_STATE : exam_sql(rc);
    }
    if (code == APP_OK && exam.mode == MODE_ROOM) {
        code = exam_add_event(out, (DomainEvent){.audience = AUDIENCE_ROOM_MEMBERS,.target_id=id,
            .payload = {.type=EVENT_EXAM_STARTED,.data.exam_started={id, now, now+exam.config.duration_seconds.value}}});
        if (code == APP_OK)
            code = exam_add_event(out, (DomainEvent){.audience=AUDIENCE_ALL_AUTHENTICATED,.payload.type=EVENT_ROOM_LIST_UPDATED});
    }
    exam_record_free(&exam);
    return exam_error(error, code);
}

static AppErrorCode sections_changed(ServiceContext *services, int64_t now, int64_t previous, EventBatch *out)
{
    const char *sql = "SELECT e.id,a.user_id,s.position,e.started_at+s.start_offset_seconds,"
        "e.started_at+s.start_offset_seconds+s.duration_seconds FROM exams e "
        "JOIN exam_section_payload s ON s.exam_id=e.id JOIN attempts a ON a.exam_id=e.id "
        "WHERE e.closed_at IS NULL AND e.deadline_at>?1 AND a.submitted_at IS NULL AND s.position>1 "
        "AND e.started_at+s.start_offset_seconds>?2 AND e.started_at+s.start_offset_seconds<=?1 "
        "AND ?1<e.started_at+s.start_offset_seconds+s.duration_seconds ORDER BY e.id,a.user_id";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(services->db, sql, -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, now);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, previous);
    AppErrorCode code = APP_OK;
    if (rc == SQLITE_OK)
        while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW)
            code = exam_add_event(out, (DomainEvent){.audience=AUDIENCE_USER,.target_id=sqlite3_column_int64(stmt,1),
                .payload={.type=EVENT_SECTION_CHANGED,.data.section_changed={
                    sqlite3_column_int64(stmt,0),sqlite3_column_int64(stmt,2),
                    sqlite3_column_int64(stmt,3),sqlite3_column_int64(stmt,4)}}});
    sqlite3_finalize(stmt);
    return code == APP_OK ? exam_sql(rc) : code;
}

AppErrorCode exam_finalize_overdue_tx(ServiceContext *services, int64_t now, bool rooms_only, EventBatch *out)
{
    if (!exam_has_tx(services)) return APP_INVALID_STATE;
    AppErrorCode code = APP_OK;
    /* Reset the cursor before modifying exams in the same transaction. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(services->db, "SELECT id FROM exams WHERE started_at IS NOT NULL "
        "AND closed_at IS NULL AND deadline_at<=?1 AND (?2=0 OR mode='room') ORDER BY deadline_at,id LIMIT 1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, now);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 2, rooms_only);
    while (code == APP_OK && rc == SQLITE_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        int64_t id = sqlite3_column_int64(stmt, 0);
        rc = sqlite3_reset(stmt);
        if (rc == SQLITE_OK) code = exam_finalize_due_tx(services, id, now, out, NULL);
    }
    sqlite3_finalize(stmt);
    return code == APP_OK ? exam_sql(rc) : code;
}

void exam_coalesce_room_list_events(EventBatch *events)
{
    size_t kept = 0;
    bool rooms_changed = false;
    for (size_t i = 0; i < events->count; ++i) {
        if (events->items[i].payload.type == EVENT_ROOM_LIST_UPDATED) rooms_changed = true;
        else events->items[kept++] = events->items[i];
    }
    if (rooms_changed)
        events->items[kept++] = (DomainEvent){.audience=AUDIENCE_ALL_AUTHENTICATED,.payload.type=EVENT_ROOM_LIST_UPDATED};
    events->count = kept;
}

AppErrorCode exam_timer_tick(ServiceContext *services, int64_t now, EventBatch *out, AppError *error)
{
    if (!services || !services->db || !out || out->items || out->count || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return exam_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    code = exam_finalize_overdue_tx(services, now, false, &pending);
    if (code == APP_OK && services->exam_timer_observed && now > services->exam_timer_at)
        code = sections_changed(services, now, services->exam_timer_at, &pending);
    if (code == APP_OK) exam_coalesce_room_list_events(&pending);
    code = exam_finish(services, code, &pending, out, error);
    if (code == APP_OK && (!services->exam_timer_observed || now > services->exam_timer_at)) {
        services->exam_timer_observed = true;
        services->exam_timer_at = now;
    }
    return code;
}
