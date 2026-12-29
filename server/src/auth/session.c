/* T07 - Đinh Văn Phạm Việt: phiên DB v6 và registry độc lập với socket. */
#include "auth_internal.h"
#include <sodium.h>

typedef struct { SessionRecord session; ConnectionKey key; } Binding;
struct SessionRegistry { Binding *items; size_t count, capacity; };

/**
 * @brief Xác định hai khóa có đại diện cho cùng một đời kết nối hay không.
 *
 * So khớp cả ID và generation, tránh callback socket cũ gỡ phiên mới.
 * @param[in] a Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[in] b Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @return true khi giống nhau khóa; false khi không thỏa điều kiện đó.
 */
static bool same_key(ConnectionKey a, ConnectionKey b) {
    /* Bước 1: So sánh ID của hai khóa kết nối. Chỉ trả true khi cả ID và generation đều bằng nhau, tránh nhầm kết nối dùng lại ID. */
    return a.id == b.id && a.generation == b.generation;
}

/**
 * @brief Khởi tạo nơi quản lý liên kết giữa kết nối và phiên đăng nhập trong bộ nhớ.
 *
 * Tạo map phiên cho vòng I/O một luồng; registry không sở hữu socket/token gốc.
 * @param[out] out Registry rỗng thuộc bên gọi, thường là app của Quân.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc INTERNAL_ERROR khi cấp phát lỗi.
 */
AppErrorCode session_registry_create(SessionRegistry **out, AppError *error)
{
    /* Bước 1: Kiểm tra ô nhận registry và cấp phát cấu trúc được điền bằng 0. */
    if (!out) return auth_error(error, APP_INVALID_PAYLOAD);
    *out = calloc(1, sizeof **out);
    /* Bước 2: Trả APP_OK khi cấp phát được, nếu không trả APP_INTERNAL_ERROR. */
    return auth_error(error, *out ? APP_OK : APP_INTERNAL_ERROR);
}

/**
 * @brief Giải phóng nơi quản lý liên kết phiên và đặt con trỏ của bên gọi về NULL.
 *
 * Hủy registry và đặt NULL.
 * @param[in,out] registry Bảng liên kết giữa khóa kết nối và phiên đã xác thực do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 */
void session_registry_destroy(SessionRegistry **registry)
{
    /* Bước 1: Bỏ qua registry NULL hoặc registry đã được hủy. */
    if (!registry || !*registry) return;
    /* Bước 2: Free mảng binding, free registry và đặt con trỏ của caller về NULL. */
    free((*registry)->items); free(*registry); *registry = NULL;
}

/**
 * @brief Dự trữ dung lượng để có thể gắn thêm phiên vào kết nối.
 *
 * Chừa chỗ cho phiên đăng nhập.
 * @param[in,out] registry Bảng liên kết giữa khóa kết nối và phiên đã xác thực do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu
 *   lỗi phát sinh ở đó.
 */
AppErrorCode session_reserve(SessionRegistry *registry, AppError *error)
{
    /* Bước 1: Kiểm tra registry và trả ngay nếu mảng còn chỗ; kiểm tra tràn trước khi tăng dung lượng. */
    if (!registry) return auth_error(error, APP_INVALID_STATE);
    if (registry->count < registry->capacity) return auth_error(error, APP_OK);
    /* Kiểm tra tràn số trước khi nhân đôi sức chứa và đổi số phần tử thành số byte. */
    if (registry->capacity > SIZE_MAX / 2 / sizeof(Binding)) return auth_error(error, APP_INTERNAL_ERROR);
    /* Bước 2: Tăng capacity gấp đôi hoặc khởi tạo 16 phần tử, realloc vào biến tạm. */
    size_t capacity = registry->capacity ? registry->capacity * 2 : 16;
    Binding *items = realloc(registry->items, capacity * sizeof *items);
    /* Nếu realloc thất bại, con trỏ cũ vẫn còn hiệu lực nên giữ nguyên danh sách phiên. */
    /* Bước 3: Chỉ cập nhật items/capacity sau cấp phát thành công để giữ nguyên registry khi lỗi. */
    if (!items) return auth_error(error, APP_INTERNAL_ERROR);
    registry->items = items; registry->capacity = capacity;
    return auth_error(error, APP_OK);
}

/**
 * @brief Gắn phiên đăng nhập với kết nối và xác định kết nối cũ bị thay thế nếu có.
 *
 * Chuyển binding nguyên tử trên vòng I/O một luồng; không giữ con trỏ socket.
 * @param[in,out] registry Map do app sở hữu.
 * @param[in] session Record đã được service xác minh và commit.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[out] out Key cũ cần SESSION_REPLACED/đóng nếu had_previous=true.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; ALREADY_AUTHENTICATED nếu key đã gắn phiên khác; lỗi cấp phát không đổi
 *   map.
 */
AppErrorCode session_bind_connection(SessionRegistry *registry, const SessionRecord *session,
    ConnectionKey key, SessionBindingChange *out, AppError *error)
{
    if (out) *out = (SessionBindingChange){0};
    if (!registry || !session || !out || !key.id || !key.generation || session->id <= 0 || session->user_id <= 0
        || session->id > NQ_MAX_SAFE_INTEGER || session->user_id > NQ_MAX_SAFE_INTEGER
        || !auth_time(session->created_at) || session->created_at > NQ_MAX_SAFE_INTEGER - NQ_SESSION_TTL_SECONDS
        || session->expires_at != session->created_at + NQ_SESSION_TTL_SECONDS)
        return auth_error(error, APP_INVALID_PAYLOAD);
    size_t existing = registry->count;
    /* Bước 1: kiểm tra toàn map trước khi thay đổi để tránh gắn hai phiên vào cùng key. */
    for (size_t i = 0; i < registry->count; ++i) {
        /* Không cho một kết nối đã gắn phiên chuyển sang phiên khác mà chưa đăng xuất. */
        if (same_key(registry->items[i].key, key) && registry->items[i].session.id != session->id)
            return auth_error(error, APP_ALREADY_AUTHENTICATED);
        if (registry->items[i].session.id == session->id) existing = i;
    }
    if (existing < registry->count) {
        /* Bước 2: thay binding cũ ngay trong cùng lượt gọi trên vòng I/O một luồng. */
        Binding *item = &registry->items[existing];
        if (!same_key(item->key, key)) { out->had_previous = true; out->previous = item->key; }
        *item = (Binding){ *session, key };
    } else {
        /* Bước 3: nhánh thêm mới chỉ sửa count sau khi cấp phát thành công. */
        AppErrorCode code = session_reserve(registry, error);
        if (code != APP_OK) return code;
        registry->items[registry->count++] = (Binding){ *session, key };
    }
    return auth_error(error, APP_OK);
}

/**
 * @brief Gỡ liên kết phiên của đúng kết nối được chỉ định khỏi bộ nhớ.
 *
 * Gỡ đúng ID/generation, không thu hồi DB.
 * @param[in,out] registry Bảng liên kết giữa khóa kết nối và phiên đã xác thực do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 */
void session_detach_connection(SessionRegistry *registry, ConnectionKey key)
{
    /* Bước 1: Bỏ qua registry NULL; duyệt các binding và so sánh cả ID lẫn generation. */
    if (!registry) return;
    for (size_t i = 0; i < registry->count; ++i) {
        if (same_key(registry->items[i].key, key)) {
            /* Bước 2: Khi tìm thấy, đưa phần tử cuối vào vị trí bị gỡ, giảm count rồi kết thúc. */
            registry->items[i] = registry->items[--registry->count]; return;
        }
    }
}

/**
 * @brief Tìm và sao chép phiên đang gắn với kết nối trong bộ nhớ.
 *
 * Sao chép binding để net cập nhật context; không thay kiểm tra DB/hạn phiên.
 * @param[in] registry Map mượn.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[out] found false khi không còn gắn phiên.
 * @param[out] out Bản sao record, không giữ con trỏ vào map.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc INVALID_STATE khi thiếu map/key/đầu ra.
 */
AppErrorCode session_binding_lookup(const SessionRegistry *registry, ConnectionKey key,
    bool *found, SessionRecord *out, AppError *error)
{
    /* Bước 1: Xóa đầu ra found/out và kiểm tra registry cùng khóa kết nối. */
    if (found) *found = false;
    if (out) *out = (SessionRecord){0};
    if (!registry || !found || !out || !key.id || !key.generation) return auth_error(error, APP_INVALID_STATE);
    /* Bước 2: Duyệt binding; gặp đúng khóa thì sao chép SessionRecord, đặt found=true và trả APP_OK. */
    for (size_t i = 0; i < registry->count; ++i) {
        if (same_key(registry->items[i].key, key)) { *found = true; *out = registry->items[i].session; break; }
    }
    return auth_error(error, APP_OK);
}

/**
 * @brief Tạo bản ghi phiên từ dòng kết quả truy vấn SQLite.
 *
 * Đọc record từ statement chỉ chứa phiên đã kiểm tra hợp lệ.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @return Giá trị kiểu <code>SessionRecord</code> tương ứng với kết quả xử lý.
 */
static SessionRecord read_session(sqlite3_stmt *stmt)
{
    /* Bước 1: Đọc bốn cột số nguyên theo thứ tự ID phiên, ID tài khoản, thời điểm tạo và hết hạn. Ghép các giá trị thành SessionRecord và trả theo giá trị cho caller. */
    return (SessionRecord){sqlite3_column_int64(stmt, 0), sqlite3_column_int64(stmt, 1),
        sqlite3_column_int64(stmt, 2), sqlite3_column_int64(stmt, 3)};
}

/**
 * @brief Tạo phiên đăng nhập mới trong database và cấp token khôi phục phiên cho bên gọi.
 *
 * Tạo token CSPRNG 32 byte, lưu SHA-256 của 64 byte ASCII vào BLOB DB v6.
 *
 * @par Luồng Client → Server — login() → sendAccountRequest() → LOGIN → handle_login() → service_login() → repo_find_user_by_username_tx() → verify_credentials() → repo_find_user_by_id_tx() → repo_create_session_tx()
 *
 * @param[in] db DB trong transaction ghi của bên gọi.
 * @param[in] user_id Tài khoản đã xác thực.
 * @param[in] now Thời điểm LOGIN; hạn tuyệt đối now+86400, có kiểm tra tràn.
 * @param[out] out Ô của bên gọi nhận bản ghi phiên đang được lưu trong SQLite khi thao tác có
 *   kết quả.
 * @param[in,out] credentials Giá trị thông tin đăng nhập của bên gọi, được cập nhật trong
 *   lượt này.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi dữ liệu/DB/cấp phát; không commit hoặc bind.
 */
AppErrorCode repo_create_session_tx(sqlite3 *db, int64_t user_id, int64_t now,
    SessionRecord *out, SessionCredentials *credentials, AppError *error)
{
    if (out) *out = (SessionRecord){0};
    if (credentials) session_credentials_clear(credentials);
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!out || !credentials || user_id <= 0 || user_id > NQ_MAX_SAFE_INTEGER || !auth_time(now)
        || now > NQ_MAX_SAFE_INTEGER - NQ_SESSION_TTL_SECONDS) return auth_error(error, APP_INVALID_PAYLOAD);
    if (sodium_init() < 0) return auth_error(error, APP_INTERNAL_ERROR);
    /* Bước 1: token gốc chỉ thuộc credentials; digest tính trên chuỗi ASCII, không trên raw bytes. */
    unsigned char random[NQ_SESSION_RANDOM_BYTES], digest[crypto_hash_sha256_BYTES];
    randombytes_buf(random, sizeof random);
    sodium_bin2hex(credentials->resume_token, sizeof credentials->resume_token, random, sizeof random);
    crypto_hash_sha256(digest, (const unsigned char *)credentials->resume_token, NQ_TOKEN_HEX_LENGTH);
    sodium_memzero(random, sizeof random);
    credentials->expires_at = now + NQ_SESSION_TTL_SECONDS;
    /* Bước 2: insert bằng bind BLOB; caller còn phải commit trước khi bind registry. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "INSERT INTO user_sessions(user_id,token_hash,created_at,expires_at) VALUES(?1,?2,?3,?4)", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, user_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_blob(stmt, 2, digest, sizeof digest, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, now);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, credentials->expires_at);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* Bước 3: dọn dữ liệu mật mã tạm ở cả nhánh thành công/lỗi. */
    sqlite3_finalize(stmt); sodium_memzero(digest, sizeof digest);
    /* Xóa token vừa tạo nếu INSERT lỗi để không trả một phiên chưa tồn tại trong DB. */
    if (rc != SQLITE_DONE) { session_credentials_clear(credentials); return auth_error(error, database_sqlite_error_code(rc)); }
    int64_t id = sqlite3_last_insert_rowid(db);
    /* ID không biểu diễn chính xác trên client thì bỏ credentials và để service hoàn tác. */
    if (id <= 0 || id > NQ_MAX_SAFE_INTEGER) { session_credentials_clear(credentials); return auth_error(error, APP_INTERNAL_ERROR); }
    *out = (SessionRecord){ id, user_id, now, credentials->expires_at };
    return auth_error(error, APP_OK);
}

/**
 * @brief Tìm phiên đăng nhập còn hiệu lực tương ứng với token khôi phục được cung cấp.
 *
 * Tra token hợp lệ trong snapshot bên gọi, không gia hạn hoặc đổi token.
 *
 * @par Luồng Client → Server — resumeSession() → RESUME_SESSION → handle_resume_session() → service_resume_session() → repo_lookup_valid_session_tx() → repo_find_user_by_id_tx() → finish_binding()
 *
 * @param[in] db DB trong transaction bên gọi.
 * @param[in] token Đúng 64 ký tự hex thường; token sai định dạng là INVALID_PAYLOAD.
 * @param[in] now Token hợp lệ khi now < expires_at và chưa thu hồi.
 * @param[out] out Record không chứa token/hash.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; token không có/hết hạn/thu hồi cùng trả INVALID_SESSION; lỗi DB riêng.
 */
AppErrorCode repo_lookup_valid_session_tx(sqlite3 *db, StringView token, int64_t now, SessionRecord *out, AppError *error)
{
    if (out) *out = (SessionRecord){0};
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!out || !auth_time(now) || !token.data || token.length != NQ_TOKEN_HEX_LENGTH)
        return auth_error(error, APP_INVALID_PAYLOAD);
    for (size_t i = 0; i < token.length; ++i)
        if (!((token.data[i] >= '0' && token.data[i] <= '9') || (token.data[i] >= 'a' && token.data[i] <= 'f')))
            return auth_error(error, APP_INVALID_PAYLOAD);
    if (sodium_init() < 0) return auth_error(error, APP_INTERNAL_ERROR);
    unsigned char digest[crypto_hash_sha256_BYTES];
    crypto_hash_sha256(digest, (const unsigned char *)token.data, token.length);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT s.id,s.user_id,s.created_at,s.expires_at FROM user_sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=?1 AND s.revoked_at IS NULL AND ?2<s.expires_at", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_blob(stmt, 1, digest, sizeof digest, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, now);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) *out = read_session(stmt);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt); sodium_memzero(digest, sizeof digest);
    /* Không có dòng hợp lệ thì từ chối token. Lỗi SQLite không chứng minh token hết hạn. */
    return auth_error(error, rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_INVALID_SESSION : database_sqlite_error_code(rc));
}

/**
 * @brief Xác minh phiên gắn với kết nối vẫn còn hiệu lực trong database.
 *
 * Xác minh binding hiện hành với DB trong transaction bên gọi.
 *
 * @par Luồng Client → Server — logout() → LOGOUT → handle_logout() → service_logout() → repo_check_bound_session_tx() → repo_revoke_session_tx() → session_detach_connection()
 *
 * Hàm này cũng được dùng khi kiểm tra quyền và quét phiên hết hạn.
 *
 * @param[in] db DB đang có transaction.
 * @param[in] registry Map mượn, luôn kiểm tra cả ID và generation.
 * @param[in] key Cặp ID và thế hệ của kết nối do bên gọi cung cấp.
 * @param[in] now Thời gian giây.
 * @param[out] out Record đã xác minh; không chứa role/token.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_SESSION hoặc lỗi DB/trạng thái.
 */
AppErrorCode repo_check_bound_session_tx(sqlite3 *db, const SessionRegistry *registry, ConnectionKey key,
    int64_t now, SessionRecord *out, AppError *error)
{
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (!auth_time(now) || !out) return auth_error(error, APP_INVALID_PAYLOAD);
    bool found = false; SessionRecord binding = {0};
    AppErrorCode code = session_binding_lookup(registry, key, &found, &binding, error);
    if (code != APP_OK) return code;
    /* Thiếu liên kết trong RAM thì không thể dựa vào phiên trong DB để xác thực socket này. */
    if (!found) return auth_error(error, APP_INVALID_SESSION);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT s.id,s.user_id,s.created_at,s.expires_at FROM user_sessions s JOIN users u ON u.id=s.user_id WHERE s.id=?1 AND s.user_id=?2 AND s.revoked_at IS NULL AND ?3<s.expires_at", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, binding.id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, binding.user_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, now);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) *out = read_session(stmt);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    /* Phiên đã hết hạn hoặc bị thu hồi sẽ không khớp truy vấn. Giữ riêng mã lỗi truy cập DB. */
    return auth_error(error, rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_INVALID_SESSION : database_sqlite_error_code(rc));
}

/**
 * @brief Thu hồi phiên đăng nhập được chỉ định trong database.
 *
 * Thu hồi một phiên trong DB; chưa gỡ registry trước khi bên gọi commit.
 *
 * @par Luồng Client → Server — logout() → LOGOUT → handle_logout() → service_logout() → repo_check_bound_session_tx() → repo_revoke_session_tx() → session_detach_connection()
 *
 * @param[in] db DB có transaction ghi.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời điểm thu hồi, không trước created_at.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_SESSION hoặc lỗi DB.
 */
AppErrorCode repo_revoke_session_tx(sqlite3 *db, int64_t id, int64_t now, AppError *error)
{
    /* Bước 1: Kiểm tra giao dịch, ID phiên và thời gian thu hồi. */
    if (!auth_tx(db)) return auth_error(error, APP_INVALID_STATE);
    if (id <= 0 || id > NQ_MAX_SAFE_INTEGER || !auth_time(now)) return auth_error(error, APP_INVALID_PAYLOAD);
    /* Bước 2: Bind now/ID vào UPDATE chỉ áp dụng cho phiên chưa thu hồi và đã được tạo, rồi step. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "UPDATE user_sessions SET revoked_at=?1 WHERE id=?2 AND revoked_at IS NULL AND created_at<=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, now);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* Bước 3: Ghi nhận số dòng đổi và finalize; trả APP_INVALID_SESSION nếu không đổi đúng một dòng. */
    bool changed = sqlite3_changes(db) == 1;
    sqlite3_finalize(stmt);
    /* UPDATE chạy xong nhưng không đổi dòng nào thì không xác nhận đã thu hồi phiên. */
    return auth_error(error, rc != SQLITE_DONE ? database_sqlite_error_code(rc) : changed ? APP_OK : APP_INVALID_SESSION);
}

/**
 * @brief Loại bỏ liên kết của các phiên không còn hiệu lực và tạo sự kiện kết thúc phiên cho tầng mạng.
 *
 * Tự mở snapshot đọc, gom hết hạn/thu hồi rồi gỡ binding sau thành công.
 * @param[in,out] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền
 *   khi cần.
 * @param[in] now Net gọi ít nhất mỗi giây bằng thời gian UTC hiện tại.
 * @param[out] out Batch rỗng đầu vào, trả SESSION_ENDED theo key để net gửi/đóng.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; lỗi DB/cấp phát giữ map nguyên vẹn và không trả batch một phần.
 */
AppErrorCode session_sweep_expired(ServiceContext *context, int64_t now, EventBatch *out, AppError *error)
{
    if (!context || !context->sessions || !out || out->items || out->count || !auth_time(now)) return auth_error(error, APP_INVALID_STATE);
    SessionRegistry *registry = context->sessions;
    AppErrorCode code = database_begin_read(context->db);
    if (code != APP_OK) return auth_error(error, code);
    /* Bước 1: chuẩn bị batch đầy đủ; lỗi DB/cấp phát không được gỡ map một phần. */
    DomainEvent *events = registry->count ? calloc(registry->count, sizeof *events) : NULL;
    if (registry->count && !events) code = APP_INTERNAL_ERROR;
    size_t count = 0;
    for (size_t i = 0; code == APP_OK && i < registry->count; ++i) {
        SessionRecord valid = {0};
        AppErrorCode checked = repo_check_bound_session_tx(context->db, registry, registry->items[i].key, now, &valid, NULL);
        if (checked == APP_OK) continue;
        /* Chỉ kết thúc phiên khi xác định được phiên không hợp lệ. Lỗi truy vấn làm dừng cả lượt quét. */
        if (checked != APP_INVALID_SESSION) { code = checked; break; }
        events[count++] = (DomainEvent){ .audience = AUDIENCE_CONNECTION, .connection = registry->items[i].key,
            .payload = { .type = EVENT_SESSION_ENDED, .data.session_ended.reason =
                now >= registry->items[i].session.expires_at ? SESSION_EXPIRED : SESSION_REVOKED } };
    }
    if (code == APP_OK) code = database_commit(context->db);
    /* Nếu quét hoặc commit thất bại, bỏ các sự kiện tạm và giữ nguyên liên kết đang dùng. */
    if (code != APP_OK) { database_rollback(context->db); free(events); return auth_error(error, code); }
    /* Bước 2: sau snapshot thành công mới vô hiệu quyền; net gửi event rồi đóng socket. */
    for (size_t i = 0; i < count; ++i) session_detach_connection(registry, events[i].connection);
    if (!count) { free(events); events = NULL; }
    *out = (EventBatch){events, count};
    return auth_error(error, APP_OK);
}
