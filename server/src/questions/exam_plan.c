#include "questions_internal.h"

#include <stdlib.h>
#include <string.h>

static bool transaction_open(const ServiceContext *services)
{
    return services && services->db && !sqlite3_get_autocommit(services->db);
}

static AppErrorCode check_catalog_entry(sqlite3 *db, const char *sql, int64_t id,
                                       const char *level, const char *type)
{
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc == SQLITE_OK) {
        rc = level ? sqlite3_bind_text(stmt, 1, level, -1, SQLITE_STATIC)
                   : sqlite3_bind_int64(stmt, 1, id);
    }
    if (rc == SQLITE_OK && type) rc = sqlite3_bind_text(stmt, 2, type, -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) return APP_INVALID_PAYLOAD;
    return rc == SQLITE_ROW ? APP_OK : questions_db_result(rc);
}

AppErrorCode exam_config_validate_tx(ServiceContext *services, const ExamConfig *input,
                                    ExamConfig *out, AppError *error)
{
    if (!transaction_open(services)) return questions_result(error, APP_INVALID_STATE);
    if (!input || !out || (input->exam_format != FORMAT_CUSTOM && input->exam_format != FORMAT_JLPT) ||
        (input->selection_mode != SELECT_TOTAL && input->selection_mode != SELECT_BY_TYPE) ||
        (input->jlpt_level != LEVEL_NONE && !jlpt_level_name(input->jlpt_level)))
        return questions_result(error, APP_INVALID_PAYLOAD);
    const char *level = jlpt_level_name(input->jlpt_level);
    if ((input->exam_format == FORMAT_JLPT && (!level || input->selection_mode != SELECT_TOTAL)) ||
        (input->selection_mode == SELECT_BY_TYPE && (!level || !input->type_quotas || !input->type_quota_count)) ||
        (input->selection_mode == SELECT_TOTAL && (input->type_quota_count || input->type_quotas)))
        return questions_result(error, APP_INVALID_PAYLOAD);

    int64_t total = 0;
    for (int i = 0; i < 5; ++i) {
        const int64_t quantity = input->difficulty_quotas[i];
        if (quantity < 0 || quantity > NQ_MAX_SAFE_INTEGER - total)
            return questions_result(error, APP_INVALID_PAYLOAD);
        total += quantity;
    }
    if ((input->selection_mode == SELECT_TOTAL) != (total > 0))
        return questions_result(error, APP_INVALID_PAYLOAD);
    if (input->topic_id.has_value) {
        if (input->topic_id.value <= 0 || input->topic_id.value > NQ_MAX_SAFE_INTEGER)
            return questions_result(error, APP_INVALID_PAYLOAD);
        AppErrorCode code = check_catalog_entry(services->db, "SELECT 1 FROM topics WHERE id=?1",
                                                input->topic_id.value, NULL, NULL);
        if (code != APP_OK) return questions_result(error, code);
    }

    /* Mỗi dạng có tối đa sáu quota khác nhau: wildcard và năm độ khó. */
    bool seen[QUESTION_LISTENING_INTEGRATED + 1][6] = {{false}};
    for (size_t i = 0; i < input->type_quota_count; ++i) {
        const TypeQuota *quota = &input->type_quotas[i];
        const char *type = question_type_string(quota->question_type);
        if (!type || quota->quantity <= 0 || quota->quantity > NQ_MAX_SAFE_INTEGER - total ||
            (quota->difficulty.has_value && (quota->difficulty.value < 1 || quota->difficulty.value > 5)))
            return questions_result(error, APP_INVALID_PAYLOAD);
        const size_t difficulty = quota->difficulty.has_value ? (size_t)quota->difficulty.value : 0;
        if (seen[quota->question_type][difficulty]) return questions_result(error, APP_INVALID_PAYLOAD);
        seen[quota->question_type][difficulty] = true;
        total += quota->quantity;
        AppErrorCode code = check_catalog_entry(services->db,
            "SELECT 1 FROM jlpt_level_question_types WHERE jlpt_level=?1 AND question_type=?2",
            0, level, type);
        if (code != APP_OK) return questions_result(error, code);
    }

    SectionList sections = {0};
    AppErrorCode code = exam_sections_build_tx(services, input, &sections, error);
    if (code != APP_OK) return code;
    const Section *last = &sections.items[sections.count - 1];
    ExamConfig result = *input;
    result.duration_seconds = (NullableInt){ true, last->start_offset_seconds + last->duration_seconds };
    section_list_free(&sections);
    if (result.type_quota_count) {
        size_t bytes = result.type_quota_count * sizeof *result.type_quotas;
        result.type_quotas = malloc(bytes);
        if (!result.type_quotas) return questions_result(error, APP_INTERNAL_ERROR);
        memcpy(result.type_quotas, input->type_quotas, bytes);
    }
    *out = result;
    return questions_result(error, APP_OK);
}

static AppErrorCode copy_snapshot(sqlite3_stmt *stmt, int64_t group_id, OwnedString *out)
{
    int rc = sqlite3_reset(stmt);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, group_id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) return APP_INSUFFICIENT_QUESTIONS;
    if (rc != SQLITE_ROW) return questions_db_result(rc);
    const char *json = (const char *)sqlite3_column_text(stmt, 0);
    const size_t length = (size_t)sqlite3_column_bytes(stmt, 0);
    if (!json) return APP_INTERNAL_ERROR;
    char *copy = malloc(length + 1);
    if (!copy) return APP_INTERNAL_ERROR;
    memcpy(copy, json, length + 1);
    *out = (OwnedString){ copy, length };
    return APP_OK;
}

static AppErrorCode tally_group(const CandidateList *candidates, int64_t group_id, ExamPlan *plan)
{
    /* Repository trả ứng viên theo group_id. */
    size_t low = 0, high = candidates->count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (candidates->items[middle].group_id < group_id) low = middle + 1;
        else high = middle;
    }
    if (low == candidates->count || candidates->items[low].group_id != group_id)
        return APP_INTERNAL_ERROR;
    const GroupCandidate *group = &candidates->items[low];
    if (group->question_count > NQ_MAX_SAFE_INTEGER - plan->question_count) return APP_INVALID_PAYLOAD;
    plan->question_count += group->question_count;
    for (int i = 0; i < 5; ++i) plan->difficulty_counts[i] += group->difficulty_counts[i];
    return APP_OK;
}

AppErrorCode exam_plan_build_tx(ServiceContext *services, const ExamConfig *input, ExamPlan *out, AppError *error)
{
    if (!transaction_open(services)) return questions_result(error, APP_INVALID_STATE);
    if (!out) return questions_result(error, APP_INVALID_PAYLOAD);
    ExamConfig config = {0};
    SectionList sections = {0};
    CandidateList candidates = {0};
    GroupSelection selected = {0};
    ExamPlan plan = {0};
    AppErrorCode code = exam_config_validate_tx(services, input, &config, NULL);
    if (code == APP_OK) code = exam_sections_build_tx(services, &config, &sections, NULL);
    if (code == APP_OK) code = question_candidates_load_tx(services, &config, &sections, &candidates, NULL);
    if (code == APP_OK) {
        code = config.selection_mode == SELECT_TOTAL
            ? select_groups_total(&candidates, config.difficulty_quotas, sections.count, &selected, NULL)
            : select_groups_by_type(&candidates, config.type_quotas, config.type_quota_count, &selected, NULL);
    }
    if (code == APP_OK) {
        plan.sections = sections.items;
        plan.section_count = sections.count;
        sections = (SectionList){0};
        plan.groups = calloc(selected.count, sizeof *plan.groups);
        if (!plan.groups) code = APP_INTERNAL_ERROR;
    }
    sqlite3_stmt *stmt = NULL;
    if (code == APP_OK)
        code = questions_db_result(sqlite3_prepare_v2(services->db,
            "SELECT payload_json FROM bank_group_payloads WHERE group_id=?1", -1, &stmt, NULL));
    for (size_t i = 0; code == APP_OK && i < selected.count; ++i) {
        PlannedGroup *group = &plan.groups[plan.group_count++];
        group->placement = selected.items[i];
        code = copy_snapshot(stmt, group->placement.group_id, &group->snapshot_json);
        if (code == APP_OK) code = tally_group(&candidates, group->placement.group_id, &plan);
    }
    sqlite3_finalize(stmt);
    if (code == APP_OK) code = exam_plan_validate_payload_sizes(&plan, NULL);
    group_selection_free(&selected);
    candidate_list_free(&candidates);
    section_list_free(&sections);
    exam_config_free(&config);
    if (code == APP_OK) *out = plan;
    else exam_plan_free(&plan);
    return questions_result(error, code);
}

/* Tính giới hạn frame theo phản hồi xem lại, bao gồm các trường chỉ mở sau khi nộp. */
static json_t *public_question(json_t *question)
{
    json_t *prompt = json_object_get(question, "prompt");
    json_t *explanation = json_object_get(prompt, "explanation");
    json_t *visible_prompt = json_pack("{s:O}", "blocks", json_object_get(prompt, "blocks"));
    json_t *visible = json_pack("{s:I,s:O,s:O,s:O,s:o,s:O,s:O,s:O}",
        "position", (json_int_t)NQ_MAX_SAFE_INTEGER,
        "position_in_group", json_object_get(question, "position"),
        "jlpt_level", json_object_get(question, "jlpt_level"),
        "question_type", json_object_get(question, "question_type"),
        "prompt", visible_prompt,
        "target_ref_id", json_object_get(question, "target_ref_id"),
        "options", json_object_get(question, "options"),
        "correct_option_position", json_object_get(question, "correct_option_position"));
    if (visible && json_string_length(explanation) && json_object_set(visible, "explanation", explanation)) {
        json_decref(visible);
        return NULL;
    }
    return visible;
}

static json_t *public_asset(json_t *asset)
{
    return json_pack("{s:O,s:O,s:O,s:O,s:O}",
        "id", json_object_get(asset, "id"), "kind", json_object_get(asset, "kind"),
        "media_type", json_object_get(asset, "media_type"), "sha256", json_object_get(asset, "sha256"),
        "byte_size", json_object_get(asset, "byte_size"));
}

static json_t *project_array(json_t *source, json_t *(*project)(json_t *))
{
    if (!json_is_array(source)) return NULL;
    json_t *out = json_array();
    if (!out) return NULL;
    size_t i;
    json_t *item;
    json_array_foreach(source, i, item) {
        if (json_array_append_new(out, project(item)) != 0) {
            json_decref(out);
            return NULL;
        }
    }
    return out;
}

AppErrorCode exam_plan_group_fits(StringView source, int64_t position, const Section *section)
{
    if (!source.data || !section || (unsigned)section->section_code > SECTION_LISTENING)
        return APP_INVALID_PAYLOAD;
    json_t *snapshot = json_loadb(source.data, source.length, JSON_REJECT_DUPLICATES, NULL);
    if (!json_is_object(snapshot)) { json_decref(snapshot); return APP_INVALID_PAYLOAD; }
    json_t *questions = project_array(json_object_get(snapshot, "questions"), public_question);
    json_t *assets = project_array(json_object_get(snapshot, "assets"), public_asset);
    json_t *visible = json_pack("{s:I,s:O,s:O,s:O,s:O}",
        "group_position", (json_int_t)position,
        "instructions", json_object_get(snapshot, "instructions"),
        "stimuli", json_object_get(snapshot, "stimuli"), "questions", questions, "assets", assets);
    json_decref(questions);
    json_decref(assets);
    json_decref(snapshot);
    if (!visible) return APP_INTERNAL_ERROR;

    /* Dự phòng độ dài lớn nhất của request_id, timestamps, ID và cursor. */
    char request_id[NQ_MAX_REQUEST_ID_BYTES + 1];
    memset(request_id, 'x', sizeof request_id - 1);
    request_id[sizeof request_id - 1] = '\0';
    const json_int_t max = NQ_MAX_SAFE_INTEGER;
    json_t *envelope = json_pack("{s:i,s:s,s:s,s:s,s:b,s:I,s:{s:I,s:{s:I,s:s,s:I,s:I},s:[O],s:I}}",
        "version", NQ_PROTOCOL_VERSION, "type", "response", "request_id", request_id,
        "action", "GET_EXAM_SECTION", "ok", 1, "server_time", max, "payload", "exam_id", max,
        "section", "position", (json_int_t)section->position, "section_code", section_codes[section->section_code],
        "duration_seconds", (json_int_t)section->duration_seconds, "start_offset_seconds", (json_int_t)section->start_offset_seconds,
        "groups", visible, "next_after_group_position", max);
    json_decref(visible);
    if (!envelope) return APP_INTERNAL_ERROR;
    size_t bytes = json_dumpb(envelope, NULL, 0, JSON_COMPACT);
    json_decref(envelope);
    return !bytes ? APP_INTERNAL_ERROR : bytes > NQ_MAX_FRAME_BYTES ? APP_PAYLOAD_TOO_LARGE : APP_OK;
}

AppErrorCode exam_plan_validate_payload_sizes(const ExamPlan *plan, AppError *error)
{
    if (!plan || !plan->sections || !plan->groups || !plan->section_count || !plan->group_count ||
        plan->section_count > 3) return questions_result(error, APP_INVALID_PAYLOAD);
    int64_t positions[3] = {0};
    for (size_t i = 0; i < plan->section_count; ++i) {
        if (plan->sections[i].position != (int64_t)i + 1 ||
            (unsigned)plan->sections[i].section_code > SECTION_LISTENING)
            return questions_result(error, APP_INVALID_PAYLOAD);
    }
    for (size_t i = 0; i < plan->group_count; ++i) {
        const PlannedGroup *group = &plan->groups[i];
        const int64_t section = group->placement.section_position;
        if (section < 1 || section > (int64_t)plan->section_count || group->placement.group_id < 1 ||
            group->placement.position != ++positions[section - 1])
            return questions_result(error, APP_INVALID_PAYLOAD);
        AppErrorCode code = exam_plan_group_fits((StringView){group->snapshot_json.data, group->snapshot_json.length},
                                                group->placement.position, &plan->sections[section - 1]);
        if (code != APP_OK) return questions_result(error, code);
    }
    for (size_t i = 0; i < plan->section_count; ++i)
        if (!positions[i]) return questions_result(error, APP_INVALID_PAYLOAD);
    return questions_result(error, APP_OK);
}

static int try_store(sqlite3 *db, int64_t exam_id, const ExamPlan *plan)
{
    const char *const statements[] = {
        "DELETE FROM exam_groups WHERE exam_id=?1",
        "DELETE FROM exam_sections WHERE exam_id=?1",
        "INSERT INTO exam_sections(exam_id,position,section_code,duration_seconds) VALUES(?1,?2,?3,?4)",
        "INSERT INTO exam_groups(exam_id,section_position,position,group_id,payload_json) "
        "SELECT ?1,?2,?3,group_id,payload_json FROM bank_group_payloads WHERE group_id=?4 AND payload_json=?5"
    };
    for (size_t step = 0; step < sizeof statements / sizeof statements[0]; ++step) {
        sqlite3_stmt *stmt = NULL;
        int rc = sqlite3_prepare_v2(db, statements[step], -1, &stmt, NULL);
        const size_t count = step < 2 ? 1 : step == 2 ? plan->section_count : plan->group_count;
        for (size_t i = 0; rc == SQLITE_OK && i < count; ++i) {
            rc = sqlite3_bind_int64(stmt, 1, exam_id);
            if (rc == SQLITE_OK && step == 2) {
                const Section *section = &plan->sections[i];
                rc = sqlite3_bind_int64(stmt, 2, section->position);
                if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 3, section_codes[section->section_code], -1, SQLITE_STATIC);
                if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, section->duration_seconds);
            }
            if (rc == SQLITE_OK && step == 3) {
                const PlannedGroup *group = &plan->groups[i];
                rc = sqlite3_bind_int64(stmt, 2, group->placement.section_position);
                if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, group->placement.position);
                if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, group->placement.group_id);
                if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 5, group->snapshot_json.data,
                    group->snapshot_json.length, SQLITE_STATIC, SQLITE_UTF8);
            }
            if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
            if (rc == SQLITE_DONE) rc = step == 3 && sqlite3_changes(db) != 1 ? SQLITE_NOTFOUND : sqlite3_reset(stmt);
        }
        sqlite3_finalize(stmt);
        if (rc != SQLITE_OK) return rc;
    }
    return SQLITE_OK;
}

AppErrorCode exam_plan_store_tx(ServiceContext *services, int64_t exam_id, const ExamPlan *plan, AppError *error)
{
    if (!transaction_open(services)) return questions_result(error, APP_INVALID_STATE);
    if (exam_id < 1 || exam_id > NQ_MAX_SAFE_INTEGER) return questions_result(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = exam_plan_validate_payload_sizes(plan, NULL);
    if (code != APP_OK) return questions_result(error, code);
    sqlite3 *db = services->db;
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT started_at,closed_at FROM exams WHERE id=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, exam_id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) code = APP_EXAM_NOT_FOUND;
    else if (rc != SQLITE_ROW) code = questions_db_result(rc);
    else if (sqlite3_column_type(stmt, 0) != SQLITE_NULL || sqlite3_column_type(stmt, 1) != SQLITE_NULL)
        code = APP_INVALID_STATE;
    sqlite3_finalize(stmt);
    if (code != APP_OK) return questions_result(error, code);

    /* Savepoint bảo toàn draft cũ và không kết thúc transaction của bên gọi. */
    rc = sqlite3_exec(db, "SAVEPOINT nq_store_plan", NULL, NULL, NULL);
    if (rc != SQLITE_OK) return questions_result(error, questions_db_result(rc));
    rc = try_store(db, exam_id, plan);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "RELEASE nq_store_plan", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        const int rolled_back = sqlite3_exec(db, "ROLLBACK TO nq_store_plan", NULL, NULL, NULL);
        const int released = sqlite3_exec(db, "RELEASE nq_store_plan", NULL, NULL, NULL);
        if (rolled_back != SQLITE_OK || released != SQLITE_OK) rc = SQLITE_ERROR;
    }
    return questions_result(error, rc == SQLITE_NOTFOUND ? APP_INSUFFICIENT_QUESTIONS : questions_db_result(rc));
}
