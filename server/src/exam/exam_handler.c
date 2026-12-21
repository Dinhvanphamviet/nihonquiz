#include "exam_internal.h"
#include "router.h"

#define WIRE_INT(value) ((json_int_t)(value))

static json_t *nullable(NullableInt value)
{ return value.has_value ? json_integer(value.value) : json_null(); }

static json_t *text(const char *value)
{ return value ? json_string(value) : json_null(); }

static json_t *owned(const OwnedString *value)
{ return value->data ? json_stringn(value->data, value->length) : json_null(); }

static json_t *doc(const ContentDocument *value)
{ return value->json.data ? json_loadb(value->json.data, value->json.length, JSON_REJECT_DUPLICATES, NULL) : json_null(); }

static json_t *section_json(const Section *part)
{
    return json_pack("{s:I,s:s,s:I,s:I}", "position", WIRE_INT(part->position),
        "section_code", exam_section_codes[part->section_code], "duration_seconds", WIRE_INT(part->duration_seconds),
        "start_offset_seconds", WIRE_INT(part->start_offset_seconds));
}

static json_t *question_json(const ExamQuestion *question)
{
    json_t *options = json_array();
    if (!options) return NULL;
    for (size_t i = 0; i < question->option_count; ++i) {
        const QuestionOption *option = &question->options[i];
        json_t *value = json_pack("{s:I,s:s,s:o}", "position",WIRE_INT(option->position),
            "presentation",option->presentation == OPTION_NUMBER_ONLY ? "number_only" : "content",
            "content",doc(&option->content));
        if (json_array_append_new(options, value) != 0) { json_decref(options); return NULL; }
    }
    json_t *value = json_pack("{s:I,s:I,s:o,s:o,s:o,s:o,s:o}", "position",WIRE_INT(question->position),
        "position_in_group",WIRE_INT(question->position_in_group),"jlpt_level",text(exam_levels[question->jlpt_level]),
        "question_type",text(question_type_string(question->question_type)),"prompt",doc(&question->prompt),
        "target_ref_id",owned(&question->target_ref_id),"options",options);
    if (value && question->correct_option_position &&
        (json_object_set_new(value, "correct_option_position", json_integer(WIRE_INT(question->correct_option_position))) ||
        (question->explanation.length && json_object_set_new(value, "explanation", owned(&question->explanation))))) {
        json_decref(value);
        return NULL;
    }
    return value;
}

static json_t *group_json(const ExamGroup *group)
{
    json_t *stimuli = json_array(), *questions = json_array(), *assets = json_array();
    json_t *value = NULL;
    if (!stimuli || !questions || !assets) goto done;
    for (size_t i = 0; i < group->stimulus_count; ++i) {
        const Stimulus *item = &group->stimuli[i];
        if (json_array_append_new(stimuli, json_pack("{s:I,s:o,s:o}", "position",WIRE_INT(item->position),
            "label",owned(&item->label),"content",doc(&item->content))) != 0) goto done;
    }
    for (size_t i = 0; i < group->question_count; ++i)
        if (json_array_append_new(questions, question_json(&group->questions[i])) != 0) goto done;
    for (size_t i = 0; i < group->asset_count; ++i) {
        const AssetMetadata *item = &group->assets[i];
        if (json_array_append_new(assets, json_pack("{s:o,s:s,s:o,s:s,s:I}", "id",owned(&item->id),
            "kind",item->kind == ASSET_AUDIO ? "audio" : "image","media_type",owned(&item->media_type),
            "sha256",item->sha256,"byte_size",WIRE_INT(item->byte_size))) != 0) goto done;
    }
    value = json_pack("{s:I,s:o,s:O,s:O,s:O}","group_position",WIRE_INT(group->group_position),
        "instructions",doc(&group->instructions),"stimuli",stimuli,"questions",questions,"assets",assets);
done:
    json_decref(stimuli);
    json_decref(questions);
    json_decref(assets);
    return value;
}

json_t *exam_config_json(const ExamConfig *config)
{
    const bool by_type = config->selection_mode == SELECT_BY_TYPE;
    json_t *quotas = by_type ? json_array() : json_pack("{s:I,s:I,s:I,s:I,s:I}",
        "1",WIRE_INT(config->difficulty_quotas[0]),"2",WIRE_INT(config->difficulty_quotas[1]),
        "3",WIRE_INT(config->difficulty_quotas[2]),"4",WIRE_INT(config->difficulty_quotas[3]),
        "5",WIRE_INT(config->difficulty_quotas[4]));
    if (!quotas) return NULL;
    for (size_t i = 0; i < config->type_quota_count; ++i) {
        const TypeQuota *q = &config->type_quotas[i];
        if (json_array_append_new(quotas, json_pack("{s:s,s:o,s:I}",
            "question_type",question_type_string(q->question_type),"difficulty",nullable(q->difficulty),
            "quantity",WIRE_INT(q->quantity))) != 0) { json_decref(quotas); return NULL; }
    }
    return json_pack("{s:s,s:s,s:o,s:o,s:o,s:o}",
        "exam_format",config->exam_format == FORMAT_JLPT ? "jlpt" : "custom",
        "selection_mode",by_type ? "by_type" : "total","topic_id",nullable(config->topic_id),
        "jlpt_level",text(exam_levels[config->jlpt_level]),"duration_seconds",nullable(config->duration_seconds),
        by_type ? "type_quotas" : "difficulty_quotas",quotas);
}

json_t *exam_state_json(const ExamState *state)
{
    static const char *const statuses[] = {"waiting","running","finished"};
    json_t *sections = json_array();
    if (!sections) return NULL;
    for (size_t i = 0; i < state->section_count; ++i)
        if (json_array_append_new(sections, section_json(&state->sections[i])) != 0) {
            json_decref(sections);
            return NULL;
        }
    const AttemptState *attempt = &state->attempt;
    return json_pack("{s:I,s:s,s:s,s:o,s:o,s:I,s:o,s:o,s:o,s:o,s:o,s:{s:I,s:o,s:o,s:I,s:I},s:o}",
        "exam_id",WIRE_INT(state->exam_id),"mode",state->mode == MODE_ROOM ? "room" : "practice",
        "status",statuses[state->status],"config",exam_config_json(&state->config),"question_count",nullable(state->question_count),
        "created_at",WIRE_INT(state->created_at),"started_at",nullable(state->started_at),
        "deadline_at",nullable(state->deadline_at),"closed_at",nullable(state->closed_at),
        "sections",sections,"current_section_position",nullable(state->current_section_position),"attempt",
        "joined_at",WIRE_INT(attempt->joined_at),"submitted_at",nullable(attempt->submitted_at),
        "submit_reason",text(exam_submit_reasons[attempt->submit_reason]),"answer_count",WIRE_INT(attempt->answer_count),
        "answers_revision",WIRE_INT(attempt->answers_revision),"result",
        state->has_result ? protocol_result_json(&state->result) : json_null());
}

AppErrorCode exam_respond(const ProtocolRequest *request, json_t *payload, int64_t now,
                          ProtocolResponse *out, AppError *error)
{
    if (!payload) return exam_error(error, APP_INTERNAL_ERROR);
    AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}

static int64_t integer(const ProtocolRequest *request, const char *key, int64_t omitted)
{
    json_t *value = json_object_get(request->payload,key);
    return value ? json_integer_value(value) : omitted;
}

AppErrorCode handle_get_exam(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                            int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ExamState state = {0};
    AppErrorCode code = exam_get_state(services, context, integer(request,"exam_id",0), now, &state, events, error);
    if (code == APP_OK) code = exam_respond(request, json_pack("{s:o}","exam",exam_state_json(&state)), now, out, error);
    exam_state_free(&state);
    return code;
}

static AppErrorCode page_response(const ProtocolRequest *request, const GroupPage *page, int64_t now,
                                  ProtocolResponse *out, AppError *error)
{
    json_t *groups = json_array();
    AppErrorCode code = groups ? APP_OK : APP_INTERNAL_ERROR;
    for (size_t i = 0; code == APP_OK && i < page->count; ++i)
        if (json_array_append_new(groups, group_json(&page->groups[i])) != 0) code = APP_INTERNAL_ERROR;
    for (size_t count = page->count; code == APP_OK;) {
        NullableInt next = count == page->count ? page->next_after_group_position
            : (NullableInt){true,page->groups[count - 1].group_position};
        json_t *payload = json_pack("{s:I,s:o,s:O,s:o}", "exam_id",WIRE_INT(page->exam_id),
            "section",section_json(&page->section),"groups",groups,"next_after_group_position",nullable(next));
        ProtocolResponse response = {0};
        code = exam_respond(request, payload, now, &response, NULL);
        OwnedBytes bytes = {0};
        if (code == APP_OK) code = protocol_response_encode(&response, &bytes, NULL);
        owned_bytes_free(&bytes);
        if (code == APP_OK) { *out = response; break; }
        protocol_response_free(&response);
        if (code != APP_PAYLOAD_TOO_LARGE || count <= 1) break;
        if (json_array_remove(groups, --count) != 0) { code = APP_INTERNAL_ERROR; break; }
        code = APP_OK;
    }
    json_decref(groups);
    return exam_error(error, code);
}

AppErrorCode handle_get_exam_section(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    GroupPageInput in = {integer(request,"exam_id",0),integer(request,"section_position",0),
        integer(request,"after_group_position",0),integer(request,"limit",5),
        json_is_true(json_object_get(request->payload, "review"))};
    GroupPage page = {0};
    AppErrorCode code = exam_get_section(services, context, &in, now, &page, events, error);
    if (code == APP_OK) code = page_response(request, &page, now, out, error);
    group_page_free(&page);
    return code;
}

static AppErrorCode answer_response(const ProtocolRequest *request, const AnswerMutation *result, int64_t now,
                                    ProtocolResponse *out, AppError *error)
{
    return exam_respond(request, json_pack("{s:I,s:I,s:o,s:I}", "exam_id",WIRE_INT(result->exam_id),
        "position",WIRE_INT(result->position),"selected_option_position",nullable(result->selected_option_position),
        "answers_revision",WIRE_INT(result->answers_revision)), now, out, error);
}

AppErrorCode handle_update_answer(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AnswerUpdateInput in = {integer(request,"exam_id",0),integer(request,"position",0),integer(request,"selected_option_position",0)};
    AnswerMutation result = {0};
    AppErrorCode code = exam_update_answer(services, context, &in, now, &result, events, error);
    return code == APP_OK ? answer_response(request, &result, now, out, error) : code;
}

AppErrorCode handle_clear_answer(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AnswerClearInput in = {integer(request,"exam_id",0),integer(request,"position",0)};
    AnswerMutation result = {0};
    AppErrorCode code = exam_clear_answer(services, context, &in, now, &result, events, error);
    return code == APP_OK ? answer_response(request, &result, now, out, error) : code;
}

AppErrorCode handle_submit_exam(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    Result result = {0};
    AppErrorCode code = exam_submit(services, context, integer(request,"exam_id",0), now, &result, events, error);
    if (code == APP_OK)
        code = exam_respond(request, json_pack("{s:o}","result",protocol_result_json(&result)), now, out, error);
    result_free(&result);
    return code;
}
