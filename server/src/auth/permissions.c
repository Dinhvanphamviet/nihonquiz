/* T07 - Đinh Văn Phạm Việt: kiểm tra danh tính hiện tại, không tin payload. */
#include "auth_internal.h"

/**
 * @brief Xác thực phiên và lấy tài khoản hiện tại trong transaction của bên gọi.
 *
 * Xác minh như require_authenticated nhưng dùng transaction bên gọi.
 * @param[in,out] services DB/registry mượn.
 * @param[in] context Kết nối đã được server tạo.
 * @param[in] now Thời gian giây dùng kiểm tra hạn phiên.
 * @param[out] out User độc lập, role đọc từ DB.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi xác thực/DB; không tự commit/rollback.
 */
AppErrorCode require_authenticated_tx(ServiceContext *services, const RequestContext *context,
    int64_t now, User *out, AppError *error)
{
    /* Bước 1: Kiểm tra services, registry, HELLO và giao dịch đang mở. */
    if (!services || !context || !out || !services->sessions) return auth_error(error, APP_INVALID_STATE);
    /* Chưa hoàn tất HELLO thì dừng trước khi tra phiên hoặc cấp quyền truy cập. */
    if (!context->hello_complete) return auth_error(error, APP_HANDSHAKE_REQUIRED);
    if (!auth_tx(services->db)) return auth_error(error, APP_INVALID_STATE);
    /* Bước 2: Tra binding, phân biệt chưa đăng nhập với phiên mất hiệu lực; kiểm tra lại phiên trong DB. */
    bool bound = false; SessionRecord session = {0};
    AppErrorCode code = session_binding_lookup(services->sessions, context->connection, &bound, &session, error);
    if (code != APP_OK) return code;
    /* Tách trường hợp chưa đăng nhập khỏi trường hợp mất liên kết của phiên đã có. */
    if (!bound) return auth_error(error, context->has_session ? APP_INVALID_SESSION : APP_AUTH_REQUIRED);
    code = repo_check_bound_session_tx(services->db, services->sessions, context->connection, now, &session, error);
    /* Bước 3: Đọc User hiện tại theo session.user_id; tài khoản không còn tồn tại được xem là phiên không hợp lệ. */
    bool found = false;
    if (code == APP_OK) code = repo_find_user_by_id_tx(services->db, session.user_id, &found, out, error);
    /* Nếu không còn hồ sơ tương ứng, không dùng quyền cũ lưu ở kết nối. */
    return auth_error(error, code == APP_OK && !found ? APP_INVALID_SESSION : code);
}

/**
 * @brief Xác thực phiên và lấy tài khoản hiện tại bằng transaction đọc do hàm tự quản lý.
 *
 * Tự mở transaction đọc, xác minh binding/DB rồi lấy User hiện tại.
 * @param[in,out] services DB/registry mượn; không được có transaction lồng.
 * @param[in] context Snapshot kết nối; không dùng user_id/role do payload khai báo.
 * @param[in] now Unix timestamp giây.
 * @param[out] out User thuộc bên gọi khi thành công.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, HANDSHAKE_REQUIRED, AUTH_REQUIRED, INVALID_SESSION hoặc lỗi DB.
 */
AppErrorCode require_authenticated(ServiceContext *services, const RequestContext *context,
    int64_t now, User *out, AppError *error)
{
    /* Bước 1: Mở giao dịch đọc sau khi kiểm tra services và out. */
    if (!services || !out) return auth_error(error, APP_INVALID_STATE);
    AppErrorCode code = database_begin_read(services->db);
    if (code != APP_OK) return auth_error(error, code);
    /* Bước 2: Gọi require_authenticated_tx và commit khi thành công; lỗi thì rollback và dọn User đầu ra. */
    code = require_authenticated_tx(services, context, now, out, error);
    if (code == APP_OK) code = database_commit(services->db);
    /* Khi kiểm tra hoặc commit lỗi, loại hồ sơ tạm để tầng gọi không sử dụng quyền chưa xác nhận. */
    if (code != APP_OK) { database_rollback(services->db); user_free(out); }
    return auth_error(error, code);
}

/**
 * @brief Xác thực phiên và kiểm tra tài khoản hiện tại có quyền quản trị viên hay không.
 *
 * Xác minh phiên và role admin hiện tại, không có bypass quyền phòng/bài.
 * @param[in,out] services DB có transaction và registry hiện hành.
 * @param[in] context Kết nối đã xác minh phía server.
 * @param[in] now Thời gian giây.
 * @param[out] out User thuộc bên gọi; rỗng khi FORBIDDEN.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, FORBIDDEN hoặc lỗi xác thực/DB.
 */
AppErrorCode require_admin_tx(ServiceContext *services, const RequestContext *context,
    int64_t now, User *out, AppError *error)
{
    /* Bước 1: Xác minh phiên và đọc User hiện tại trong giao dịch của caller. */
    AppErrorCode code = require_authenticated_tx(services, context, now, out, error);
    /* Dọn hồ sơ vừa đọc khi người dùng không phải admin, tránh trả dữ liệu qua nhánh từ chối. */
    /* Bước 2: Nếu role khác admin, giải phóng User và trả APP_FORBIDDEN; nếu không, giữ kết quả xác thực. */
    if (code == APP_OK && out->role != ROLE_ADMIN) { user_free(out); code = APP_FORBIDDEN; }
    return auth_error(error, code);
}

/**
 * @brief Kiểm tra quyền thành viên phòng, chủ phòng hoặc chủ lượt làm bài theo loại quyền được yêu cầu.
 *
 * Kiểm tra resource trước quyền; không có ngoại lệ cho role admin.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] user_id ID tài khoản mà thao tác đang áp dụng.
 * @param[in] exam_id ID bài thi hoặc phòng được yêu cầu.
 * @param[in] kind Giá trị <code>kind</code> do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_FORBIDDEN khi người gọi
 *   không có quyền; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode require_resource(sqlite3 *db, int64_t user_id, int64_t exam_id, int kind, AppError *error)
{
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (user_id <= 0 || user_id > NQ_MAX_SAFE_INTEGER || exam_id <= 0 || exam_id > NQ_MAX_SAFE_INTEGER)
        return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT mode,owner_id,EXISTS(SELECT 1 FROM attempts WHERE exam_id=exams.id AND user_id=?1) FROM exams WHERE id=?2", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, user_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, exam_id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* Phân biệt tài nguyên không tồn tại với tài nguyên có thật nhưng người dùng không có quyền. */
    AppErrorCode missing = kind == 2 ? APP_EXAM_NOT_FOUND : APP_ROOM_NOT_FOUND;
    AppErrorCode code = missing;
    if (rc == SQLITE_ROW) {
        const char *mode = (const char *)sqlite3_column_text(stmt, 0);
        if (kind != 2 && (!mode || strcmp(mode, "room"))) code = missing;
        else code = (kind == 1 ? sqlite3_column_int64(stmt, 1) == user_id : sqlite3_column_int(stmt, 2) != 0) ? APP_OK : APP_FORBIDDEN;
    } else if (rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return auth_error(error, code);
}

/**
 * @brief Kiểm tra người dùng đã xác thực có lượt tham gia trong phòng thi được yêu cầu hay không.
 *
 * Kiểm tra membership attempts của phòng; không tự xác thực user.
 * @param[in] db DB trong transaction bên gọi.
 * @param[in] user_id ID đã được require_authenticated xác minh.
 * @param[in] exam_id Phải là phòng mode room.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return ROOM_NOT_FOUND nếu thiếu/sai mode; FORBIDDEN nếu chưa là thành viên.
 */
AppErrorCode require_room_member_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error)
{
    /* Bước 1: Chọn chế độ kiểm tra thành viên phòng bằng giá trị 0 của require_resource. Chuyển DB, user_id, exam_id và trả nguyên kết quả kiểm tra quyền. */
    return require_resource(db, user_id, exam_id, 0, error);
}
/**
 * @brief Kiểm tra người dùng đã xác thực có phải chủ phòng thi được yêu cầu hay không.
 *
 * Kiểm tra chủ phòng theo owner_id, không yêu cầu role admin.
 * @param[in] db DB trong transaction bên gọi.
 * @param[in] user_id Danh tính đã được xác minh.
 * @param[in] exam_id Phòng cần kiểm tra.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, ROOM_NOT_FOUND, FORBIDDEN hoặc lỗi DB.
 */
AppErrorCode require_room_owner_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error)
{
    /* Bước 1: Chọn chế độ kiểm tra chủ phòng bằng giá trị 1 của require_resource. Chuyển DB, user_id, exam_id và trả nguyên kết quả kiểm tra quyền. */
    return require_resource(db, user_id, exam_id, 1, error);
}
/**
 * @brief Kiểm tra người dùng đã xác thực có lượt làm bài trong bài thi được yêu cầu hay không.
 *
 * Kiểm tra user có attempt của bài, áp dụng cả room/practice.
 * @param[in] db DB trong transaction bên gọi.
 * @param[in] user_id Danh tính đã xác minh, không lấy từ payload.
 * @param[in] exam_id ID bài cần kiểm tra.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, EXAM_NOT_FOUND, FORBIDDEN hoặc lỗi DB.
 */
AppErrorCode require_attempt_owner_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error)
{
    /* Bước 1: Chọn chế độ kiểm tra chủ lượt làm bài bằng giá trị 2 của require_resource. Chuyển DB, user_id, exam_id và trả nguyên kết quả kiểm tra quyền. */
    return require_resource(db, user_id, exam_id, 2, error);
}
