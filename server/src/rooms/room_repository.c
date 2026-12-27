/**
 * @file room_repository.c
 * @author Nguyễn Minh Quân
 * @brief Đọc/ghi phòng, thành viên và kết quả trong transaction của service.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Tạo, đọc, tham gia và điều phối vòng đời phòng thi, thành viên và kết quả.
 */

#include "room_internal.h"
#include <stdlib.h>

const char *const room_status_names[] = {"waiting", "running", "finished"};

/**
 * @brief Kiểm tra phòng thi.
 * @par Luồng gọi
 * repo_room_find_by_code_tx() / repo_room_summary_load_tx() / repo_room_list_tx() → room_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra kết nối DB hợp lệ và autocommit đã tắt.
 * Bước 2: Trả true khi caller đang giữ transaction cần cho repository.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool room_tx(sqlite3 *db)
{ return db && !sqlite3_get_autocommit(db); }

/**
 * @brief Kiểm tra trang dữ liệu hợp lệ.
 * @par Luồng gọi
 * repo_room_list_tx() / repo_room_members_page_tx() / repo_room_results_page_tx() → page_valid().
 *
 * @par Các bước xử lý
 * Bước 1: Trả giá trị biểu thức page.limit >= 1 && page.limit <= 100 && page.offset >= 0 && page.offset <= NQ_MAX_SAFE_INTEGER.
 *
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
static bool page_valid(Pagination page)
{ return page.limit >= 1 && page.limit <= 100 && page.offset >= 0 && page.offset <= NQ_MAX_SAFE_INTEGER; }

/**
 * @brief Sao chép cột.
 * @par Luồng gọi
 * summary_row() / member_row() / result_row() → copy_column().
 *
 * @par Các bước xử lý
 * Bước 1: Sao chép dữ liệu vào OwnedString của kết quả (exam_copy).
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode copy_column(sqlite3_stmt *stmt, int column, OwnedString *out)
{
    const char *text = (const char *)sqlite3_column_text(stmt, column);
    return exam_copy(out, text, (size_t)sqlite3_column_bytes(stmt, column)) ? APP_OK : APP_INTERNAL_ERROR;
}

/**
 * @brief Thêm phòng thi.
 * @par Luồng gọi
 * insert_room() → repo_room_insert_tx() → repo_insert_exam_draft_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Truy vấn/ghi dữ liệu qua repo_insert_exam_draft_tx() trong transaction hiện hành.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] owner Giá trị chủ phòng do bên gọi truyền vào.
 * @param[in] code Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode repo_room_insert_tx(sqlite3 *db, int64_t owner, StringView code, const ExamConfig *config,
                            int64_t *out, AppError *error)
{
    /* Dùng đường ghi đề nháp chung với luyện tập. MODE_ROOM dùng mã phòng, còn trigger SQL tự
     * thêm lượt của chủ phòng.
     */
    return repo_insert_exam_draft_tx(db, MODE_ROOM, owner, code, config, (NullableInt){0}, out, error);
}

/**
 * @brief Tìm phòng thi <code>by</code> mã.
 * @par Luồng gọi
 * lookup_room() → repo_room_find_by_code_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 * Bước 2: Chạy statement SQLite đã bind (sqlite3_step).
 * Bước 3: Giải phóng statement SQLite (sqlite3_finalize).
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] code Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode repo_room_find_by_code_tx(sqlite3 *db, StringView code, int64_t *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!out || !code.data || !code.length) return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT id FROM exams WHERE mode='room' AND room_code=?1", -1, &stmt, NULL);
    /* Dùng đúng số byte của mã đã bỏ khoảng trắng. SQLITE_TRANSIENT cho SQLite giữ bản sao cho
     * đến khi dùng xong statement.
     */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 1, code.data, code.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) *out = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    /* SQLITE_ROW chứa ID tìm được. SQLITE_DONE ngay ở lượt đọc đầu nghĩa là không có phòng khớp
     * mã.
     */
    return exam_error(error, rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_ROOM_NOT_FOUND : exam_sql(rc));
}

#define SUMMARY_COLUMNS "exam_id,room_code,owner_id,owner_name,status,member_count,question_count," \
                        "duration_seconds,deadline_at,exam_format,jlpt_level,selection_mode"
/**
 * @brief Tính hoặc chuyển bản tóm tắt dòng dùng trong vòng đời phòng thi.
 * @par Luồng gọi
 * repo_room_summary_load_tx() → summary_row().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper exam_enum().
 * Bước 2: Thực hiện helper copy_column().
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode summary_row(sqlite3_stmt *stmt, void *out)
{
    RoomSummary *room = out;
    const int status = exam_enum((const char *)sqlite3_column_text(stmt, 4), room_status_names, 3);
    const int level = exam_enum((const char *)sqlite3_column_text(stmt, 10), exam_levels, 6);
    if (status < 0) return APP_INTERNAL_ERROR;
    *room = (RoomSummary){
        .exam_id = sqlite3_column_int64(stmt, 0), .owner_id = sqlite3_column_int64(stmt, 2),
        .status = (ExamStatus)status, .member_count = sqlite3_column_int64(stmt, 5),
        .question_count = exam_nullable(stmt, 6), .duration_seconds = sqlite3_column_int64(stmt, 7),
        .deadline_at = exam_nullable(stmt, 8), .jlpt_level = level < 0 ? LEVEL_NONE : (JlptLevel)level,
        .exam_format = sqlite3_column_text(stmt, 9)[0] == 'j' ? FORMAT_JLPT : FORMAT_CUSTOM,
        .selection_mode = sqlite3_column_text(stmt, 11)[0] == 'b' ? SELECT_BY_TYPE : SELECT_TOTAL
    };
    AppErrorCode code = copy_column(stmt, 1, &room->room_code);
    if (code == APP_OK) code = copy_column(stmt, 3, &room->owner_name);
    return code;
}

/**
 * @brief Nạp phòng thi bản tóm tắt.
 * @par Luồng gọi
 * repo_room_results_page_tx() / room_details_tx() / service_room_join() → repo_room_summary_load_tx().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Ô của bên gọi nhận thông tin tóm tắt của phòng khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode repo_room_summary_load_tx(sqlite3 *db, int64_t id, RoomSummary *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!out) return exam_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT " SUMMARY_COLUMNS " FROM room_list WHERE exam_id=?1", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    RoomSummary result = {0};
    AppErrorCode code = rc == SQLITE_ROW ? summary_row(stmt, &result)
        : rc == SQLITE_DONE ? APP_ROOM_NOT_FOUND : exam_sql(rc);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else room_summary_free(&result);
    return exam_error(error, code);
}

typedef AppErrorCode (*ReadRow)(sqlite3_stmt *, void *);

/**
 * @brief Đọc trang dữ liệu.
 * @par Luồng gọi
 * repo_room_list_tx() / repo_room_members_page_tx() / repo_room_results_page_tx() → read_page().
 *
 * @par Các bước xử lý
 * Bước 1: Chạy statement SQLite đã bind (sqlite3_step).
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] rc Mã trạng thái do SQLite hoặc thao tác ngay trước đó trả về.
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @param[in] items Giá trị <code>items</code> do bên gọi truyền vào.
 * @param[in] item_size Giá trị <code>item</code> kích thước do bên gọi truyền vào.
 * @param[in] read Giá trị đọc do bên gọi truyền vào.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @param[out] more Ô nhận <code>more</code> do hàm tính từ dữ liệu đầu vào.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode read_page(sqlite3_stmt *stmt, int rc, Pagination page, void *items, size_t item_size,
                              ReadRow read, size_t *count, bool *more)
{
    /* Đọc tối đa limit + 1 dòng để biết còn trang sau. Ví dụ limit = 10 thì dòng thứ 11 chỉ bật
     * has_more, không được ghi vào mảng 10 ô.
     */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, page.limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, page.offset);
    if (rc != SQLITE_OK) return exam_sql(rc);
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (*count == (size_t)page.limit) {
            *more = true;
            return APP_OK;
        }
        AppErrorCode code = read(stmt, (unsigned char *)items + (*count)++ * item_size);
        if (code != APP_OK) return code;
    }
    return exam_sql(rc);
}

/**
 * @brief Lấy danh sách phòng thi.
 * @par Luồng gọi
 * service_room_list() → repo_room_list_tx().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] filter Trạng thái cần lọc và thông tin phân trang phòng do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận trang danh sách phòng khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode repo_room_list_tx(sqlite3 *db, const RoomFilter *filter, RoomPage *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!filter || !out || !page_valid(filter->page) ||
        (filter->has_status && (unsigned)filter->status > STATUS_FINISHED)) return exam_error(error, APP_INVALID_PAYLOAD);
    RoomPage result = {.page = filter->page, .items = calloc((size_t)filter->page.limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = result.items ? sqlite3_prepare_v2(db, "SELECT " SUMMARY_COLUMNS " FROM room_list "
        "WHERE ?1 IS NULL OR status=?1 ORDER BY exam_id DESC LIMIT ?2 OFFSET ?3", -1, &stmt, NULL) : SQLITE_NOMEM;
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    /* Giá trị SQL NULL bỏ qua bộ lọc trạng thái. Nếu có lọc, bind tên trạng thái tương ứng trước
     * khi lấy trang.
     */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, filter->has_status ? room_status_names[filter->status] : NULL, -1, SQLITE_STATIC);
    /* Đọc các cột từ view service_room_list, gồm trạng thái, chủ phòng, số câu và số thành viên.
     * read_page dùng thêm một dòng để biết còn trang sau hay không.
     */
    AppErrorCode code = read_page(stmt, rc, result.page, result.items, sizeof *result.items,
                                  summary_row, &result.count, &result.has_more);
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else room_page_free(&result);
    return exam_error(error, code);
}

/**
 * @brief Tính hoặc chuyển thành viên dòng dùng trong vòng đời phòng thi.
 * @par Luồng gọi
 * member_row().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper copy_column().
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode member_row(sqlite3_stmt *stmt, void *out)
{
    Member *item = out;
    *item = (Member){.user_id=sqlite3_column_int64(stmt, 0),.is_owner=sqlite3_column_int(stmt, 2)!=0,
        .joined_at=sqlite3_column_int64(stmt, 3),.submitted_at=exam_nullable(stmt, 4)};
    return copy_column(stmt, 1, &item->display_name);
}

/**
 * @brief Tính hoặc chuyển phòng thi <code>members</code> trang dữ liệu dùng trong vòng đời
 *   phòng thi.
 * @par Luồng gọi
 * service_room_list_members() → repo_room_members_page_tx().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] in ID phòng và tham số phân trang do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận trang thành viên phòng khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode repo_room_members_page_tx(sqlite3 *db, const RoomPageInput *in, MemberPage *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!in || !out || !page_valid(in->page)) return exam_error(error, APP_INVALID_PAYLOAD);
    MemberPage result = {.page = in->page, .items = calloc((size_t)in->page.limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = result.items ? sqlite3_prepare_v2(db, "SELECT a.user_id,u.display_name,a.user_id=e.owner_id,a.joined_at,a.submitted_at "
        "FROM attempts a JOIN users u ON u.id=a.user_id JOIN exams e ON e.id=a.exam_id "
        /* Xếp chủ phòng trước khi phân trang; các thành viên còn lại giữ thứ tự user_id. */
        "WHERE a.exam_id=?1 AND e.mode='room' ORDER BY (a.user_id=e.owner_id) DESC,a.user_id LIMIT ?2 OFFSET ?3", -1, &stmt, NULL) : SQLITE_NOMEM;
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, in->exam_id);
    AppErrorCode code = read_page(stmt, rc, result.page, result.items, sizeof *result.items,
                                  member_row, &result.count, &result.has_more);
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else member_page_free(&result);
    return exam_error(error, code);
}

/**
 * @brief Ghi <code>membership</code>.
 * @par Luồng gọi
 * repo_room_member_insert_tx() / repo_room_member_delete_tx() → membership_write().
 *
 * @par Các bước xử lý
 * Bước 1: Gán mã lỗi và trả mã cho bên gọi (exam_error).
 * Bước 2: Chạy statement SQLite đã bind (sqlite3_step).
 * Bước 3: Giải phóng statement SQLite (sqlite3_finalize).
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode membership_write(sqlite3 *db, const char *query, int64_t id, int64_t user, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, query, -1, &stmt, NULL);
    /* Thao tác dựa trên cặp mã phòng và người dùng. Tầng gọi xem sqlite3_changes để biết JOIN vừa
     * tạo dòng hay thành viên đã có từ trước.
     */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, user);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return exam_error(error, exam_sql(rc));
}

/**
 * @brief Thêm phòng thi thành viên.
 * @par Luồng gọi
 * service_room_join() → repo_room_member_insert_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper membership_write().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode repo_room_member_insert_tx(sqlite3 *db, int64_t id, int64_t user, AppError *error)
{
    return membership_write(db, "INSERT INTO attempts(exam_id,user_id) "
        "SELECT id,?2 FROM exams WHERE id=?1 AND mode='room' AND started_at IS NULL "
        "ON CONFLICT(exam_id,user_id) DO NOTHING", id, user, error);
}

/**
 * @brief Xóa phòng thi thành viên.
 * @par Luồng gọi
 * service_room_leave() → repo_room_member_delete_tx().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper membership_write().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode repo_room_member_delete_tx(sqlite3 *db, int64_t id, int64_t user, AppError *error)
{
    return membership_write(db, "DELETE FROM attempts WHERE exam_id=?1 AND user_id=?2 AND EXISTS("
        "SELECT 1 FROM exams WHERE id=?1 AND mode='room' AND started_at IS NULL AND owner_id<>?2)", id, user, error);
}

/**
 * @brief Tính hoặc chuyển kết quả dòng dùng trong vòng đời phòng thi.
 * @par Luồng gọi
 * result_row().
 *
 * @par Các bước xử lý
 * Bước 1: Thực hiện helper exam_enum().
 * Bước 2: Thực hiện helper copy_column().
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode result_row(sqlite3_stmt *stmt, void *out)
{
    RoomResult *item = out;
    int reason = exam_enum((const char *)sqlite3_column_text(stmt, 5), exam_submit_reasons, 4);
    if (reason < SUBMIT_MANUAL) return APP_INTERNAL_ERROR;
    item->result = (Result){.exam_id=sqlite3_column_int64(stmt, 0),.user_id=sqlite3_column_int64(stmt, 1),
        .mode=MODE_ROOM,.started_at=sqlite3_column_int64(stmt, 3),.submitted_at=sqlite3_column_int64(stmt, 4),
        .submit_reason=(SubmitReason)reason,.correct_count=sqlite3_column_int64(stmt, 6),
        .question_count=sqlite3_column_int64(stmt, 7)};
    AppErrorCode code = copy_column(stmt, 2, &item->result.room_code);
    if (code == APP_OK) code = copy_column(stmt, 8, &item->display_name);
    return code;
}

/**
 * @brief Tính hoặc chuyển phòng thi <code>results</code> trang dữ liệu dùng trong vòng đời
 *   phòng thi.
 * @par Luồng gọi
 * service_room_get_results() → repo_room_results_page_tx() → repo_room_summary_load_tx().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] in ID phòng và tham số phân trang do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận trang kết quả của các thành viên khi thao tác có kết
 *   quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_RESULTS_NOT_READY khi
 *   phòng chưa có kết quả để xem; APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã
 *   từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_room_results_page_tx(sqlite3 *db, const RoomPageInput *in, RoomResultPage *out, AppError *error)
{
    if (!room_tx(db)) return exam_error(error, APP_INVALID_STATE);
    if (!in || !out || !page_valid(in->page)) return exam_error(error, APP_INVALID_PAYLOAD);
    RoomSummary room = {0};
    AppErrorCode code = repo_room_summary_load_tx(db, in->exam_id, &room, NULL);
    /* Chặn xem điểm trước khi phòng kết thúc, kể cả khi đã có người nộp sớm. */
    if (code == APP_OK && room.status != STATUS_FINISHED) code = APP_RESULTS_NOT_READY;
    if (code == APP_OK && !room.question_count.has_value) code = APP_INTERNAL_ERROR;
    int64_t question_count = room.question_count.value;
    room_summary_free(&room);
    if (code != APP_OK) return exam_error(error, code);
    RoomResultPage result = {.exam_id=in->exam_id, .question_count=question_count, .page=in->page,
        .items=calloc((size_t)in->page.limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = result.items ? sqlite3_prepare_v2(db, "SELECT exam_id,user_id,room_code,started_at,submitted_at,submit_reason,"
        "correct_count,question_count,display_name FROM room_results WHERE exam_id=?1 ORDER BY user_id LIMIT ?2 OFFSET ?3",
        -1, &stmt, NULL) : SQLITE_NOMEM;
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, in->exam_id);
    /* View room_results cho điểm từng thành viên. Tổng số câu của phòng được giữ ở cấp trang, còn
     * mỗi dòng mang số câu đúng và lý do nộp.
     */
    code = read_page(stmt, rc, result.page, result.items, sizeof *result.items,
                     result_row, &result.count, &result.has_more);
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else room_result_page_free(&result);
    return exam_error(error, code);
}
