/** @file practice_repository.c
 * @brief Ghi đề luyện tập qua helper đề nháp dùng chung với phòng thi.
 */
#include "practice.h"
#include "../exam/exam_internal.h"

/**
 * @brief Tạo đề luyện tập nháp qua hàm ghi dùng chung với phòng thi.
 *
 * @par Phạm vi sử dụng
 * Được gọi trực tiếp trong server/tests/practice_test.c.
 * START_PRACTICE dùng repo_start_practice_insert_exam_tx() để truyền thời điểm tạo đề.
 *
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
AppErrorCode repo_insert_practice_exam_tx(sqlite3 *db, int64_t user, const ExamConfig *config,
                                      int64_t *out, AppError *error)
{
    /*
     * Bước 1: Chuẩn bị lời gọi tạo bản nháp ở MODE_PRACTICE, mã phòng rỗng và không chỉ định thời
     * gian.
     * Bước 2: Ủy quyền INSERT cho repo_insert_exam_draft_tx; trigger thêm chủ sở hữu và helper trả ID hoặc
     * lỗi.
     */
    /* Trigger của exams tự thêm chủ sở hữu đúng một lần; không tạo mã phòng hoặc INSERT attempt riêng. */
    return repo_insert_exam_draft_tx(db, MODE_PRACTICE, user, (StringView){0}, config, (NullableInt){0}, out, error);
}

/**
 * @brief Tạo đề luyện tập nháp theo mốc thời gian server của request.
 *
 * @par Luồng Client → Server — startPractice() → sendTimedExamRequest() → sendExamRequest() → START_PRACTICE → handle_start_practice() → service_start_practice() → repo_start_practice_insert_exam_tx() → repo_insert_exam_draft_tx()
 *
 * Sau khi tạo đề nháp, service gọi exam_plan_store_tx() rồi exam_start_tx().
 *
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
AppErrorCode repo_start_practice_insert_exam_tx(sqlite3 *db, int64_t user, const ExamConfig *config,
                                        int64_t now, int64_t *out, AppError *error)
{
    /*
     * Bước 1: Chọn MODE_PRACTICE, mã phòng rỗng và NullableInt chứa now làm thời gian tạo.
     * Bước 2: Gọi repo_insert_exam_draft_tx trong giao dịch hiện tại và trả ID hoặc lỗi cho caller.
     */
    return repo_insert_exam_draft_tx(db, MODE_PRACTICE, user, (StringView){0}, config,
                               (NullableInt){true,now}, out, error);
}
