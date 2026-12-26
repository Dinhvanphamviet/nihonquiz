/*
 * Tệp: answer_reader.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: API đọc các lựa chọn đã lưu của người làm bài theo trang và answers_revision.
 * Phục vụ khôi phục trạng thái và lịch sử; không xử lý ghi đáp án, nộp hoặc chấm bài.
 */

#ifndef NIHONQUIZ_ANSWER_READER_H
#define NIHONQUIZ_ANSWER_READER_H
#include <sqlite3.h>
#include "models.h"
#include "events.h"
typedef struct { int64_t exam_id, answers_revision, after_position, limit; } AnswerPageInput;

/**
 * Đọc lựa chọn cá nhân, dùng được trước/sau nộp và khi đề kết thúc, không phụ thuộc phần thi đang mở.
 * @param services DB/registry phiên mượn. @param context Phiên hiện hành; user lấy từ registry/DB.
 * @param input Đã áp mặc định cursor=0, limit=100; revision bắt buộc, miền số nguyên V1.
 * @param now Unix giây. @param out Trang sở hữu sau COMMIT đọc, dọn bằng answer_page_free.
 * @param events Batch rỗng đầu vào. Quá hạn được hoàn tất bằng helper public của Quân và COMMIT riêng;
 * batch đã commit vẫn được trả nếu bước đọc sau đó lỗi. Caller luôn xử lý/free batch kể cả khi có lỗi.
 * @param error Lỗi tĩnh, có thể NULL; ANSWERS_CHANGED kèm has_answers_revision/answers_revision hiện tại.
 * @return APP_OK, EXAM_NOT_FOUND, FORBIDDEN, ANSWERS_CHANGED hoặc lỗi phiên/input/DB/cấp phát.
 * Không giữ transaction giữa hai trang; lỗi BEGIN lồng không rollback transaction caller.
 */
AppErrorCode service_get_exam_answers(ServiceContext *services, const RequestContext *context, const AnswerPageInput *input,
                              int64_t now, AnswerPage *out, EventBatch *events, AppError *error);
/**
 * Kiểm revision, đếm và đọc trang trong cùng snapshot caller; không tự BEGIN/COMMIT/ROLLBACK.
 * @param db Transaction caller, snapshot đọc bình thường. @param trusted_user_id Danh tính đã xác minh.
 * @param input Cursor theo position tăng dần, limit 1..100. @param out Trang độc lập, dọn answer_page_free.
 * @param error Lỗi tĩnh; stale revision trả ANSWERS_CHANGED và revision hiện tại, không trả trang dở.
 * @return APP_OK, INVALID_STATE, INVALID_PAYLOAD, EXAM_NOT_FOUND, FORBIDDEN, ANSWERS_CHANGED hoặc lỗi DB.
 * Cursor qua cuối/không có lựa chọn trả items rỗng, next_after_position không có giá trị.
 */
AppErrorCode repo_get_exam_answers_tx(sqlite3 *db, int64_t trusted_user_id, const AnswerPageInput *input,
                             AnswerPage *out, AppError *error);
#endif
