/*
 * Tệp: answer_reader_service.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Xác minh quyền đọc lựa chọn, gọi helper quá hạn và bàn giao trang/sự kiện đã commit.
 */
#include "answer_reader_internal.h"
#include "exam.h"

/**
 * @brief Xác minh phiên và attempt trong transaction hiện tại; identity từ registry/DB, không
 *   từ payload.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] input ID bài, cursor và phiên bản đáp án cần đọc do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] user_id ID tài khoản mà thao tác đang áp dụng.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode authorize_tx(ServiceContext *services, const RequestContext *context,
                                const AnswerPageInput *input, int64_t now, int64_t *user_id, AppError *error)
{
    /*
     * Bước 1: Xác minh phiên, kiểm tra cấu trúc yêu cầu đọc đáp án và quyền sở hữu attempt trong cùng
     * giao dịch.
     * Bước 2: Chỉ ghi user_id khi tất cả kiểm tra thành công; luôn dọn User tạm trước khi trả.
     */
    User user = {0};
    AppErrorCode code = require_authenticated_tx(services, context, now, &user, error);
    if (code == APP_OK && !answer_reader_input_valid(input)) code = answer_reader_error(error, APP_INVALID_PAYLOAD);
    if (code == APP_OK) code = require_attempt_owner_tx(services->db, user.id, input->exam_id, error);
    if (code == APP_OK) *user_id = user.id;
    user_free(&user); return code;
}

/**
 * @brief Kết thúc transaction mà không xóa details.answers_revision của lỗi ANSWERS_CHANGED.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode finish(sqlite3 *db, AppErrorCode code, AppError *error)
{
    /*
     * Bước 1: Nếu xử lý thành công, commit giao dịch và cập nhật error khi commit lỗi.
     * Bước 2: Rollback với mọi mã lỗi, sau đó trả kết quả xử lý hoặc lỗi commit.
     */
    if (code == APP_OK) {
        code = database_commit(db);
        if (code != APP_OK) answer_reader_error(error, code);
    }
    /* Nếu commit lỗi, hoàn tác giao dịch nhưng không ghi đè chi tiết lỗi revision của bước đọc. */
    if (code != APP_OK) database_rollback(db);
    return code;
}

/**
 * @brief Chỉ mở transaction đọc; lỗi BEGIN không đụng transaction bên gọi đang tồn tại.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode begin_read(sqlite3 *db, AppError *error)
{
    /*
     * Bước 1: Yêu cầu database_begin_read mở snapshot đọc trên DB.
     * Bước 2: Chuyển mã mở giao dịch qua answer_reader_error để cập nhật cả AppError và giá trị trả
     * về.
     */
    return answer_reader_error(error, database_begin_read(db));
}

/**
 * @brief Đọc trang lựa chọn đã lưu của chủ lượt thi với kiểm tra phiên bản đáp án.
 *
 * @par Luồng Client → Server — getExamAnswers() → sendExamRequest() → GET_EXAM_ANSWERS → handle_get_exam_answers() → service_get_exam_answers() → repo_get_exam_answers_tx()
 *
 * Nếu quá hạn, service gọi exam_finalize_due_tx() rồi đọc lại trong giao dịch mới.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] input ID bài, cursor và phiên bản đáp án cần đọc do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận trang đáp án đã lưu và mốc đọc tiếp khi thao tác có kết
 *   quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode service_get_exam_answers(ServiceContext *services, const RequestContext *context, const AnswerPageInput *input,
    int64_t now, AnswerPage *out, EventBatch *events, AppError *error)
{
    if (!services || !services->db || !services->sessions || !context) return answer_reader_error(error, APP_INVALID_STATE);
    if (!out || !events || events->items || events->count || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return answer_reader_error(error, APP_INVALID_PAYLOAD);
    AppError failure = {0}; AnswerPage result = {0}; ExamRecord exam = {0};
    int64_t user = 0;
    /* Bước 1: xác minh và kiểm quá hạn trong snapshot đọc, luồng bình thường không lấy khóa ghi. */
    AppErrorCode code = begin_read(services->db, &failure);
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, input, now, &user, &failure);
    if (code == APP_OK) code = exam_find_tx(services, input->exam_id, &exam, &failure);
    bool due = code == APP_OK && exam.status == STATUS_RUNNING && exam.deadline_at.has_value && now >= exam.deadline_at.value;
    exam_record_free(&exam);
    if (code == APP_OK && !due) code = repo_get_exam_answers_tx(services->db, user, input, &result, &failure);
    code = finish(services->db, code, &failure);
    /* Không mở giao dịch chốt bài khi bước kiểm quyền hoặc đọc hạn thi thất bại. */
    if (code != APP_OK || !due) goto done;

    /* Bước 2: đóng quá hạn trong transaction ghi riêng, kiểm quyền lại sau khi đã bỏ snapshot cũ. */
    EventBatch pending = {0};
    /* Nếu không lấy được khóa ghi để chốt bài, trả lỗi qua nhánh dọn dẹp chung. */
    code = answer_reader_error(&failure, database_begin_immediate(services->db));
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, input, now, &user, &failure);
    if (code == APP_OK) code = exam_finalize_due_tx(services, input->exam_id, now, &pending, &failure);
    code = finish(services->db, code, &failure);
    /* Chưa lưu được việc chốt bài thì không phát sự kiện, kể cả khi đã tạo xong dữ liệu thông báo. */
    if (code != APP_OK) { event_batch_free(&pending); goto done; }
    *events = pending;

    /* Bước 3: đọc lại bằng snapshot mới. Lỗi đọc/stale không thu hồi sự kiện timeout đã COMMIT. */
    code = begin_read(services->db, &failure);
    /* Nếu lần đọc mới lỗi, vẫn giữ các sự kiện đã commit khi chốt bài ở bước trước. */
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, input, now, &user, &failure);
    if (code == APP_OK) code = repo_get_exam_answers_tx(services->db, user, input, &result, &failure);
    code = finish(services->db, code, &failure);
done:
    if (code == APP_OK) *out = result;
    else answer_page_free(&result);
    if (error) *error = failure;
    return code;
}
