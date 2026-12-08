#include "questions_internal.h"
#include "router.h"

static AppErrorCode read_page(const json_t *payload, Pagination *out)
{
    const json_t *limit = json_object_get(payload, "limit");
    const json_t *offset = json_object_get(payload, "offset");
    if ((limit && !json_is_integer(limit)) || (offset && !json_is_integer(offset)))
        return APP_INVALID_PAYLOAD;
    const PaginationInput filter = {
        .has_limit = limit != NULL, .has_offset = offset != NULL,
        .limit = json_integer_value(limit), .offset = json_integer_value(offset)
    };
    return validate_pagination(&filter, out);
}

static AppErrorCode page_response(const ProtocolRequest *request, int64_t now, Pagination page,
                                  bool more, json_t *items, ProtocolResponse *out, AppError *error)
{
    json_t *payload = json_pack("{s:O,s:I,s:I,s:b}", "items", items,
        "limit", (json_int_t)page.limit, "offset", (json_int_t)page.offset, "has_more", (int)more);
    if (!payload) return questions_result(error, APP_INTERNAL_ERROR);
    AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}

AppErrorCode handle_list_topics(ServiceContext *services, const RequestContext *context,
                               const ProtocolRequest *request, int64_t now, ProtocolResponse *out,
                               EventBatch *events, AppError *error)
{
    (void)events;
    Pagination page = {0};
    AppErrorCode code = read_page(request->payload, &page);
    TopicPage result = {0};
    if (code == APP_OK) code = topic_list(services, context, &page, &result, NULL);
    json_t *items = code == APP_OK ? json_array() : NULL;
    if (code == APP_OK && !items) code = APP_INTERNAL_ERROR;
    for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
        const Topic *topic = &result.items[i];
        json_t *item = json_pack("{s:I,s:s%}", "id", (json_int_t)topic->id,
                                "name", topic->name.data, topic->name.length);
        if (json_array_append_new(items, item) != 0) code = APP_INTERNAL_ERROR;
    }
    if (code == APP_OK) code = page_response(request, now, page, result.has_more, items, out, NULL);
    json_decref(items);
    topic_page_free(&result);
    return questions_result(error, code);
}

static AppErrorCode read_catalog_filter(const json_t *payload, CatalogFilter *filter)
{
    const json_t *level = json_object_get(payload, "jlpt_level");
    const char *text = json_string_value(level);
    if (!text || json_string_length(level) != 2 || text[0] != 'N' || text[1] < '1' || text[1] > '5')
        return APP_INVALID_PAYLOAD;
    filter->jlpt_level = (JlptLevel)(text[1] - '0');
    const json_t *topic = json_object_get(payload, "topic_id");
    if (!json_is_null(topic) && !json_is_integer(topic)) return APP_INVALID_PAYLOAD;
    filter->topic_id = (NullableInt){ json_is_integer(topic), json_integer_value(topic) };
    return read_page(payload, &filter->page);
}

AppErrorCode handle_list_question_types(ServiceContext *services, const RequestContext *context,
                                        const ProtocolRequest *request, int64_t now, ProtocolResponse *out,
                                        EventBatch *events, AppError *error)
{
    (void)events;
    CatalogFilter filter = {0};
    AppErrorCode code = read_catalog_filter(request->payload, &filter);
    QuestionTypePage result = {0};
    if (code == APP_OK) code = question_type_list_available(services, context, &filter, &result, NULL);
    json_t *items = code == APP_OK ? json_array() : NULL;
    if (code == APP_OK && !items) code = APP_INTERNAL_ERROR;
    for (size_t i = 0; code == APP_OK && i < result.count; ++i) {
        const AvailableQuestionType *type = &result.items[i];
        json_t *item = json_pack("{s:s,s:s,s:s,s:I,s:I,s:I,s:I,s:I,s:I,s:I}",
            "question_type", question_type_string(type->question_type), "category", category_names[type->category],
            "selection_unit", type->selection_unit == UNIT_GROUP ? "group" : "question",
            "available_count", (json_int_t)type->available_count,
            "level_1_count", (json_int_t)type->level_counts[0], "level_2_count", (json_int_t)type->level_counts[1],
            "level_3_count", (json_int_t)type->level_counts[2], "level_4_count", (json_int_t)type->level_counts[3],
            "level_5_count", (json_int_t)type->level_counts[4], "unrated_count", (json_int_t)type->unrated_count);
        if (json_array_append_new(items, item) != 0) code = APP_INTERNAL_ERROR;
    }
    if (code == APP_OK) code = page_response(request, now, filter.page, result.has_more, items, out, NULL);
    json_decref(items);
    question_type_page_free(&result);
    return questions_result(error, code);
}
