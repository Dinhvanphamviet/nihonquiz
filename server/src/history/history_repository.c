/*
 * Tệp: history_repository.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Đọc các lượt và kết quả cá nhân trong snapshot DB của caller.
 */
#include "history_internal.h"
#include <stdlib.h>
#include <string.h>

const char *const history_modes[] = {"room", "practice"};
const char *const history_statuses[] = {"waiting", "running", "finished"};
const char *const history_reasons[] = {"", "manual", "timeout", "room_closed"};

/**
 * @brief Kiểm tra limit từ 1 đến 100 và offset từ 0 đến giới hạn số nguyên an toàn.
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
static bool page_valid(Pagination page)
{
    /* Bước 1: Kiểm tra limit nằm trong khoảng 1 đến 100. Kiểm tra offset không âm, không vượt miền số an toàn và trả kết quả kết hợp. */
    return page.limit >= 1 && page.limit <= 100 && page.offset >= 0 && page.offset <= NQ_MAX_SAFE_INTEGER;
}

/**
 * @brief Kiểm tra bộ lọc danh sách bài thi: phân trang hợp lệ và trạng thái hợp lệ nếu có lọc.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
bool my_exams_filter_valid(const MyExamsFilter *filter)
{
    /* Bước 1: Kiểm tra filter tồn tại và phân trang hợp lệ. Nếu có lọc status, yêu cầu giá trị enum không vượt STATUS_FINISHED. */
    return filter && page_valid(filter->page) && (!filter->has_status || (unsigned)filter->status <= STATUS_FINISHED);
}

/**
 * @brief Kiểm tra bộ lọc lịch sử: phân trang hợp lệ và chế độ room hoặc practice nếu có lọc.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
bool history_filter_valid(const HistoryFilter *filter)
{
    /* Bước 1: Kiểm tra filter tồn tại và phân trang hợp lệ. Nếu có lọc mode, yêu cầu giá trị enum không vượt MODE_PRACTICE. */
    return filter && page_valid(filter->page) && (!filter->has_mode || (unsigned)filter->mode <= MODE_PRACTICE);
}

/**
 * @brief Đọc một cột số nguyên từ SQLite và kiểm tra giá trị nằm trong giới hạn cho phép.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[in] minimum Cận dưới của khoảng cần kiểm tra.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool integer_column(sqlite3_stmt *stmt, int column, int64_t minimum, int64_t *out)
{
    /* Kiểm tra kiểu cột trước khi đọc vì SQLite có thể tự đổi NULL hoặc chuỗi sang số. */
    /* Bước 1: Yêu cầu cột SQLite có kiểu INTEGER và đọc giá trị int64. */
    if (sqlite3_column_type(stmt, column) != SQLITE_INTEGER) return false;
    int64_t value = sqlite3_column_int64(stmt, column);
    /* Bước 2: Kiểm tra minimum và giới hạn số an toàn; chỉ ghi out khi giá trị hợp lệ. */
    if (value < minimum || value > NQ_MAX_SAFE_INTEGER) return false;
    *out = value; return true;
}

/**
 * @brief Đọc mốc thời gian tùy chọn từ SQLite, phân biệt chưa có giá trị với giá trị số hợp lệ.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[out] out Ô của bên gọi nhận giá trị số có cờ cho biết đã được cung cấp hay chưa khi
 *   thao tác có kết quả.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool nullable_column(sqlite3_stmt *stmt, int column, NullableInt *out)
{
    /* Bước 1: Xóa NullableInt đầu ra; cột SQL NULL được chấp nhận với has_value=false. */
    *out = (NullableInt){0};
    if (sqlite3_column_type(stmt, column) == SQLITE_NULL) return true;
    /* Bước 2: Với cột có giá trị, đặt has_value và dùng integer_column kiểm tra số không âm. */
    out->has_value = true; return integer_column(stmt, column, 0, &out->value);
}

/**
 * @brief Đối chiếu chuỗi trong cột SQLite với bảng tên và trả chỉ số enum tương ứng.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[in] names Chuỗi hoặc dãy byte <code>names</code> do bên gọi cung cấp.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @return Giá trị đã tìm hoặc tính được; -1 ở nhánh không tìm thấy hoặc phép tính thất bại.
 */
static int enum_column(sqlite3_stmt *stmt, int column, const char *const *names, int count)
{
    /* Bước 1: Đọc con trỏ và số byte của cột chuỗi SQLite. */
    const char *value = (const char *)sqlite3_column_text(stmt, column);
    int length = sqlite3_column_bytes(stmt, column);
    /* Bước 2: Đối chiếu cả độ dài và nội dung với từng tên enum; trả chỉ số khớp hoặc -1. */
    for (int i = 0; value && i < count; ++i)
        if (strlen(names[i]) == (size_t)length && memcmp(value, names[i], (size_t)length) == 0) return i;
    return -1;
}

/**
 * @brief Đọc và sao chép mã phòng từ SQLite; kiểm tra bài luyện tập không có mã phòng.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[in] mode Giá trị <code>mode</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode room_code_column(sqlite3_stmt *stmt, int column, ExamMode mode, OwnedString *out)
{
    /* Bài luyện tập không có mã phòng. Nếu dữ liệu trái với chế độ thi, báo lỗi thay vì dựng mã giả. */
    /* Bước 1: Với luyện tập, chỉ chấp nhận mã phòng SQL NULL; với thi phòng, yêu cầu TEXT không rỗng và không chứa NUL. */
    if (mode == MODE_PRACTICE) return sqlite3_column_type(stmt, column) == SQLITE_NULL ? APP_OK : APP_INTERNAL_ERROR;
    if (sqlite3_column_type(stmt, column) != SQLITE_TEXT) return APP_INTERNAL_ERROR;
    const char *text = (const char *)sqlite3_column_text(stmt, column);
    size_t length = (size_t)sqlite3_column_bytes(stmt, column);
    /* Không sao chép chuỗi rỗng hoặc chứa NUL ở giữa vì có thể làm mã phòng bị cắt. */
    if (!text || !length || memchr(text, 0, length)) return APP_INTERNAL_ERROR;
    /* Bước 2: Cấp phát bản sao kết thúc bằng NUL, ghi OwnedString; lỗi dữ liệu hoặc bộ nhớ trả lỗi nội bộ. */
    char *copy = malloc(length + 1);
    if (!copy) return APP_INTERNAL_ERROR;
    memcpy(copy, text, length); copy[length] = 0; *out = (OwnedString){copy, length}; return APP_OK;
}

/**
 * @brief Chuẩn bị câu SQL và gắn tham số người dùng, bộ lọc, limit + 1 và offset để đọc trang dữ liệu.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] filter Chuỗi hoặc dãy byte bộ lọc do bên gọi cung cấp.
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận câu lệnh SQLite đã được chuẩn bị khi thao tác có kết
 *   quả.
 * @return Mã SQLite từ thao tác cuối; bên gọi dùng mã đó để quyết định tiếp tục, thử lại hoặc
 *   báo lỗi.
 */
static int prepare_page(sqlite3 *db, const char *query, int64_t user, const char *filter,
                        Pagination page, sqlite3_stmt **out)
{
    /* Bước 1: Prepare SQL, bind user và filter dạng chuỗi hoặc SQL NULL. */
    int rc = sqlite3_prepare_v2(db, query, -1, out, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 1, user);
    if (rc == SQLITE_OK) rc = filter ? sqlite3_bind_text(*out, 2, filter, -1, SQLITE_STATIC) : sqlite3_bind_null(*out, 2);
    /* Bước 2: Bind limit+1 để phát hiện has_more và offset để phân trang, trả mã SQLite cuối cùng. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 3, page.limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(*out, 4, page.offset);
    return rc;
}

/**
 * @brief Truy vấn một trang bài thi người dùng đã tham gia, lọc theo trạng thái và xếp ID giảm dần.
 *
 * @par Luồng Client → Server — listMyExams() → sendHistoryRequest() → LIST_MY_EXAMS → handle_list_my_exams() → handle_page() → service_list_my_exams() → list_personal() → read_page() → repo_list_my_exams_tx()
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_list_my_exams_tx(sqlite3 *db, int64_t user, const MyExamsFilter *filter, MyExamPage *out, AppError *error)
{
    /* Yêu cầu giao dịch đang mở để kết quả phân trang dùng đúng dữ liệu đã kiểm quyền. */
    if (!db || sqlite3_get_autocommit(db)) return history_error(error, APP_INVALID_STATE);
    if (!out || user < 1 || user > NQ_MAX_SAFE_INTEGER || !my_exams_filter_valid(filter))
        return history_error(error, APP_INVALID_PAYLOAD);
    MyExamPage page = {.page = filter->page}; sqlite3_stmt *stmt = NULL;
    /* Bước 1: trạng thái thuộc toàn đề, không đổi thành finished chỉ vì cá nhân đã nộp sớm. */
    int rc = prepare_page(db, "SELECT e.id,e.mode,e.room_code,CASE WHEN e.closed_at IS NOT NULL THEN 'finished' "
        "WHEN e.started_at IS NOT NULL THEN 'running' ELSE 'waiting' END AS status,"
        "e.started_at,e.deadline_at,a.submitted_at FROM attempts a JOIN exams e ON e.id=a.exam_id "
        "WHERE a.user_id=?1 AND (?2 IS NULL OR status=?2) ORDER BY e.id DESC LIMIT ?3 OFFSET ?4",
        user, filter->has_status ? history_statuses[filter->status] : NULL, filter->page, &stmt);
    AppErrorCode code = database_sqlite_error_code(rc);
    if (code == APP_OK) { page.items = calloc((size_t)filter->page.limit, sizeof *page.items); if (!page.items) code = APP_INTERNAL_ERROR; }
    /* Bước 2: dòng lookahead chỉ xác định has_more; không cấp phát chuỗi cho dòng ngoài trang. */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (page.count == (size_t)filter->page.limit) { page.has_more = true; break; }
        MyExamSummary *item = &page.items[page.count++];
        int mode = enum_column(stmt, 1, history_modes, 2), status = enum_column(stmt, 3, history_statuses, 3);
        if (mode < 0 || status < 0 || !integer_column(stmt, 0, 1, &item->exam_id)
            || !nullable_column(stmt, 4, &item->started_at) || !nullable_column(stmt, 5, &item->deadline_at)
            || !nullable_column(stmt, 6, &item->submitted_at)) { code = APP_INTERNAL_ERROR; break; }
        item->mode = (ExamMode)mode; item->status = (ExamStatus)status;
        code = room_code_column(stmt, 2, item->mode, &item->room_code);
    }
    /* SQLITE_ROW có thể là dòng đọc dư để xác định còn trang sau. Chỉ báo lỗi với trạng thái khác ROW và DONE. */
    if (code == APP_OK && rc != SQLITE_DONE && rc != SQLITE_ROW) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    /* Bước 3: chỉ bàn giao trang đầy đủ; lỗi dọn toàn bộ chuỗi và giữ nguyên out. */
    if (code == APP_OK) { if (!page.count) { free(page.items); page.items = NULL; } *out = page; }
    else my_exam_page_free(&page);
    return history_error(error, code);
}

/**
 * @brief Truy vấn một trang kết quả đã nộp của người dùng từ attempt_history,
 *   lọc theo chế độ và xếp bài nộp gần nhất trước.
 *
 * @par Luồng Client → Server — getHistory() → sendHistoryRequest() → GET_HISTORY → handle_get_history() → handle_page() → service_get_history() → list_personal() → read_page() → repo_get_history_tx()
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_get_history_tx(sqlite3 *db, int64_t user, const HistoryFilter *filter, HistoryPage *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra đầu vào.
     * Database phải đang có transaction do service mở.
     * Nơi nhận kết quả, ID người dùng và bộ lọc phải hợp lệ.
     */
    if (!db || sqlite3_get_autocommit(db)) return history_error(error, APP_INVALID_STATE);
    if (!out || user < 1 || user > NQ_MAX_SAFE_INTEGER || !history_filter_valid(filter))
        return history_error(error, APP_INVALID_PAYLOAD);
    HistoryPage page = {.page = filter->page}; sqlite3_stmt *stmt = NULL;
    /*
     * Bước 2: Chuẩn bị SQL và gắn tham số qua prepare_page().
     * Lấy kết quả đã nộp của đúng người dùng, lọc chế độ nếu có,
     * xếp thời điểm nộp giảm dần; trùng thời điểm thì xếp ID giảm dần.
     * Gắn limit + 1 để phát hiện còn trang sau, cùng offset để phân trang.
     */
    int rc = prepare_page(db, "SELECT exam_id,user_id,mode,room_code,started_at,submitted_at,submit_reason,correct_count,question_count "
        "FROM attempt_history WHERE user_id=?1 AND (?2 IS NULL OR mode=?2) "
        "ORDER BY submitted_at DESC,exam_id DESC LIMIT ?3 OFFSET ?4", user,
        filter->has_mode ? history_modes[filter->mode] : NULL, filter->page, &stmt);
    AppErrorCode code = database_sqlite_error_code(rc);
    /* Bước 3: Nếu chuẩn bị SQL thành công, cấp phát mảng chứa tối đa limit kết quả. */
    if (code == APP_OK) { page.items = calloc((size_t)filter->page.limit, sizeof *page.items); if (!page.items) code = APP_INTERNAL_ERROR; }
    /* Bước 4: Chạy truy vấn và chuyển từng dòng dữ liệu thành một Result. */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        /* Nếu đọc được dòng vượt quá limit, đánh dấu còn trang sau và dừng. */
        if (page.count == (size_t)filter->page.limit) { page.has_more = true; break; }
        Result *item = &page.items[page.count++];
        /* Đối chiếu chế độ thi và lý do nộp trong DB với các giá trị enum hợp lệ. */
        int mode = enum_column(stmt, 2, history_modes, 2), reason = enum_column(stmt, 6, history_reasons, 4);
        /* Đọc và kiểm tra các trường số; số câu đúng không được vượt tổng số câu. */
        if (mode < 0 || reason < 1 || !integer_column(stmt, 0, 1, &item->exam_id)
            || !integer_column(stmt, 1, 1, &item->user_id) || !integer_column(stmt, 4, 0, &item->started_at)
            || !integer_column(stmt, 5, 0, &item->submitted_at) || !integer_column(stmt, 7, 0, &item->correct_count)
            || !integer_column(stmt, 8, 1, &item->question_count) || item->correct_count > item->question_count) {
            code = APP_INTERNAL_ERROR; break;
        }
        item->mode = (ExamMode)mode; item->submit_reason = (SubmitReason)reason;
        /* Đọc và sao chép mã phòng; bài luyện tập phải có mã phòng NULL. */
        code = room_code_column(stmt, 3, item->mode, &item->room_code);
    }
    /*
     * Bước 5: Kiểm tra trạng thái kết thúc truy vấn.
     * SQLITE_DONE là đã đọc hết; SQLITE_ROW là dừng ở dòng vượt quá limit.
     * Nếu chưa có lỗi mà nhận trạng thái khác, chuyển thành mã lỗi ứng dụng.
     */
    if (code == APP_OK && rc != SQLITE_DONE && rc != SQLITE_ROW) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    /*
     * Bước 6: Trả trang dữ liệu vào out nếu thành công; không có dòng thì trả trang rỗng.
     * Nếu lỗi, giải phóng trang tạm và giữ nguyên out, không trả dữ liệu dở dang.
     * Transaction vẫn do service quản lý; hàm này không commit hoặc rollback.
     */
    if (code == APP_OK) { if (!page.count) { free(page.items); page.items = NULL; } *out = page; }
    else history_page_free(&page);
    return history_error(error, code);
}
