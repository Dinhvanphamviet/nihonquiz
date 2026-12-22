#include "room_internal.h"
#include "exam_plan.h"
#include "permissions.h"
#include <sodium.h>
#include <string.h>

static AppErrorCode begin(ServiceContext *services, const RequestContext *context, int64_t now,
                          EventBatch *events, int64_t *user)
{
    if (!services || !services->db || !context || !exam_events_ready(events) || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return APP_INVALID_PAYLOAD;
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return code;
    User active = {0};
    code = require_authenticated_tx(services, context, now, &active, NULL);
    if (code == APP_OK) *user = active.id;
    else database_rollback(services->db);
    user_free(&active);
    return code;
}

static AppErrorCode room_changed(int64_t id, NullableInt departing_user, EventBatch *pending)
{
    AppErrorCode code = exam_add_event(pending, (DomainEvent){
        .audience = AUDIENCE_ROOM_MEMBERS, .target_id = id, .extra_user_id = departing_user,
        .payload = {.type = EVENT_ROOM_UPDATED, .data.room_updated = {id}}
    });
    if (code == APP_OK) code = exam_add_event(pending, (DomainEvent){
        .audience = AUDIENCE_ALL_AUTHENTICATED, .payload.type = EVENT_ROOM_LIST_UPDATED
    });
    return code;
}

static AppErrorCode room_details_tx(ServiceContext *services, int64_t id, RoomDetails *out)
{
    ExamRecord exam = {0};
    AppErrorCode code = room_summary_load_tx(services->db, id, &out->room, NULL);
    if (code == APP_OK) code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK) {
        out->config = exam.config;
        exam.config = (ExamConfig){0};
    }
    exam_record_free(&exam);
    return code;
}

AppErrorCode room_code_generate(char out[NQ_NEW_ROOM_CODE_LENGTH + 1], AppError *error)
{
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    if (sodium_init() < 0) return exam_error(error, APP_INTERNAL_ERROR);
    for (size_t i = 0; i < NQ_NEW_ROOM_CODE_LENGTH; ++i)
        out[i] = alphabet[randombytes_uniform(sizeof alphabet - 1)];
    out[NQ_NEW_ROOM_CODE_LENGTH] = '\0';
    return exam_error(error, APP_OK);
}

static AppErrorCode insert_room(sqlite3 *db, int64_t user, const ExamConfig *config, int64_t *id)
{
    char code[NQ_NEW_ROOM_CODE_LENGTH + 1];
    for (int tries = 0; tries < 16; ++tries) {
        AppErrorCode error = room_code_generate(code, NULL);
        if (error != APP_OK) return error;
        error = room_insert_tx(db, user, (StringView){code, NQ_NEW_ROOM_CODE_LENGTH}, config, id, NULL);
        if (error != APP_INVALID_STATE) return error; /* UNIQUE collision */
    }
    return APP_SERVER_BUSY;
}

AppErrorCode room_create(ServiceContext *services, const RequestContext *context, const ExamConfig *input,
                          int64_t now, RoomDetails *out, EventBatch *events, AppError *error)
{
    if (!input || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0, id = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    ExamConfig config = {0};
    ExamPlan plan = {0};
    RoomDetails result = {0};
    EventBatch pending = {0};
    code = exam_config_validate_tx(services, input, &config, NULL);
    if (code == APP_OK) code = exam_plan_build_tx(services, &config, &plan, NULL);
    if (code == APP_OK) code = insert_room(services->db, user, &config, &id);
    if (code == APP_OK) code = room_details_tx(services, id, &result);
    if (code == APP_OK) code = room_created_response_fits(&result);
    if (code == APP_OK) code = room_changed(id, (NullableInt){0}, &pending);
    exam_plan_free(&plan);
    exam_config_free(&config);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_details_free(&result);
    return code;
}

AppErrorCode room_list(ServiceContext *services, const RequestContext *context, const RoomFilter *filter,
                        int64_t now, RoomPage *out, EventBatch *events, AppError *error)
{
    if (!filter || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    RoomPage result = {0};
    code = exam_finalize_overdue_tx(services, now, true, &pending);
    if (code == APP_OK) code = room_list_tx(services->db, filter, &result, NULL);
    if (code == APP_OK) exam_coalesce_room_list_events(&pending);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_page_free(&result);
    return code;
}

static bool space(char c)
{ return c == ' ' || (c >= '\t' && c <= '\r'); }

static AppErrorCode lookup_room(sqlite3 *db, StringView input, int64_t *id)
{
    if (!input.data || !input.length || input.length > NQ_MAX_FRAME_BYTES || memchr(input.data, 0, input.length))
        return APP_INVALID_PAYLOAD;
    while (input.length && space(input.data[0])) { ++input.data; --input.length; }
    while (input.length && space(input.data[input.length - 1])) --input.length;
    if (!input.length) return APP_INVALID_PAYLOAD;
    /* The DB's NOCASE room code handles ASCII uppercase and legacy values such as JP-102. */
    return room_find_by_code_tx(db, input, id, NULL);
}

AppErrorCode room_join(ServiceContext *services, const RequestContext *context, StringView input, int64_t now,
                        RoomSummary *out, EventBatch *events, AppError *error)
{
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0, id = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    RoomSummary result = {0};
    code = lookup_room(services->db, input, &id);
    if (code == APP_OK) code = room_summary_load_tx(services->db, id, &result, NULL);
    if (code == APP_OK && result.status != STATUS_WAITING) code = APP_ROOM_NOT_WAITING;
    if (code == APP_OK) code = room_member_insert_tx(services->db, id, user, NULL);
    if (code == APP_OK && sqlite3_changes(services->db) != 0) {
        ++result.member_count;
        code = room_changed(id, (NullableInt){0}, &pending);
    }
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_summary_free(&result);
    return code;
}

AppErrorCode room_get(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                       RoomDetails *out, EventBatch *events, AppError *error)
{
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    RoomDetails result = {0};
    code = require_room_member_tx(services->db, user, id, NULL);
    if (code == APP_OK) code = exam_finalize_due_tx(services, id, now, &pending, NULL);
    if (code == APP_OK) code = room_details_tx(services, id, &result);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_details_free(&result);
    return code;
}

AppErrorCode room_list_members(ServiceContext *services, const RequestContext *context, const RoomPageInput *in,
                                int64_t now, MemberPage *out, EventBatch *events, AppError *error)
{
    if (!in || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    MemberPage result = {0};
    code = require_room_member_tx(services->db, user, in->exam_id, NULL);
    if (code == APP_OK) code = exam_finalize_due_tx(services, in->exam_id, now, &pending, NULL);
    if (code == APP_OK) code = room_members_page_tx(services->db, in, &result, NULL);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else member_page_free(&result);
    return code;
}

AppErrorCode room_leave(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                         EventBatch *events, AppError *error)
{
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    RoomSummary room = {0};
    EventBatch pending = {0};
    code = require_room_member_tx(services->db, user, id, NULL);
    if (code == APP_OK) code = room_summary_load_tx(services->db, id, &room, NULL);
    if (code == APP_OK && room.owner_id == user) code = APP_FORBIDDEN;
    if (code == APP_OK && room.status != STATUS_WAITING) code = APP_ROOM_NOT_WAITING;
    if (code == APP_OK) code = room_member_delete_tx(services->db, id, user, NULL);
    if (code == APP_OK) code = room_changed(id, (NullableInt){true,user}, &pending);
    room_summary_free(&room);
    return exam_finish(services, code, &pending, events, error);
}

AppErrorCode room_start(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                         ExamState *out, EventBatch *events, AppError *error)
{
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    ExamRecord exam = {0};
    ExamPlan plan = {0};
    ExamState result = {0};
    code = require_room_owner_tx(services->db, user, id, NULL);
    if (code == APP_OK) code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK && exam.status != STATUS_WAITING) code = APP_ROOM_NOT_WAITING;
    if (code == APP_OK) code = exam_plan_build_tx(services, &exam.config, &plan, NULL);
    if (code == APP_OK) code = exam_plan_store_tx(services, id, &plan, NULL);
    if (code == APP_OK) code = exam_room_versions_store_tx(services, id, user, &exam.config, &plan);
    if (code == APP_OK) code = exam_start_tx(services, id, now, &pending, NULL);
    if (code == APP_OK) code = exam_get_state_tx(services, user, id, now, &result, NULL);
    if (code == APP_OK) code = room_started_response_fits(&result);
    exam_plan_free(&plan);
    exam_record_free(&exam);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else exam_state_free(&result);
    return code;
}

AppErrorCode room_close(ServiceContext *services, const RequestContext *context, int64_t id, int64_t now,
                         RoomClosed *out, EventBatch *events, AppError *error)
{
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    ExamRecord exam = {0};
    RoomClosed result = {.exam_id=id};
    code = require_room_owner_tx(services->db, user, id, NULL);
    if (code == APP_OK) code = exam_find_tx(services, id, &exam, NULL);
    if (code == APP_OK && exam.status == STATUS_WAITING) code = APP_ROOM_NOT_STARTED;
    if (code == APP_OK && exam.status == STATUS_FINISHED) result.closed_at = exam.closed_at.value;
    if (code == APP_OK && exam.status == STATUS_RUNNING) {
        const bool expired = now >= exam.deadline_at.value;
        result.closed_at = now;
        code = exam_close_with_events_tx(services, &exam, result.closed_at,
                                        expired ? CLOSE_TIMEOUT : CLOSE_ROOM_CLOSED, &pending);
    }
    exam_record_free(&exam);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    return code;
}

AppErrorCode room_get_results(ServiceContext *services, const RequestContext *context, const RoomPageInput *in,
                               int64_t now, RoomResultPage *out, EventBatch *events, AppError *error)
{
    if (!in || !out) return exam_error(error, APP_INVALID_PAYLOAD);
    int64_t user = 0;
    AppErrorCode code = begin(services, context, now, events, &user);
    if (code != APP_OK) return exam_error(error, code);
    EventBatch pending = {0};
    RoomResultPage result = {0};
    code = require_room_member_tx(services->db, user, in->exam_id, NULL);
    if (code == APP_OK) code = exam_finalize_due_tx(services, in->exam_id, now, &pending, NULL);
    if (code == APP_OK) code = room_results_page_tx(services->db, in, &result, NULL);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else room_result_page_free(&result);
    return code;
}
