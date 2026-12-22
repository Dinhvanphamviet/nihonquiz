#include "exam_internal.h"
#include <stdlib.h>
#include <string.h>

static bool document(json_t *value, ContentDocument *out)
{
    if (!json_is_object(value) || !json_is_array(json_object_get(value, "blocks"))) return false;
    char *text = json_dumps(value, JSON_COMPACT);
    if (!text) return false;
    out->json = (OwnedString){text, strlen(text)};
    return true;
}

static bool string(json_t *value, OwnedString *out, bool nullable)
{
    if (nullable && json_is_null(value)) return true;
    return json_is_string(value) && exam_copy(out, json_string_value(value), json_string_length(value));
}

static bool positive(json_t *object, const char *key, int64_t *out)
{
    json_t *value = json_object_get(object, key);
    *out = json_integer_value(value);
    return json_is_integer(value) && *out > 0 && *out <= NQ_MAX_SAFE_INTEGER;
}

static bool read_options(json_t *values, ExamQuestion *question)
{
    size_t count = json_array_size(values);
    if (!count) return false;
    question->options = calloc(count, sizeof *question->options);
    if (!question->options) return false;
    for (size_t i = 0; i < count; ++i) {
        json_t *value = json_array_get(values, i);
        json_t *content = json_object_get(value, "content");
        QuestionOption *item = &question->options[question->option_count++];
        const char *kind = json_string_value(json_object_get(value, "presentation"));
        if (!positive(value, "position", &item->position) || !kind) return false;
        if (!strcmp(kind, "number_only") && json_is_null(content)) item->presentation = OPTION_NUMBER_ONLY;
        else if (strcmp(kind, "content") || !document(content, &item->content)) return false;
    }
    return true;
}

static bool read_questions(json_t *values, int64_t before, bool review, ExamGroup *group)
{
    size_t count = json_array_size(values);
    if (!count || before < 0 || count > (uint64_t)(NQ_MAX_SAFE_INTEGER - before)) return false;
    group->questions = calloc(count, sizeof *group->questions);
    if (!group->questions) return false;
    for (size_t i = 0; i < count; ++i) {
        json_t *value = json_array_get(values, i);
        ExamQuestion *question = &group->questions[group->question_count++];
        question->position = before + (int64_t)i + 1;
        const int level = exam_enum(json_string_value(json_object_get(value, "jlpt_level")), exam_levels, 6);
        question->jlpt_level = level < 0 ? LEVEL_NONE : (JlptLevel)level;
        question->question_type = exam_type(json_string_value(json_object_get(value, "question_type")));
        json_t *prompt = json_object_get(value, "prompt");
        if (!json_is_object(prompt)) return false;
        json_t *explanation = json_object_get(prompt, "explanation");
        if (review && (!positive(value, "correct_option_position", &question->correct_option_position) ||
            (json_is_string(explanation) && !string(explanation, &question->explanation, false)))) return false;
        json_object_del(prompt, "explanation");
        if (!positive(value, "position", &question->position_in_group) ||
            !document(prompt, &question->prompt) ||
            !string(json_object_get(value, "target_ref_id"), &question->target_ref_id, true) ||
            !read_options(json_object_get(value, "options"), question)) return false;
    }
    return true;
}

static bool read_assets(json_t *values, ExamGroup *group)
{
    if (!json_is_array(values)) return false;
    size_t count = json_array_size(values);
    if (!count) return true;
    group->assets = calloc(count, sizeof *group->assets);
    if (!group->assets) return false;
    for (size_t i = 0; i < count; ++i) {
        json_t *value = json_array_get(values, i);
        AssetMetadata *asset = &group->assets[group->asset_count++];
        json_t *hash = json_object_get(value, "sha256");
        const char *kind = json_string_value(json_object_get(value, "kind"));
        if (!kind || (strcmp(kind, "audio") && strcmp(kind, "image")) ||
            json_string_length(hash) != 64 ||
            !positive(value, "byte_size", &asset->byte_size) ||
            !string(json_object_get(value, "id"), &asset->id, false) ||
            !string(json_object_get(value, "media_type"), &asset->media_type, false)) return false;
        asset->kind = !strcmp(kind, "audio") ? ASSET_AUDIO : ASSET_IMAGE;
        memcpy(asset->sha256, json_string_value(hash), 64);
    }
    return true;
}

static bool read_stimuli(json_t *values, ExamGroup *group)
{
    if (!json_is_array(values)) return false;
    size_t count = json_array_size(values);
    if (!count) return true;
    group->stimuli = calloc(count, sizeof *group->stimuli);
    if (!group->stimuli) return false;
    for (size_t i = 0; i < count; ++i) {
        json_t *value = json_array_get(values, i);
        Stimulus *item = &group->stimuli[group->stimulus_count++];
        if (!positive(value, "position", &item->position) ||
            !string(json_object_get(value, "label"), &item->label, true) ||
            !document(json_object_get(value, "content"), &item->content)) return false;
    }
    return true;
}

static bool read_group(sqlite3_stmt *stmt, bool review, ExamGroup *out)
{
    out->group_position = sqlite3_column_int64(stmt, 0);
    const char *text = (const char *)sqlite3_column_text(stmt, 1);
    json_t *value = text ? json_loadb(text, (size_t)sqlite3_column_bytes(stmt, 1), JSON_REJECT_DUPLICATES, NULL) : NULL;
    bool ok = value && document(json_object_get(value, "instructions"), &out->instructions) &&
        read_stimuli(json_object_get(value, "stimuli"), out) &&
        read_questions(json_object_get(value, "questions"), sqlite3_column_int64(stmt, 2), review, out) &&
        read_assets(json_object_get(value, "assets"), out);
    json_decref(value);
    return ok;
}

AppErrorCode exam_groups_page_tx(ServiceContext *services, int64_t user_id, const GroupPageInput *in, GroupPage *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!in || !out || in->exam_id <= 0 || in->section_position <= 0 ||
        in->after_group_position < 0 || in->limit < 1 || in->limit > 10)
        return exam_error(error, APP_INVALID_PAYLOAD);
    SectionList sections = {0};
    AppErrorCode code = exam_sections_load_tx(services, in->exam_id, &sections, NULL);
    if (code != APP_OK) return exam_error(error, code);
    GroupPage result = {.exam_id = in->exam_id};
    if ((uint64_t)in->section_position > sections.count) code = APP_SECTION_NOT_ACTIVE;
    else result.section = sections.items[in->section_position - 1];
    section_list_free(&sections);
    if (code != APP_OK) return exam_error(error, code);
    result.groups = calloc((size_t)in->limit, sizeof *result.groups);
    if (!result.groups) return exam_error(error, APP_INTERNAL_ERROR);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(services->db,
        "SELECT position,payload_json,before FROM (SELECT position,section_position,payload_json,coalesce(sum("
        "json_array_length(payload_json,'$.questions')) OVER (ORDER BY section_position,position "
        "ROWS BETWEEN UNBOUNDED PRECEDING AND 1 PRECEDING),0) AS before FROM attempt_groups WHERE exam_id=?1 AND user_id=?5) "
        "WHERE section_position=?2 AND position>?3 ORDER BY position LIMIT ?4", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, in->exam_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, in->section_position);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, in->after_group_position);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, in->limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 5, user_id);
    if (rc == SQLITE_OK)
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            if (result.count == (size_t)in->limit) {
                result.next_after_group_position = (NullableInt){true, result.groups[result.count - 1].group_position};
                rc = SQLITE_DONE;
                break;
            }
            if (!read_group(stmt, in->review, &result.groups[result.count++])) { rc = SQLITE_ERROR; break; }
        }
    sqlite3_finalize(stmt);
    code = exam_sql(rc);
    if (code == APP_OK) *out = result;
    else group_page_free(&result);
    return exam_error(error, code);
}
