/** @file practice_repository.c
 * @brief Ghi đề luyện tập qua helper đề nháp dùng chung với phòng thi.
 */
#include "practice.h"
#include "../exam/exam_internal.h"

/**
 * @brief Tạo đề luyện tập nháp qua hàm ghi dùng chung với phòng thi.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode practice_exam_insert_tx(sqlite3 *db, int64_t user, const ExamConfig *config,
                                      int64_t *out, AppError *error)
{
    /* Trigger của exams tự thêm chủ sở hữu đúng một lần; không tạo mã phòng hoặc INSERT attempt riêng. */
    return exam_draft_insert_tx(db, MODE_PRACTICE, user, (StringView){0}, config, (NullableInt){0}, out, error);
}

/**
 * @brief Tạo đề luyện tập nháp theo mốc thời gian server của request.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode practice_exam_insert_at_tx(sqlite3 *db, int64_t user, const ExamConfig *config,
                                        int64_t now, int64_t *out, AppError *error)
{
    return exam_draft_insert_tx(db, MODE_PRACTICE, user, (StringView){0}, config,
                               (NullableInt){true,now}, out, error);
}
