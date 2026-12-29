/* T07 - Đinh Văn Phạm Việt: truy vấn tài khoản bằng statement có bind. */
#include "auth_internal.h"

/**
 * @brief Tạo thông tin tài khoản từ dòng kết quả truy vấn SQLite.
 *
 * Đọc profile công khai từ bốn cột đầu; lỗi giải phóng kết quả dở.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[out] out Ô của bên gọi nhận ID tài khoản, tên đăng nhập và tên hiển thị khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_user(sqlite3_stmt *stmt, User *out)
{
    /* Bước 1: Đọc ID và role từ dòng SQLite; từ chối ID ngoài miền hoặc role lạ. */
    out->id = sqlite3_column_int64(stmt, 0);
    const char *role = (const char *)sqlite3_column_text(stmt, 3);
    AppErrorCode code = out->id > 0 && out->id <= NQ_MAX_SAFE_INTEGER && role
        && (!strcmp(role, "user") || !strcmp(role, "admin")) ? APP_OK : APP_INTERNAL_ERROR;
    if (code == APP_OK) out->role = !strcmp(role, "admin") ? ROLE_ADMIN : ROLE_USER;
    /* Bước 2: Sao chép username và display_name vào User nếu các bước trước thành công. */
    if (code == APP_OK) code = auth_column(stmt, 1, &out->username);
    if (code == APP_OK) code = auth_column(stmt, 2, &out->display_name);
    /* Nếu chỉ sao chép được một phần hồ sơ, trả lại mọi chuỗi đã cấp phát. */
    /* Bước 3: Nếu đọc lỗi, dọn User đã tạo một phần; trả mã đọc dữ liệu. */
    if (code != APP_OK) user_free(out);
    return code;
}

/**
 * @brief Lưu tài khoản mới với quyền người dùng thông thường và trả thông tin đã lưu.
 *
 * Tạo user với role user trong transaction bên gọi, không nhận role từ đầu vào.
 *
 * @par Luồng Client → Server — register() → sendAccountRequest() → REGISTER → handle_register() → service_register() → repo_register_user_tx() → repo_find_user_by_id_tx()
 *
 * @param[in] db DB đang có transaction ghi.
 * @param[in] username Username đã chuẩn hóa bởi service.
 * @param[in] name Tên của đối tượng đang đọc hoặc ghi trong thao tác này.
 * @param[in] hash Chuỗi biểu diễn giá trị băm dùng trong kho xác thực.
 * @param[out] out Profile độc lập thuộc bên gọi.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, USERNAME_TAKEN, INVALID_STATE hoặc lỗi DB/cấp phát.
 */
AppErrorCode repo_register_user_tx(sqlite3 *db, StringView username, StringView name,
    StringView hash, User *out, AppError *error)
{
    /* Không tự mở giao dịch trong repository vì service còn phải quyết định commit hay rollback. */
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!out || username.length > NQ_USERNAME_MAX_BYTES || name.length > NQ_DISPLAY_NAME_MAX_BYTES || hash.length > 1024
        || !auth_text(username) || !auth_text(name) || !auth_text(hash))
        return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    int rc = sqlite3_prepare_v2(db, "INSERT INTO users(username,display_name,password_hash,role) VALUES(?1,?2,?3,'user')", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, username.data, (int)username.length, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 2, name.data, (int)name.length, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 3, hash.data, (int)hash.length, SQLITE_TRANSIENT);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    int extended = sqlite3_extended_errcode(db);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    /* Chỉ vi phạm ràng buộc duy nhất mới báo trùng tên. Lỗi khóa hoặc I/O phải giữ mã SQLite tương ứng. */
    if (rc != SQLITE_DONE) return auth_error(error, extended == SQLITE_CONSTRAINT_UNIQUE ? APP_USERNAME_TAKEN : database_sqlite_error_code(rc));
    bool found = false;
    AppErrorCode code = repo_find_user_by_id_tx(db, sqlite3_last_insert_rowid(db), &found, out, error);
    /* INSERT thành công nhưng không đọc lại được người dùng là lỗi nội bộ, service phải hoàn tác. */
    return auth_error(error, code == APP_OK && !found ? APP_INTERNAL_ERROR : code);
}

/**
 * @brief Tìm tài khoản theo tên đăng nhập để lấy thông tin đối chiếu mật khẩu.
 *
 * Tra tài khoản và hash nội bộ trong snapshot bên gọi.
 *
 * @par Luồng Client → Server — login() → sendAccountRequest() → LOGIN → handle_login() → service_login() → repo_find_user_by_username_tx() → verify_credentials() → repo_find_user_by_id_tx() → repo_create_session_tx()
 *
 * @param[in] db DB đang có transaction.
 * @param[in] username Username đã chuẩn hóa, so khớp NOCASE trong DB.
 * @param[out] found false khi không có, không coi là lỗi.
 * @param[out] out Record độc lập; không đưa password_hash vào response/log.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi DB/cấp phát/đầu vào.
 */
AppErrorCode repo_find_user_by_username_tx(sqlite3 *db, StringView username, bool *found, UserAuthRecord *out, AppError *error)
{
    if (found) *found = false;
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!found || !out || username.length > NQ_USERNAME_MAX_BYTES || !auth_text(username)) return auth_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT id,username,display_name,role,password_hash FROM users WHERE username=?1", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, username.data, (int)username.length, SQLITE_TRANSIENT);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = APP_OK;
    /* SQLITE_DONE nghĩa là không có tài khoản. Lỗi truy vấn khác phải báo riêng để tránh kết luận sai mật khẩu. */
    if (rc == SQLITE_ROW) {
        code = read_user(stmt, &out->user);
        if (code == APP_OK) code = auth_column(stmt, 4, &out->password_hash);
        if (code == APP_OK) *found = true;
    } else if (rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    /* Không để lại bản ghi chứa hash hoặc hồ sơ chưa đọc đủ khi truy vấn thất bại. */
    if (code != APP_OK) user_auth_record_free(out);
    return auth_error(error, code);
}

/**
 * @brief Tìm thông tin tài khoản và quyền hiện tại theo ID người dùng.
 *
 * Đọc profile và role hiện tại từ DB, không lấy role từ registry.
 *
 * @par Luồng Client → Server — getProfile() → sendAccountRequest() → GET_PROFILE → handle_get_profile() → service_get_profile() → require_authenticated() → require_authenticated_tx() → repo_find_user_by_id_tx()
 *
 * LOGIN và RESUME_SESSION cũng đọc lại người dùng. require_authenticated_tx() dùng hàm này khi kiểm tra phiên.
 *
 * @param[in] db DB có transaction của bên gọi.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] found false khi tài khoản không tồn tại.
 * @param[out] out Profile sở hữu bộ nhớ, không có hash/token.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi DB/cấp phát/đầu vào.
 */
AppErrorCode repo_find_user_by_id_tx(sqlite3 *db, int64_t id, bool *found, User *out, AppError *error)
{
    /* Bước 1: Đặt found=false; kiểm tra giao dịch đang mở, ID và các con trỏ đầu ra. */
    if (found) *found = false;
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!out || !found || id <= 0 || id > NQ_MAX_SAFE_INTEGER) return auth_error(error, APP_INVALID_PAYLOAD);
    /* Bước 2: Prepare SELECT theo ID, bind tham số rồi step; có dòng thì đọc User và đặt found. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT id,username,display_name,role FROM users WHERE id=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = APP_OK;
    /* Không có dòng thì trả found=false, để service phân biệt tài khoản vắng mặt với phiên không hợp lệ. */
    if (rc == SQLITE_ROW) { code = read_user(stmt, out); if (code == APP_OK) *found = true; }
    /* Bước 3: Phân biệt không có dòng với lỗi SQLite, finalize statement rồi trả mã tương ứng. */
    else if (rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
    sqlite3_finalize(stmt);
    return auth_error(error, code);
}

/**
 * @brief Cập nhật tên hiển thị của tài khoản theo ID và trả thông tin sau cập nhật.
 *
 * Chỉ cập nhật display_name trong transaction ghi của bên gọi.
 *
 * @par Luồng Client → Server — updateProfile() → sendAccountRequest() → UPDATE_PROFILE → handle_update_profile() → service_update_profile() → repo_update_profile_tx() → repo_find_user_by_id_tx()
 *
 * @param[in] db DB đang có transaction ghi.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] name Tên đã chuẩn hóa.
 * @param[out] found false khi user không còn tồn tại.
 * @param[out] out Profile độc lập sau cập nhật.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi DB/cấp phát/đầu vào.
 */
AppErrorCode repo_update_profile_tx(sqlite3 *db, int64_t id, StringView name, bool *found, User *out, AppError *error)
{
    /* Bước 1: Kiểm tra giao dịch, ID, tên hiển thị và đầu ra; khởi tạo found=false. */
    if (found) *found = false;
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!found || !out || id <= 0 || id > NQ_MAX_SAFE_INTEGER || name.length > NQ_DISPLAY_NAME_MAX_BYTES || !auth_text(name))
        return auth_error(error, APP_INVALID_PAYLOAD);
    /* Bước 2: Prepare UPDATE, bind tên và ID rồi thực thi; finalize cả khi SQLite báo lỗi. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "UPDATE users SET display_name=?1 WHERE id=?2", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, name.data, (int)name.length, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    /* Không đọc lại hồ sơ khi UPDATE lỗi vì có thể trả nhầm dữ liệu cũ như thể đã cập nhật. */
    /* Bước 3: Nếu UPDATE hoàn tất, đọc lại User theo ID để trả dữ liệu và trạng thái found. */
    if (rc != SQLITE_DONE) return auth_error(error, database_sqlite_error_code(rc));
    return repo_find_user_by_id_tx(db, id, found, out, error);
}
