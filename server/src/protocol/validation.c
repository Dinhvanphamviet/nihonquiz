#include "protocol.h"

AppErrorCode validate_safe_integer(int64_t value, int64_t min, int64_t max)
{
    if (min < -NQ_MAX_SAFE_INTEGER || max > NQ_MAX_SAFE_INTEGER || min > max ||
        value < min || value > max) return APP_INVALID_PAYLOAD;
    return APP_OK;
}

AppErrorCode protocol_read_integer(const json_t *object, const char *field, bool required,
                                   int64_t min, int64_t max, bool *present, int64_t *out)
{
    if (present != NULL) *present = false;
    if (out != NULL) *out = 0;
    if (!json_is_object(object) || field == NULL || present == NULL || out == NULL)
        return APP_INVALID_PAYLOAD;
    const json_t *value = json_object_get(object, field);
    if (value == NULL) return required ? APP_INVALID_PAYLOAD : APP_OK;
    if (!json_is_integer(value)) return APP_INVALID_PAYLOAD;
    int64_t number = json_integer_value(value);
    AppErrorCode code = validate_safe_integer(number, min, max);
    if (code != APP_OK) return code;
    *present = true;
    *out = number;
    return APP_OK;
}

AppErrorCode validate_pagination(const PaginationInput *input, Pagination *out)
{
    if (out != NULL) *out = (Pagination){0};
    if (input == NULL || out == NULL) return APP_INVALID_PAYLOAD;
    int64_t limit = input->has_limit ? input->limit : 20;
    int64_t offset = input->has_offset ? input->offset : 0;
    if (validate_safe_integer(limit, 1, 100) != APP_OK ||
        validate_safe_integer(offset, 0, NQ_MAX_SAFE_INTEGER) != APP_OK)
        return APP_INVALID_PAYLOAD;
    *out = (Pagination){ .limit = limit, .offset = offset };
    return APP_OK;
}

AppErrorCode validate_cursor_page(bool has_cursor, int64_t cursor, bool has_limit, int64_t limit,
                                  int64_t default_limit, int64_t maximum_limit,
                                  int64_t *out_cursor, int64_t *out_limit)
{
    if (out_cursor != NULL) *out_cursor = 0;
    if (out_limit != NULL) *out_limit = 0;
    if (out_cursor == NULL || out_limit == NULL ||
        validate_safe_integer(maximum_limit, 1, NQ_MAX_SAFE_INTEGER) != APP_OK ||
        validate_safe_integer(default_limit, 1, maximum_limit) != APP_OK) return APP_INVALID_PAYLOAD;
    int64_t chosen_cursor = has_cursor ? cursor : 0;
    int64_t chosen_limit = has_limit ? limit : default_limit;
    if (validate_safe_integer(chosen_cursor, 0, NQ_MAX_SAFE_INTEGER) != APP_OK ||
        validate_safe_integer(chosen_limit, 1, maximum_limit) != APP_OK) return APP_INVALID_PAYLOAD;
    *out_cursor = chosen_cursor;
    *out_limit = chosen_limit;
    return APP_OK;
}
