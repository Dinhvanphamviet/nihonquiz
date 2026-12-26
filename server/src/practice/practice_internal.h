/** @file practice_internal.h
 * @brief Khai báo nội bộ phục vụ tạo và bắt đầu luyện tập trong cùng giao dịch.
 */
#ifndef NIHONQUIZ_PRACTICE_INTERNAL_H
#define NIHONQUIZ_PRACTICE_INTERNAL_H
#include "practice.h"

/**
 * @brief Tạo đề luyện tập nháp với thời điểm server được chỉ định.
 * @param db Kết nối SQLite trong giao dịch của bên gọi.
 * @param user Mã người dùng đã được xác thực.
 * @param config Cấu hình đã chuẩn hóa, chỉ mượn trong thời gian gọi.
 * @param now Giây Unix của request, đồng thời được dùng khi bắt đầu đề.
 * @param out Nhận mã đề khi thành công; không thay đổi khi lỗi.
 * @param error Nhận mã lỗi, có thể NULL.
 * @return APP_OK hoặc lỗi đầu vào, trạng thái giao dịch hay cơ sở dữ liệu.
 * @note Không tự COMMIT/ROLLBACK. Dùng cùng mốc tạo/bắt đầu để tránh lỗi khi ghép đề qua giây mới.
 */
AppErrorCode repo_start_practice_insert_exam_tx(sqlite3 *db, int64_t user, const ExamConfig *config,
                                        int64_t now, int64_t *out, AppError *error);
#endif
