#include "questions_internal.h"
#include "clock.h"
#include "permissions.h"

#include <stdlib.h>
#include <string.h>

const char *const section_codes[] = {
    "custom", "knowledge_reading", "vocabulary", "grammar_reading", "listening"
};
const char *const category_names[] = { "vocabulary", "grammar", "reading", "listening" };

AppErrorCode questions_result(AppError *error, AppErrorCode code)
{
    app_error_set(error, code);
    return code;
}

AppErrorCode questions_db_result(int rc)
{
    return rc == SQLITE_DONE ? APP_OK : database_sqlite_error_code(rc);
}

const char *jlpt_level_name(JlptLevel level)
{
    static const char *const names[] = { NULL, "N1", "N2", "N3", "N4", "N5" };
    return level >= LEVEL_N1 && level <= LEVEL_N5 ? names[level] : NULL;
}

static int lookup(const char *name, const char *const values[], size_t count)
{
    if (name != NULL) {
        for (size_t i = 0; i < count; ++i)
            if (strcmp(name, values[i]) == 0) return (int)i;
    }
    return -1;
}

static QuestionType question_type(const char *name)
{
    if (name != NULL) {
        for (QuestionType type = QUESTION_TYPE_NONE + 1; question_type_string(type); ++type)
            if (strcmp(name, question_type_string(type)) == 0) return type;
    }
    return QUESTION_TYPE_NONE;
}

static const char *column(sqlite3_stmt *stmt, int index)
{
    return (const char *)sqlite3_column_text(stmt, index);
}

static int bind_topic(sqlite3_stmt *stmt, int index, NullableInt topic)
{
    return topic.has_value ? sqlite3_bind_int64(stmt, index, topic.value) : sqlite3_bind_null(stmt, index);
}

static bool valid_topic(NullableInt topic)
{
    return !topic.has_value || (topic.value > 0 && topic.value <= NQ_MAX_SAFE_INTEGER);
}

static AppErrorCode catalog_begin(ServiceContext *services, const RequestContext *context, const Pagination *page)
{
    if (!services || !services->db || !context || !page || page->limit < 1 || page->limit > 100 ||
        page->offset < 0 || page->offset > NQ_MAX_SAFE_INTEGER) return APP_INVALID_PAYLOAD;
    int64_t now = clock_unix_seconds();
    if (now < 0) return APP_INTERNAL_ERROR;
    AppErrorCode code = database_begin_read(services->db);
    if (code != APP_OK) return code;
    User user = {0};
    code = require_authenticated_tx(services, context, now, &user, NULL);
    user_free(&user);
    if (code != APP_OK) database_rollback(services->db);
    return code;
}

static AppErrorCode catalog_finish(sqlite3 *db, AppErrorCode code)
{
    if (code == APP_OK) code = database_commit(db);
    if (code != APP_OK) database_rollback(db);
    return code;
}

AppErrorCode topic_list(ServiceContext *services, const RequestContext *context,
                       const Pagination *page, TopicPage *out, AppError *error)
{
    if (!out) return questions_result(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = catalog_begin(services, context, page);
    if (code != APP_OK) return questions_result(error, code);
    TopicPage result = { .page = *page, .items = calloc((size_t)page->limit, sizeof *result.items) };
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(services->db,
        "SELECT id,name FROM topics ORDER BY id LIMIT ?1 OFFSET ?2", -1, &stmt, NULL) : SQLITE_NOMEM;
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, page->limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, page->offset);
    if (rc == SQLITE_OK) {
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            if (result.count == (size_t)page->limit) { result.has_more = true; rc = SQLITE_DONE; break; }
            const char *name = column(stmt, 1);
            size_t length = (size_t)sqlite3_column_bytes(stmt, 1);
            Topic *item = &result.items[result.count];
            item->id = sqlite3_column_int64(stmt, 0);
            if (!name || item->id < 1 || item->id > NQ_MAX_SAFE_INTEGER) { rc = SQLITE_ERROR; break; }
            item->name.data = malloc(length + 1);
            if (!item->name.data) { rc = SQLITE_NOMEM; break; }
            memcpy(item->name.data, name, length + 1);
            item->name.length = length;
            ++result.count;
        }
    }
    sqlite3_finalize(stmt);
    code = catalog_finish(services->db, questions_db_result(rc));
    if (code == APP_OK) *out = result;
    else topic_page_free(&result);
    return questions_result(error, code);
}

AppErrorCode question_type_list_available(ServiceContext *services, const RequestContext *context,
                                          const CatalogFilter *filter, QuestionTypePage *out, AppError *error)
{
    if (!out || !filter || !jlpt_level_name(filter->jlpt_level) || !valid_topic(filter->topic_id))
        return questions_result(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = catalog_begin(services, context, &filter->page);
    if (code != APP_OK) return questions_result(error, code);
    QuestionTypePage result = { .page = filter->page,
        .items = calloc((size_t)filter->page.limit, sizeof *result.items) };
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(services->db,
        "SELECT question_type,category,selection_unit,count(*),"
        "count(CASE WHEN selection_difficulty=1 THEN 1 END),"
        "count(CASE WHEN selection_difficulty=2 THEN 1 END),"
        "count(CASE WHEN selection_difficulty=3 THEN 1 END),"
        "count(CASE WHEN selection_difficulty=4 THEN 1 END),"
        "count(CASE WHEN selection_difficulty=5 THEN 1 END),"
        "count(*)-count(selection_difficulty) FROM bank_ready_groups "
        "WHERE jlpt_level=?1 AND (?2 IS NULL OR topic_id=?2) "
        "AND (selection_unit='group' OR question_count=1) "
        "GROUP BY question_type,category,selection_unit,type_position ORDER BY type_position "
        "LIMIT ?3 OFFSET ?4", -1, &stmt, NULL) : SQLITE_NOMEM;
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, jlpt_level_name(filter->jlpt_level), -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = bind_topic(stmt, 2, filter->topic_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, filter->page.limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, filter->page.offset);
    if (rc == SQLITE_OK) {
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            if (result.count == (size_t)filter->page.limit) { result.has_more = true; rc = SQLITE_DONE; break; }
            const int category = lookup(column(stmt, 1), category_names, 4);
            AvailableQuestionType item = {
                .question_type = question_type(column(stmt, 0)), .category = (Category)category,
                .selection_unit = strcmp(column(stmt, 2), "group") == 0 ? UNIT_GROUP : UNIT_QUESTION,
                .available_count = sqlite3_column_int64(stmt, 3), .unrated_count = sqlite3_column_int64(stmt, 9)
            };
            if (category < 0 || !item.question_type) { rc = SQLITE_ERROR; break; }
            for (int i = 0; i < 5; ++i) item.level_counts[i] = sqlite3_column_int64(stmt, 4 + i);
            result.items[result.count++] = item;
        }
    }
    sqlite3_finalize(stmt);
    code = catalog_finish(services->db, questions_db_result(rc));
    if (code == APP_OK) *out = result;
    else question_type_page_free(&result);
    return questions_result(error, code);
}

AppErrorCode exam_sections_build_tx(ServiceContext *services, const ExamConfig *config,
                                   SectionList *out, AppError *error)
{
    if (!services || !services->db || sqlite3_get_autocommit(services->db))
        return questions_result(error, APP_INVALID_STATE);
    if (!config || !out) return questions_result(error, APP_INVALID_PAYLOAD);
    if (config->exam_format == FORMAT_CUSTOM) {
        if (!config->duration_seconds.has_value || config->duration_seconds.value <= 0 ||
            config->duration_seconds.value > NQ_MAX_SAFE_INTEGER)
            return questions_result(error, APP_INVALID_PAYLOAD);
        Section *section = malloc(sizeof *section);
        if (!section) return questions_result(error, APP_INTERNAL_ERROR);
        *section = (Section){ 1, SECTION_CUSTOM, config->duration_seconds.value, 0 };
        *out = (SectionList){ section, 1 };
        return questions_result(error, APP_OK);
    }
    const char *level = jlpt_level_name(config->jlpt_level);
    if (!level || config->exam_format != FORMAT_JLPT) return questions_result(error, APP_INVALID_PAYLOAD);
    SectionList result = { .items = calloc(3, sizeof *result.items) };
    if (!result.items) return questions_result(error, APP_INTERNAL_ERROR);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(services->db, "SELECT position,section_code,duration_seconds "
        "FROM jlpt_test_sections WHERE jlpt_level=?1 ORDER BY position", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, level, -1, SQLITE_STATIC);
    int64_t offset = 0;
    if (rc == SQLITE_OK) {
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            const int section = lookup(column(stmt, 1), section_codes, 5);
            const int64_t duration = sqlite3_column_int64(stmt, 2);
            if (result.count == 3 || section <= SECTION_CUSTOM ||
                sqlite3_column_int64(stmt, 0) != (int64_t)result.count + 1 ||
                duration <= 0 || duration > NQ_MAX_SAFE_INTEGER - offset) { rc = SQLITE_ERROR; break; }
            result.items[result.count] = (Section){ (int64_t)result.count + 1, (SectionCode)section, duration, offset };
            ++result.count;
            offset += duration;
        }
    }
    sqlite3_finalize(stmt);
    AppErrorCode code = questions_db_result(rc);
    if (code == APP_OK && result.count == 0) code = APP_INTERNAL_ERROR;
    if (code == APP_OK && config->duration_seconds.has_value && config->duration_seconds.value != offset)
        code = APP_INVALID_PAYLOAD;
    if (code == APP_OK) *out = result;
    else section_list_free(&result);
    return questions_result(error, code);
}

AppErrorCode question_candidates_load_tx(ServiceContext *services, const ExamConfig *config,
                                         const SectionList *sections, CandidateList *out, AppError *error)
{
    if (!services || !services->db || sqlite3_get_autocommit(services->db))
        return questions_result(error, APP_INVALID_STATE);
    if (!config || !sections || !sections->items || sections->count < 1 || sections->count > 3 || !out)
        return questions_result(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(services->db,
        "SELECT group_id,coalesce(type_position,0),question_type,selection_unit,selection_difficulty,"
        "question_count,easy_count,level_2_count,medium_count,level_4_count,hard_count,"
        "CASE WHEN ?3=0 THEN 1 ELSE s.position END "
        "FROM bank_ready_groups AS g LEFT JOIN jlpt_section_categories AS m"
        " ON ?3=1 AND m.category=g.category LEFT JOIN jlpt_test_sections AS s"
        " ON s.section_code=m.section_code AND s.jlpt_level=?1 "
        "WHERE (?1 IS NULL OR g.jlpt_level=?1) AND (?2 IS NULL OR g.topic_id=?2) "
        "AND (?3=0 OR (jlpt_options_valid AND s.position IS NOT NULL)) "
        "AND (?4=0 OR g.selection_unit='group' OR g.question_count=1) "
        "AND (?4=1 OR (g.easy_count<=?5 AND g.level_2_count<=?6 AND g.medium_count<=?7 "
        "AND g.level_4_count<=?8 AND g.hard_count<=?9)) ORDER BY group_id",
        -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, jlpt_level_name(config->jlpt_level), -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = bind_topic(stmt, 2, config->topic_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 3, config->exam_format == FORMAT_JLPT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 4, config->selection_mode == SELECT_BY_TYPE);
    /* A group exceeding any quota can never belong to an exact-quota selection. */
    for (int i = 0; rc == SQLITE_OK && i < 5; ++i)
        rc = sqlite3_bind_int64(stmt, 5 + i, config->difficulty_quotas[i]);
    CandidateList result = {0};
    size_t capacity = 0;
    if (rc == SQLITE_OK) {
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            const char *unit = column(stmt, 3);
            GroupCandidate group = {
                .group_id = sqlite3_column_int64(stmt, 0), .type_position = sqlite3_column_int64(stmt, 1),
                .question_type = question_type(column(stmt, 2)),
                .selection_unit = unit && strcmp(unit, "group") == 0 ? UNIT_GROUP : UNIT_QUESTION,
                .selection_difficulty = { sqlite3_column_type(stmt, 4) != SQLITE_NULL, sqlite3_column_int64(stmt, 4) },
                .question_count = sqlite3_column_int64(stmt, 5), .section_position = sqlite3_column_int64(stmt, 11)
            };
            if (group.group_id <= 0 || group.section_position < 1 || group.section_position > (int64_t)sections->count) {
                rc = SQLITE_ERROR; break;
            }
            for (int i = 0; i < 5; ++i) group.difficulty_counts[i] = sqlite3_column_int64(stmt, 6 + i);
            if (result.count == capacity) {
                if (capacity > SIZE_MAX / 2 / sizeof *result.items) { rc = SQLITE_NOMEM; break; }
                capacity = capacity ? 2 * capacity : 32;
                GroupCandidate *items = realloc(result.items, capacity * sizeof *items);
                if (!items) { rc = SQLITE_NOMEM; break; }
                result.items = items;
            }
            result.items[result.count++] = group;
        }
    }
    sqlite3_finalize(stmt);
    AppErrorCode code = questions_db_result(rc);
    if (code == APP_OK) *out = result;
    else candidate_list_free(&result);
    return questions_result(error, code);
}
