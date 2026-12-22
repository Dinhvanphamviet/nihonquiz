#include "exam_internal.h"
#include "permissions.h"
#include "clock.h"

AppErrorCode exam_current_section(const ExamRecord *exam, const SectionList *sections, int64_t now,
                                   SectionWindow *out, AppError *error)
{
    if (!exam || !sections || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    if (!exam->started_at.has_value || now < exam->started_at.value) return exam_error(error, APP_EXAM_NOT_STARTED);
    if (exam->deadline_at.has_value && now >= exam->deadline_at.value)
        return exam_error(error, APP_EXAM_EXPIRED);
    if (exam->closed_at.has_value) return exam_error(error, APP_EXAM_CLOSED);
    int64_t elapsed = now - exam->started_at.value;
    for (size_t i = 0; i < sections->count; ++i) {
        Section part = sections->items[i];
        if (elapsed >= part.start_offset_seconds && elapsed - part.start_offset_seconds < part.duration_seconds) {
            *out = (SectionWindow){part, exam->started_at.value + part.start_offset_seconds,
                                  exam->started_at.value + part.start_offset_seconds + part.duration_seconds};
            return exam_error(error, APP_OK);
        }
    }
    return exam_error(error, APP_SECTION_NOT_ACTIVE);
}

AppErrorCode exam_begin_owned(ServiceContext *services, const RequestContext *context, int64_t id,
                               int64_t now, int64_t *user_id, EventBatch *events)
{
    if (!services || !services->db || !context || !user_id || !events || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return APP_INVALID_PAYLOAD;
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return code;
    User user = {0};
    code = require_authenticated_tx(services, context, now, &user, NULL);
    if (code == APP_OK) code = require_attempt_owner_tx(services->db, user.id, id, NULL);
    if (code == APP_OK) code = exam_finalize_due_tx(services, id, now, events, NULL);
    if (code == APP_OK) *user_id = user.id;
    else { database_rollback(services->db); event_batch_free(events); }
    user_free(&user);
    return code;
}

AppErrorCode exam_finish(ServiceContext *services, AppErrorCode code, EventBatch *pending, EventBatch *out, AppError *error)
{
    if (code == APP_OK) {
        code = database_commit(services->db);
        if (code != APP_OK)
            logger_write(services->logger, LOG_ERROR, LOG_APPLICATION, NULL,
                         (StringView){"database_commit_failed", sizeof "database_commit_failed" - 1});
        if (code == APP_OK) {
            *out = *pending;
            *pending = (EventBatch){0};
            return exam_error(error, APP_OK);
        }
    }
    if (code == APP_INTERNAL_ERROR || code == APP_SERVER_BUSY)
        logger_write(services->logger, LOG_ERROR, LOG_APPLICATION, NULL,
                     (StringView){"exam_transaction_failed", sizeof "exam_transaction_failed" - 1});
    database_rollback(services->db);
    event_batch_free(pending);
    return exam_error(error, code);
}

AppErrorCode exam_finish_request(ServiceContext *services, int64_t id, int64_t now, AppErrorCode code,
                                  EventBatch *pending, EventBatch *out, AppError *error)
{
    code = exam_finish(services, code, pending, out, error);
    if (code != APP_EXAM_EXPIRED) return code;

    /* Transaction của request đã rollback. Hoàn tất timeout độc lập trước khi trả lỗi. */
    code = database_begin_immediate(services->db);
    if (code != APP_OK) return exam_error(error, code);
    code = exam_finalize_due_tx(services, id, now, pending, NULL);
    code = exam_finish(services, code, pending, out, error);
    return code == APP_OK ? exam_error(error, APP_EXAM_EXPIRED) : code;
}

AppErrorCode exam_get_state_tx(ServiceContext *services, int64_t user, int64_t id, int64_t now,
                               ExamState *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    ExamRecord exam = {0};
    AttemptRecord attempt = {0};
    SectionList parts = {0};
    ExamState state = {0};
    AppErrorCode code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) code = attempt_find_tx(services, id, user, &attempt, NULL);
    if (code == APP_OK && exam.started_at.has_value) code = exam_sections_load_tx(services, id, &parts, NULL);
    if (code == APP_OK) {
        state = (ExamState){.exam_id=id,.mode=exam.mode,.status=exam.status,.config=exam.config,
            .question_count=exam.question_count,.created_at=exam.created_at,.started_at=exam.started_at,
            .deadline_at=exam.deadline_at,.closed_at=exam.closed_at,.sections=parts.items,.section_count=parts.count,
            .attempt=attempt.state};
        exam.config = (ExamConfig){0};
        SectionWindow current = {0};
        if (exam_current_section(&exam, &parts, now, &current, NULL) == APP_OK)
            state.current_section_position = (NullableInt){true,current.section.position};
        if (attempt.state.submitted_at.has_value) {
            code = attempt_result_load_tx(services, id, user, &state.result, NULL);
            state.has_result = code == APP_OK;
        }
    }
    exam_record_free(&exam);
    if (code == APP_OK) *out = state;
    else exam_state_free(&state);
    return exam_error(error, code);
}

AppErrorCode exam_require_active_section_tx(ServiceContext *services, int64_t user, int64_t id, int64_t now,
                                             SectionWindow *out, AppError *error)
{
    ExamRecord exam = {0};
    AttemptRecord attempt = {0};
    SectionList parts = {0};
    AppErrorCode code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) code = attempt_find_tx(services, id, user, &attempt, NULL);
    if (code == APP_OK && exam.started_at.has_value) code = exam_sections_load_tx(services, id, &parts, NULL);
    if (code == APP_OK) code = exam_current_section(&exam, &parts, now, out, NULL);
    if (code == APP_OK && attempt.state.submitted_at.has_value) code = APP_ATTEMPT_SUBMITTED;
    section_list_free(&parts);
    exam_record_free(&exam);
    return exam_error(error, code);
}

AppErrorCode exam_require_practice_review_tx(ServiceContext *services, int64_t user, int64_t id)
{
    ExamRecord exam = {0};
    AttemptRecord attempt = {0};
    AppErrorCode code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) code = attempt_find_tx(services, id, user, &attempt, NULL);
    if (code == APP_OK && (exam.mode != MODE_PRACTICE || exam.owner_id != user || !exam.closed_at.has_value ||
        !attempt.state.submitted_at.has_value)) code = APP_FORBIDDEN;
    exam_record_free(&exam);
    return code;
}

bool exam_events_ready(const EventBatch *events)
{ return events && !events->items && !events->count; }

AppErrorCode exam_get_state(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                             ExamState *out, EventBatch *events, AppError *error)
{
    if (!out || !exam_events_ready(events)) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    EventBatch pending = {0};
    AppErrorCode code = exam_begin_owned(services, context, id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    ExamState result = {0};
    code = exam_get_state_tx(services, user, id, now, &result, NULL);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else exam_state_free(&result);
    return code;
}

AppErrorCode exam_get_section(ServiceContext *services, const RequestContext *context, const GroupPageInput *in,
                               int64_t now, GroupPage *out, EventBatch *events, AppError *error)
{
    if (!in || !out || !exam_events_ready(events)) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    EventBatch pending = {0};
    AppErrorCode code = exam_begin_owned(services, context, in->exam_id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    SectionWindow section = {0};
    GroupPage result = {0};
    if (in->review) code = exam_require_practice_review_tx(services, user, in->exam_id);
    else {
        code = exam_require_active_section_tx(services, user, in->exam_id, now, &section, NULL);
        if (code == APP_OK && section.section.position != in->section_position) code = APP_SECTION_NOT_ACTIVE;
    }
    if (code == APP_OK) code = exam_groups_page_tx(services, in, &result, NULL);
    code = exam_finish_request(services, in->exam_id, now, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else group_page_free(&result);
    return code;
}

static AppErrorCode save_answer(ServiceContext *services, const RequestContext *context, int64_t id, int64_t position,
                                NullableInt option, int64_t now, AnswerMutation *out, EventBatch *events, AppError *error)
{
    if (!out || !exam_events_ready(events) || position < 1 || position > NQ_MAX_SAFE_INTEGER ||
        (option.has_value && (option.value < 1 || option.value > NQ_MAX_SAFE_INTEGER)))
        return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    EventBatch pending = {0};
    AppErrorCode code = exam_begin_owned(services, context, id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    SectionWindow section = {0};
    AttemptRecord attempt = {0};
    code = exam_require_active_section_tx(services, user, id, now, &section, NULL);
    if (code == APP_OK) code = exam_answer_target_tx(services, id, section.section.position, position, option);
    if (code == APP_OK) {
        code = option.has_value
            ? answer_upsert_tx(services, user, &(AnswerUpdateInput){id,position,option.value}, NULL)
            : answer_delete_tx(services, user, &(AnswerClearInput){id,position}, NULL);
        const bool changed = code == APP_OK && sqlite3_changes(services->db) > 0;
        const bool time_guard_failed = code == APP_INTERNAL_ERROR &&
            (sqlite3_extended_errcode(services->db) & 0xff) == SQLITE_CONSTRAINT;
        /* DELETE có thể tác động 0 dòng và không chạy trigger thời gian của SQLite. */
        if (code == APP_OK || time_guard_failed) {
            const int64_t current = clock_unix_seconds();
            if (current < 0) code = APP_INTERNAL_ERROR;
            else if (current >= section.deadline_at) {
                now = current;
                SectionWindow latest = {0};
                AppErrorCode active = exam_require_active_section_tx(services, user, id, now, &latest, NULL);
                if (active != APP_OK) code = active;
                else if (latest.section.position != section.section.position) code = APP_SECTION_NOT_ACTIVE;
            }
        }
        if (code == APP_OK) code = attempt_find_tx(services, id, user, &attempt, NULL);
        if (code == APP_OK && changed)
            code = exam_add_event(&pending, (DomainEvent){.audience=AUDIENCE_USER,.target_id=user,
                .payload={.type=EVENT_ATTEMPT_UPDATED,.data.attempt_updated={id,attempt.state.answers_revision}}});
    }
    code = exam_finish_request(services, id, now, code, &pending, events, error);
    if (code == APP_OK) *out = (AnswerMutation){id,position,option,attempt.state.answers_revision};
    return code;
}

AppErrorCode exam_update_answer(ServiceContext *services, const RequestContext *context, const AnswerUpdateInput *in,
                                 int64_t now, AnswerMutation *out, EventBatch *events, AppError *error)
{
    if (!in) return exam_error(error, APP_INVALID_PAYLOAD);
    return save_answer(services, context, in->exam_id, in->position, (NullableInt){true,in->selected_option_position},
                       now, out, events, error);
}

AppErrorCode exam_clear_answer(ServiceContext *services, const RequestContext *context, const AnswerClearInput *in,
                                int64_t now, AnswerMutation *out, EventBatch *events, AppError *error)
{
    if (!in) return exam_error(error, APP_INVALID_PAYLOAD);
    return save_answer(services, context, in->exam_id, in->position, (NullableInt){0}, now, out, events, error);
}

AppErrorCode exam_submit(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                          Result *out, EventBatch *events, AppError *error)
{
    if (!out || !exam_events_ready(events)) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    EventBatch pending = {0};
    AppErrorCode code = exam_begin_owned(services, context, id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    ExamRecord exam = {0};
    AttemptRecord attempt = {0};
    Result result = {0};
    code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) code = attempt_find_tx(services, id, user, &attempt, NULL);
    if (code == APP_OK && !attempt.state.submitted_at.has_value) {
        if (!exam.started_at.has_value || now < exam.started_at.value) code = APP_EXAM_NOT_STARTED;
        else code = attempt_submit_tx(services, id, user, SUBMIT_MANUAL, now, NULL);
        const bool submitted = code == APP_OK;
        if (code == APP_INTERNAL_ERROR && (sqlite3_extended_errcode(services->db) & 0xff) == SQLITE_CONSTRAINT) {
            const int64_t current = clock_unix_seconds();
            if (exam.deadline_at.has_value && current >= exam.deadline_at.value)
                code = exam_finalize_due_tx(services, id, current, &pending, NULL);
        }
        if (submitted) code = exam_emit_result_tx(services, id, user, &pending);
        if (code == APP_OK && submitted && exam.mode == MODE_ROOM)
            code = exam_add_event(&pending, (DomainEvent){
                .audience = AUDIENCE_USER, .target_id = exam.owner_id,
                .payload = {.type = EVENT_ROOM_UPDATED, .data.room_updated = {id}}
            });
        if (code == APP_OK && submitted && exam.mode == MODE_PRACTICE) {
            code = exam_close_tx(services, id, now, NULL);
            if (code == APP_OK) code = exam_emit_practice_closed(&exam, now, &pending);
        }
    }
    if (code == APP_OK) code = attempt_result_load_tx(services, id, user, &result, NULL);
    exam_record_free(&exam);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else result_free(&result);
    return code;
}
