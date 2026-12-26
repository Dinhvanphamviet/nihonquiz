/* T15.1 - Đinh Văn Phạm Việt: tiện ích nội bộ của module đọc lịch sử cá nhân. */
#ifndef NIHONQUIZ_HISTORY_INTERNAL_H
#define NIHONQUIZ_HISTORY_INTERNAL_H
#include "history.h"
#include "database.h"
#include "permissions.h"
#include "protocol.h"
#include "service_context.h"

/**
 * @brief Đặt lỗi tĩnh an toàn, không chuyển lỗi SQLite hoặc đường dẫn ra giao thức.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static inline AppErrorCode history_error(AppError *error, AppErrorCode code)
{
    /*
     * Bước 1: Chuyển code cho app_error_set để điền AppError.
     * Bước 2: Trả cùng mã cho caller xử lý giao dịch và phản hồi.
     */
    app_error_set(error, code); return code;
}

extern const char *const history_modes[];
extern const char *const history_statuses[];
extern const char *const history_reasons[];
bool my_exams_filter_valid(const MyExamsFilter *filter);
bool history_filter_valid(const HistoryFilter *filter);
#endif
