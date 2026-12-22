#include "errors.h"
#include <stddef.h>

/**
 * @brief Tính hoặc chuyển <code>app</code> lỗi mã chuỗi dùng trong kiểu dữ liệu dùng chung.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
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

/**
 * @brief Đặt <code>app</code> lỗi.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 */
void app_error_set(AppError *error, AppErrorCode code)
{
    if (error == NULL) return;
    *error = (AppError){ .code = code, .message = code == APP_OK ? NULL : "Request failed" };
}
