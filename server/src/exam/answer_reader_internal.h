/* T10 - Đinh Văn Phạm Việt: tiện ích riêng của truy vấn lựa chọn cá nhân theo revision. */
#ifndef NIHONQUIZ_ANSWER_READER_INTERNAL_H
#define NIHONQUIZ_ANSWER_READER_INTERNAL_H
#include "answer_reader.h"
#include "database.h"
#include "permissions.h"
#include "protocol.h"
#include "service_context.h"

/**
 * @brief Tính hoặc chuyển bộ đọc đáp án lỗi dùng trong luồng làm và chấm bài thi.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static inline AppErrorCode answer_reader_error(AppError *error, AppErrorCode code)
{
    /*
     * Bước 1: Chuyển code cho app_error_set để điền AppError.
     * Bước 2: Trả nguyên code để caller phân biệt thành công và lỗi đọc đáp án.
     */
    app_error_set(error, code); return code;
}

bool answer_reader_input_valid(const AnswerPageInput *input);
#endif
