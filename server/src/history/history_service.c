/*
 * Tệp: history_service.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Xác minh phiên, dùng helper quá hạn của Quân rồi đọc trang cá nhân.
 */
#include "history_internal.h"
#include "exam.h"
#include <stdlib.h>

/**
 * @brief Xác thực phiên hiện tại và lấy ID người dùng để truy vấn dữ liệu cá nhân.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode authorize_tx(ServiceContext *services, const RequestContext *context,
                                 int64_t now, int64_t *id, AppError *error)
{
    /* Bước 1: Xác minh phiên trong giao dịch và nhận User hiện tại. */
    User user = {0};
    AppErrorCode code = require_authenticated_tx(services, context, now, &user, error);
    /* Bước 2: Nếu thành công, ghi ID đã xác minh cho caller; luôn giải phóng User tạm. */
    if (code == APP_OK) *id = user.id;
    user_free(&user); return code;
}

/**
 * @brief Kết thúc transaction: commit nếu xử lý thành công, rollback nếu xử lý hoặc commit bị lỗi.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode finish(sqlite3 *db, AppErrorCode code, AppError *error)
{
    /* Bước 1: Commit nếu nghiệp vụ thành công và cập nhật AppError theo kết quả commit. */
    if (code == APP_OK) code = history_error(error, database_commit(db));
    /* Nếu đọc, ghi hoặc commit lỗi, trả DB về trạng thái trước giao dịch và giữ lỗi ban đầu. */
    /* Bước 2: Rollback khi còn lỗi rồi trả mã cuối cùng. */
    if (code != APP_OK) database_rollback(db);
    return code;
}

/**
 * @brief Chuẩn bị truy vấn tìm ID các bài thi người dùng đã tham gia, đã quá hạn nhưng chưa đóng.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận câu lệnh SQLite đã được chuẩn bị khi thao tác có kết
 *   quả.
 * @return Mã SQLite từ thao tác cuối; bên gọi dùng mã đó để quyết định tiếp tục, thử lại hoặc
 *   báo lỗi.
 */
static int due_query(sqlite3 *db, int64_t user, int64_t now, sqlite3_stmt **out)
{
    /* Bước 1: Prepare truy vấn các bài của user đã bắt đầu, chưa đóng và hết hạn, sắp theo ID. */
    int rc = sqlite3_prepare_v2(db, "SELECT e.id FROM attempts a JOIN exams e ON e.id=a.exam_id "
        "WHERE a.user_id=?1 AND e.started_at IS NOT NULL AND e.closed_at IS NULL AND e.deadline_at<=?2 "
        "ORDER BY e.id", -1, out, NULL);
    /* Bước 2: Bind user và thời gian now, trả mã SQLite để caller tiếp tục đọc statement. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 1, user);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 2, now);
    return rc;
}

/**
 * @brief Kiểm tra người dùng có bài thi đã quá hạn nhưng chưa đóng hay không.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] due Ô nhận đến hạn do hàm tính từ dữ liệu đầu vào.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode has_due_tx(sqlite3 *db, int64_t user, int64_t now, bool *due)
{
    /* Bước 1: Chuẩn bị truy vấn bài quá hạn rồi đọc một dòng để kiểm tra tồn tại. */
    sqlite3_stmt *stmt = NULL; int rc = due_query(db, user, now, &stmt);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* Bước 2: Đặt due theo SQLITE_ROW, phân loại lỗi và finalize statement trước khi trả. */
    AppErrorCode code = rc == SQLITE_ROW || rc == SQLITE_DONE ? APP_OK : database_sqlite_error_code(rc);
    *due = rc == SQLITE_ROW; sqlite3_finalize(stmt); return code;
}

/**
 * @brief Tìm các bài thi quá hạn chưa đóng của người dùng và gọi bộ xử lý chốt bài dùng chung.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode finalize_due_tx(ServiceContext *services, int64_t user, int64_t now,
                                    EventBatch *events, AppError *error)
{
    sqlite3_stmt *stmt = NULL; int64_t *ids = NULL; size_t count = 0, capacity = 0;
    int rc = due_query(services->db, user, now, &stmt);
    AppErrorCode code = database_sqlite_error_code(rc);
    /* Bước 1: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (count == capacity) {
            size_t next = capacity ? capacity * 2 : 16;
            /* Chống tràn khi tăng kích thước mảng ID. Không chốt bài dựa trên danh sách chỉ đọc được một phần. */
            if (next < capacity || next > SIZE_MAX / sizeof *ids) { code = APP_INTERNAL_ERROR; break; }
            int64_t *grown = realloc(ids, next * sizeof *ids);
            /* Nếu realloc thất bại, dừng thu thập ID. Con trỏ cũ vẫn còn để giải phóng khi thoát. */
            if (!grown) { code = APP_INTERNAL_ERROR; break; }
            ids = grown; capacity = next;
        }
        int64_t id = sqlite3_column_int64(stmt, 0);
        /* ID không hợp lệ khiến danh sách cần chốt không đáng tin, dừng trước khi cập nhật bài thi. */
        if (id < 1 || id > NQ_MAX_SAFE_INTEGER) { code = APP_INTERNAL_ERROR; break; }
        ids[count++] = id;
    }
    if (code == APP_OK && rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
    /* Bước 2: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    for (size_t i = 0; code == APP_OK && i < count; ++i)
        code = service_exam_finalize_due_tx(services, ids[i], now, events, error);
    free(ids); return history_error(error, code);
}

/**
 * @brief Gọi repository lấy một trang danh sách bài thi hoặc lịch sử theo người dùng và bộ lọc.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] history Giá trị lịch sử do bên gọi truyền vào.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode read_page(sqlite3 *db, int64_t user, bool history, const void *filter,
                               void *out, AppError *error)
{
    /* Bước 1: Chọn truy vấn repo_get_history_tx hoặc repo_list_my_exams_tx theo cờ history. Chuyển filter, user và đầu ra cho truy vấn đã chọn, trả nguyên mã kết quả. */
    return history ? repo_get_history_tx(db, user, filter, out, error) : repo_list_my_exams_tx(db, user, filter, out, error);
}

/**
 * @brief Lấy một trang danh sách bài thi hoặc lịch sử của người đang đăng nhập,
 *   sau khi xác thực phiên, kiểm tra bộ lọc và chốt bài quá hạn nếu có.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi cần.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @param[in] history Giá trị lịch sử do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode list_personal(ServiceContext *services, const RequestContext *context, const void *filter,
                                  bool history, int64_t now, void *out, EventBatch *events, AppError *error)
{
    /*
     * Bước 1: Kiểm tra điều kiện đầu vào.
     * - Phải có database, bộ quản lý phiên và context.
     * - Phải có nơi nhận dữ liệu và batch sự kiện rỗng.
     * - Thời gian phải nằm trong miền hợp lệ.
     */
    if (!services || !services->db || !services->sessions || !context) return history_error(error, APP_INVALID_STATE);
    if (!out || !events || events->items || events->count || now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return history_error(error, APP_INVALID_PAYLOAD);

    // Biến tạm chứa trang dữ liệu, lỗi, ID người dùng và cờ có bài quá hạn.
    union { MyExamPage exams; HistoryPage history; } page = {0};
    AppError failure = {0}; int64_t user = 0; bool due = false;
    /*
     * Bước 2: Mở transaction đọc.
     * Nếu không mở được, chuyển đến phần kết thúc; không rollback vì hàm chưa mở được transaction của mình.
     */
    AppErrorCode code = history_error(&failure, database_begin_read(services->db));
    if (code != APP_OK) goto done;
    /*
     * Bước 3: Xác thực phiên để lấy user_id
     */
    code = authorize_tx(services, context, now, &user, &failure);
    // Bước 4: Nếu xác thực thành công, kiểm tra bộ lọc tương ứng.
    if (code == APP_OK && !(history ? history_filter_valid(filter) : my_exams_filter_valid(filter)))
        code = history_error(&failure, APP_INVALID_PAYLOAD);
    // Bước 5: Nếu chưa có lỗi, kiểm tra bài quá hạn và ghi kết quả vào due.
    if (code == APP_OK) code = history_error(&failure, has_due_tx(services->db, user, now, &due));
    // Bước 6: Nếu không có bài quá hạn, đọc trang dữ liệu ngay.
    if (code == APP_OK && !due) code = read_page(services->db, user, history, filter,
        history ? (void *)&page.history : (void *)&page.exams, &failure);
    // Bước 7: Kết thúc transaction đọc; commit nếu thành công, rollback nếu lỗi.
    code = finish(services->db, code, &failure);
    /* Nếu lần đọc đầu lỗi, không chuyển sang giao dịch ghi để chốt bài. */
    if (code != APP_OK || !due) goto done;

    /*
     * Bước 8: Chỉ đến đây khi có bài quá hạn.
     * Mở transaction ghi, xác thực lại phiên rồi chốt bài quá hạn.
     * Các sự kiện phát sinh được giữ tạm trong pending.
     */
    EventBatch pending = {0};
    code = history_error(&failure, database_begin_immediate(services->db));
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, now, &user, &failure);
    if (code == APP_OK) code = finalize_due_tx(services, user, now, &pending, &failure);
    /*
     * Bước 9: Kết thúc transaction chốt bài.
     * Chỉ chuyển sự kiện ra ngoài khi commit thành công.
     * Nếu lỗi, rollback và giải phóng sự kiện tạm.
     */
    code = finish(services->db, code, &failure);
    /* Chưa commit được việc chốt bài thì bỏ sự kiện tạm để không thông báo kết quả chưa lưu. */
    if (code != APP_OK) { event_batch_free(&pending); goto done; }
    *events = pending;

    /*
     * Bước 10: Sau khi chốt bài thành công, mở transaction đọc mới.
     * Xác thực lại phiên rồi đọc trang dữ liệu đã cập nhật.
     * Kết thúc transaction bằng commit hoặc rollback.
     */
    code = history_error(&failure, database_begin_read(services->db));
    if (code != APP_OK) goto done;
    code = authorize_tx(services, context, now, &user, &failure);
    if (code == APP_OK) code = read_page(services->db, user, history, filter,
        history ? (void *)&page.history : (void *)&page.exams, &failure);
    code = finish(services->db, code, &failure);
done:
    /*
     * Bước 11: Trả kết quả và dọn dữ liệu.
     * - Thành công: chuyển trang dữ liệu cho out.
     * - Thất bại: giải phóng trang dữ liệu tạm.
     * - Giữ nguyên các sự kiện chốt bài đã commit thành công, kể cả khi bước đọc dữ liệu sau đó bị lỗi.
     */
    if (code == APP_OK) { if (history) *(HistoryPage *)out = page.history; else *(MyExamPage *)out = page.exams; }
    else if (history) history_page_free(&page.history);
    else my_exam_page_free(&page.exams);
    if (error) *error = failure;
    return code;
}

/**
 * @brief Lấy danh sách bài thi của người đang đăng nhập, có phân trang và bộ lọc trạng thái.
 *
 * @par Luồng Client → Server — listMyExams() → sendHistoryRequest() → LIST_MY_EXAMS → handle_list_my_exams() → handle_page() → service_list_my_exams() → list_personal() → read_page() → repo_list_my_exams_tx()
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode service_list_my_exams(ServiceContext *services, const RequestContext *context, const MyExamsFilter *filter,
                                  int64_t now, MyExamPage *out, EventBatch *events, AppError *error)
{
    /* Bước 1: Chọn chế độ danh sách bài thi cá nhân với history=false. Gọi list_personal để điều phối phiên, giao dịch, sự kiện và dữ liệu trang. */
    return list_personal(services, context, filter, false, now, out, events, error);
}

/**
 * @brief Lấy lịch sử kết quả đã nộp của người đang đăng nhập, có phân trang và bộ lọc chế độ.
 *
 * @par Luồng Client → Server — getHistory() → sendHistoryRequest() → GET_HISTORY → handle_get_history() → handle_page() → service_get_history() → list_personal() → read_page() → repo_get_history_tx()
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode service_get_history(ServiceContext *services, const RequestContext *context, const HistoryFilter *filter,
                          int64_t now, HistoryPage *out, EventBatch *events, AppError *error)
{
    /* Bước 1: Chọn chế độ lịch sử kết quả với history=true. Gọi list_personal để điều phối phiên, giao dịch, sự kiện và dữ liệu trang. */
    return list_personal(services, context, filter, true, now, out, events, error);
}
