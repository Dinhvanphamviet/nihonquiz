#include "room_internal.h"
#include "router.h"
#include <stdlib.h>
#include <string.h>

#define WIRE_INT(value) ((json_int_t)(value))

static json_t *nullable(NullableInt value)
{ return value.has_value ? json_integer(value.value) : json_null(); }

static json_t *summary_json(const RoomSummary *room)
{
    return json_pack("{s:I,s:s%,s:I,s:s%,s:s,s:I,s:o,s:I,s:o,s:s,s:o,s:s}",
        "exam_id",WIRE_INT(room->exam_id),"room_code",room->room_code.data,room->room_code.length,
        "owner_id",WIRE_INT(room->owner_id),"owner_name",room->owner_name.data,room->owner_name.length,
        "status",room_status_names[room->status],"member_count",WIRE_INT(room->member_count),
        "question_count",nullable(room->question_count),"duration_seconds",WIRE_INT(room->duration_seconds),
        "deadline_at",nullable(room->deadline_at),"exam_format",room->exam_format == FORMAT_JLPT ? "jlpt" : "custom",
        "jlpt_level",room->jlpt_level == LEVEL_NONE ? json_null() : json_string(exam_levels[room->jlpt_level]),
        "selection_mode",room->selection_mode == SELECT_BY_TYPE ? "by_type" : "total");
}

static json_t *details_json(const RoomDetails *room)
{ return json_pack("{s:o,s:o}", "room", summary_json(&room->room), "config", exam_config_json(&room->config)); }

static json_t *started_json(const ExamState *state)
{ return json_pack("{s:o}", "exam", exam_state_json(state)); }

/* Use the same payload as the handler and reserve space for the largest legal envelope. */
static AppErrorCode response_fits(json_t *payload, const char *action)
{
    if (!payload) return APP_INTERNAL_ERROR;
    ProtocolResponse response = {.ok=true, .server_time=NQ_MAX_SAFE_INTEGER, .payload=payload};
    memset(response.request_id, 'x', NQ_MAX_REQUEST_ID_BYTES);
    memcpy(response.action_name, action, strlen(action) + 1);
    OwnedBytes wire = {0};
    AppErrorCode code = protocol_response_encode(&response, &wire, NULL);
    owned_bytes_free(&wire);
    protocol_response_free(&response);
    return code;
}

AppErrorCode room_created_response_fits(const RoomDetails *room)
{ return response_fits(details_json(room), "CREATE_ROOM"); }

AppErrorCode room_started_response_fits(const ExamState *state)
{ return response_fits(started_json(state), "START_ROOM"); }

static int64_t exam_id(const ProtocolRequest *request)
{ return json_integer_value(json_object_get(request->payload, "exam_id")); }

static AppErrorCode page_input(const json_t *payload, Pagination *out)
{
    const json_t *limit = json_object_get(payload, "limit"), *offset = json_object_get(payload, "offset");
    PaginationInput input = {limit != NULL, offset != NULL, json_integer_value(limit), json_integer_value(offset)};
    return validate_pagination(&input, out);
}

static json_t *page_json(Pagination page, bool more, json_t *items)
{
    return json_pack("{s:o,s:I,s:I,s:b}", "items",items, "limit",WIRE_INT(page.limit),
                     "offset",WIRE_INT(page.offset),"has_more",(int)more);
}

static AppErrorCode config_input(const json_t *source, ExamConfig *out)
{
    const char *format = json_string_value(json_object_get(source, "exam_format"));
    const char *mode = json_string_value(json_object_get(source, "selection_mode"));
    if (!format || !mode) return APP_INVALID_PAYLOAD;
    const json_t *topic = json_object_get(source, "topic_id"), *duration = json_object_get(source, "duration_seconds");
    const int level = exam_enum(json_string_value(json_object_get(source, "jlpt_level")), exam_levels, 6);
    *out = (ExamConfig){
        .exam_format = strcmp(format, "jlpt") ? FORMAT_CUSTOM : FORMAT_JLPT,
        .selection_mode = strcmp(mode, "by_type") ? SELECT_TOTAL : SELECT_BY_TYPE,
        .topic_id = {json_is_integer(topic), json_integer_value(topic)},
        .duration_seconds = {json_is_integer(duration), json_integer_value(duration)},
        .jlpt_level = level < 0 ? LEVEL_NONE : (JlptLevel)level
    };
    if (out->selection_mode == SELECT_TOTAL) {
        json_t *quotas = json_object_get(source, "difficulty_quotas");
        for (int level_index = 0; level_index < 5; ++level_index) {
            const char key[] = {(char)('1' + level_index), 0};
            out->difficulty_quotas[level_index] = json_integer_value(json_object_get(quotas, key));
        }
        return APP_OK;
    }

    const json_t *quotas = json_object_get(source, "type_quotas");
    size_t count = json_array_size(quotas);
    if (!count || count > QUESTION_LISTENING_INTEGRATED * 6u) return APP_INVALID_PAYLOAD;
    out->type_quotas = calloc(count, sizeof *out->type_quotas);
    if (!out->type_quotas) return APP_INTERNAL_ERROR;
    out->type_quota_count = count;
    for (size_t i = 0; i < count; ++i) {
        json_t *quota = json_array_get(quotas, i);
        json_t *difficulty = json_object_get(quota, "difficulty");
        out->type_quotas[i] = (TypeQuota){
            .question_type=exam_type(json_string_value(json_object_get(quota, "question_type"))),
            .difficulty={json_is_integer(difficulty), json_integer_value(difficulty)},
            .quantity=json_integer_value(json_object_get(quota, "quantity"))
        };
    }
    return APP_OK;
}

AppErrorCode handle_create_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                               int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ExamConfig config = {0};
    RoomDetails room = {0};
    AppErrorCode code = config_input(json_object_get(request->payload, "config"), &config);
    if (code == APP_OK) code = room_create(services, context, &config, now, &room, events, error);
    if (code == APP_OK) code = exam_respond(request, details_json(&room), now, out, error);
    exam_config_free(&config);
    room_details_free(&room);
    return exam_error(error, code);
}

AppErrorCode handle_list_rooms(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomFilter filter = {0};
    RoomPage page = {0};
    AppErrorCode code = page_input(request->payload, &filter.page);
    const char *status = json_string_value(json_object_get(request->payload, "status"));
    if (status) {
        filter.has_status = true;
        filter.status = (ExamStatus)exam_enum(status, room_status_names, 3);
    }
    if (code == APP_OK) code = room_list(services, context, &filter, now, &page, events, error);
    if (code == APP_OK) {
        json_t *items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        for (size_t i = 0; code == APP_OK && i < page.count; ++i)
            if (json_array_append_new(items, summary_json(&page.items[i])) != 0) code = APP_INTERNAL_ERROR;
        if (code == APP_OK) code = exam_respond(request, page_json(page.page, page.has_more, items), now, out, error);
        else json_decref(items);
    }
    room_page_free(&page);
    return exam_error(error, code);
}

AppErrorCode handle_join_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                             int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    json_t *value = json_object_get(request->payload, "room_code");
    StringView input = {json_string_value(value), json_string_length(value)};
    RoomSummary room = {0};
    AppErrorCode code = room_join(services, context, input, now, &room, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:o}", "room",summary_json(&room)), now, out, error);
    room_summary_free(&room);
    return code;
}

AppErrorCode handle_get_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                            int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomDetails room = {0};
    AppErrorCode code = room_get(services, context, exam_id(request), now, &room, events, error);
    if (code == APP_OK) code = exam_respond(request, details_json(&room), now, out, error);
    room_details_free(&room);
    return code;
}

AppErrorCode handle_list_room_members(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                     int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomPageInput input = {.exam_id=exam_id(request)};
    MemberPage page = {0};
    AppErrorCode code = page_input(request->payload, &input.page);
    if (code == APP_OK) code = room_list_members(services, context, &input, now, &page, events, error);
    if (code == APP_OK) {
        json_t *items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        for (size_t i = 0; code == APP_OK && i < page.count; ++i) {
            const Member *item = &page.items[i];
            json_t *member = json_pack("{s:I,s:s%,s:b,s:I,s:o}",
                "user_id",WIRE_INT(item->user_id),"display_name",item->display_name.data,item->display_name.length,
                "is_owner",(int)item->is_owner,"joined_at",WIRE_INT(item->joined_at),"submitted_at",nullable(item->submitted_at));
            if (json_array_append_new(items, member) != 0) code = APP_INTERNAL_ERROR;
        }
        if (code == APP_OK) code = exam_respond(request, page_json(page.page, page.has_more, items), now, out, error);
        else json_decref(items);
    }
    member_page_free(&page);
    return exam_error(error, code);
}

AppErrorCode handle_leave_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    int64_t id = exam_id(request);
    AppErrorCode code = room_leave(services, context, id, now, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:I}", "exam_id",WIRE_INT(id)), now, out, error);
    return code;
}

AppErrorCode handle_start_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ExamState state = {0};
    AppErrorCode code = room_start(services, context, exam_id(request), now, &state, events, error);
    if (code == APP_OK) code = exam_respond(request, started_json(&state), now, out, error);
    exam_state_free(&state);
    return code;
}

AppErrorCode handle_close_room(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomClosed room = {0};
    AppErrorCode code = room_close(services, context, exam_id(request), now, &room, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:I,s:I}",
        "exam_id",WIRE_INT(room.exam_id),"closed_at",WIRE_INT(room.closed_at)), now, out, error);
    return code;
}

AppErrorCode handle_get_room_results(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                    int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    RoomPageInput input = {.exam_id=exam_id(request)};
    RoomResultPage page = {0};
    AppErrorCode code = page_input(request->payload, &input.page);
    if (code == APP_OK) code = room_get_results(services, context, &input, now, &page, events, error);
    if (code == APP_OK) {
        json_t *items = json_array();
        if (!items) code = APP_INTERNAL_ERROR;
        for (size_t i = 0; code == APP_OK && i < page.count; ++i) {
            const RoomResult *result = &page.items[i];
            json_t *item = protocol_result_json(&result->result);
            if (!item || json_object_set_new(item, "display_name",
                json_stringn(result->display_name.data, result->display_name.length)) != 0) {
                json_decref(item);
                code = APP_INTERNAL_ERROR;
            } else if (json_array_append_new(items, item) != 0) code = APP_INTERNAL_ERROR;
        }
        if (code == APP_OK) {
            json_t *payload = page_json(page.page, page.has_more, items);
            if (!payload) code = APP_INTERNAL_ERROR;
            else if (json_object_set_new(payload, "exam_id", json_integer(page.exam_id)) != 0 ||
                     json_object_set_new(payload, "question_count", json_integer(page.question_count)) != 0) {
                json_decref(payload);
                code = APP_INTERNAL_ERROR;
            } else code = exam_respond(request, payload, now, out, error);
        } else json_decref(items);
    }
    room_result_page_free(&page);
    return exam_error(error, code);
}
