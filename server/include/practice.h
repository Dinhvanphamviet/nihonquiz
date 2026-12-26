/*
 * Tệp: practice.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: API tạo và điều phối lượt luyện tập cá nhân.
 * Gọi bộ ghép đề và lõi làm bài của Quân để chuẩn bị đề, bắt đầu, lưu đáp án và nộp/chấm.
 */

#ifndef NIHONQUIZ_PRACTICE_H
#define NIHONQUIZ_PRACTICE_H
#include "events.h"
#include <sqlite3.h>

/**
 * @brief Tạo đề luyện tập nháp trong giao dịch của bên gọi.
 * @param db Kết nối SQLite đang có giao dịch; hàm không tự mở hoặc kết thúc giao dịch.
 * @param user_id Mã người dùng đã được xác thực.
 * @param config Cấu hình đã chuẩn hóa, chỉ mượn trong thời gian gọi.
 * @param out_id Nhận mã đề khi thành công; giữ nguyên khi thất bại.
 * @param error Nhận mã lỗi, có thể NULL.
 * @return APP_OK hoặc lỗi đầu vào, trạng thái giao dịch hay cơ sở dữ liệu.
 * @note Dùng chung hàm INSERT với phòng thi; trigger hiện có tự tạo đúng một lượt làm của chủ sở hữu đề.
 * Bên gọi phải rollback nếu có lỗi. Thời điểm tạo mặc định lấy từ cơ sở dữ liệu.
 */
AppErrorCode repo_insert_practice_exam_tx(sqlite3 *db, int64_t user_id, const ExamConfig *config,
                                      int64_t *out_id, AppError *error);

/**
 * @brief Tạo và bắt đầu lượt luyện tập bằng bộ ghép và lõi bài thi dùng chung.
 * @param services Ngữ cảnh dịch vụ chứa kết nối DB và bộ quản lý phiên.
 * @param context Ngữ cảnh kết nối; danh tính được xác minh lại từ phiên hiện hành.
 * @param input Cấu hình đầu vào được mượn; hàm chuẩn hóa thành bản sao riêng.
 * @param now Thời gian server theo giây Unix, dùng chung cho thời điểm tạo và bắt đầu.
 * @param out Nhận trạng thái sau khi COMMIT thành công; giải phóng bằng exam_state_free.
 * @param events Danh sách sự kiện rỗng đầu vào; chỉ bàn giao sự kiện sau COMMIT.
 * @param error Nhận mã lỗi, có thể NULL.
 * @return APP_OK hoặc lỗi phiên, cấu hình, thiếu kho, kích thước phản hồi, DB hay cấp phát.
 * @note Hàm tự mở và kết thúc một giao dịch ghi. Lỗi BEGIN không rollback giao dịch của bên gọi.
 * Các bước ghép, lưu snapshot, bắt đầu và đọc trạng thái gọi lại helper hiện có của Quân.
 * Đọc media, lưu/xóa đáp án, nộp/chấm và hết giờ tiếp tục dùng các dịch vụ exam/assets hiện có.
 */
AppErrorCode service_start_practice(ServiceContext *services, const RequestContext *context, const ExamConfig *input,
                            int64_t now, ExamState *out, EventBatch *events, AppError *error);
#endif
