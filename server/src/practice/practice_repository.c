/** @file practice_repository.c
 * @brief Ghi đề luyện tập qua helper đề nháp dùng chung với phòng thi.
 */
#include "practice.h"
#include "../exam/exam_internal.h"

/** @brief Tạo đề luyện tập nháp qua hàm ghi dùng chung với phòng thi. */
AppErrorCode practice_exam_insert_tx(sqlite3 *db, int64_t user, const ExamConfig *config,
                                      int64_t *out, AppError *error)
{
    /* Trigger của exams tự thêm chủ sở hữu đúng một lần; không tạo mã phòng hoặc INSERT attempt riêng. */
    return exam_draft_insert_tx(db, MODE_PRACTICE, user, (StringView){0}, config, (NullableInt){0}, out, error);
}

/** @brief Tạo đề luyện tập nháp theo mốc thời gian server của request. */
AppErrorCode practice_exam_insert_at_tx(sqlite3 *db, int64_t user, const ExamConfig *config,
                                        int64_t now, int64_t *out, AppError *error)
{
    return exam_draft_insert_tx(db, MODE_PRACTICE, user, (StringView){0}, config,
                               (NullableInt){true,now}, out, error);
}
