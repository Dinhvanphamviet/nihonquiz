#include "errors.h"
#include <stddef.h>

const char *app_error_code_string(AppErrorCode code)
{
    switch (code) {
    case APP_OK: return NULL;
#define APP_ERROR_CASE(name) case APP_##name: return #name;
    APP_ERROR_CODES(APP_ERROR_CASE)
#undef APP_ERROR_CASE
    default: return "INTERNAL_ERROR";
    }
}

void app_error_set(AppError *error, AppErrorCode code)
{
    if (error == NULL) return;
    *error = (AppError){ .code = code, .message = code == APP_OK ? NULL : "Request failed" };
}
