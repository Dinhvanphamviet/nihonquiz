/* T07 - Đinh Văn Phạm Việt: điều phối transaction, không thao tác socket. */
#include "auth_internal.h"
#include "name_whitespace.h"
#include "clock.h"
#include <sodium.h>

/**
 * @brief Kiểm tra tên đăng nhập và chuẩn hóa chữ cái ASCII thành chữ thường.
 *
 * Chuẩn hóa username ASCII thành chữ thường, không trim mật khẩu/username.
 * @param[in] input Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode username_normalize(StringView input, char out[NQ_USERNAME_MAX_BYTES + 1])
{
    /* Kiểm tra số byte trước khi ghi vào bộ đệm có kích thước cố định. */
    /* Bước 1: Kiểm tra con trỏ và giới hạn byte của username. */
    if (!input.data || input.length < NQ_USERNAME_MIN_BYTES || input.length > NQ_USERNAME_MAX_BYTES) return APP_INVALID_PAYLOAD;
    /* Bước 2: Duyệt từng byte, đổi chữ hoa ASCII sang thường và từ chối ký tự ngoài chữ, số, gạch dưới, gạch ngang. */
    for (size_t i = 0; i < input.length; ++i) {
        unsigned char c = (unsigned char)input.data[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
        /* Từ chối ký tự ngoài tập cho phép thay vì bỏ ký tự và vô tình đổi tên đăng nhập. */
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return APP_INVALID_PAYLOAD;
        out[i] = (char)c;
    }
    /* Bước 3: Ghi ký tự kết thúc chuỗi vào buffer đầu ra rồi trả APP_OK. */
    out[input.length] = 0; return APP_OK;
}

/**
 * @brief Chuẩn hóa và kiểm tra tên hiển thị trước khi lưu vào tài khoản.
 *
 * Trim tên sau kiểm tra UTF-8; trả view mượn và đo giới hạn theo byte.
 * @param[in] input Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận chuỗi mượn gồm địa chỉ và số byte nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode name_normalize(StringView input, StringView *out)
{
    /* Bước 1: Kiểm tra giới hạn frame và tính hợp lệ của chuỗi đầu vào. */
    if (input.length > NQ_MAX_FRAME_BYTES || !auth_text(input)) return APP_INVALID_PAYLOAD;
    /* Bước 2: Giải mã từng code point UTF-8, ghi nhận biên byte đầu và cuối không phải khoảng trắng. */
    size_t start = input.length, end = 0;
    for (size_t i = 0; i < input.length;) {
        size_t begin = i;
        unsigned char c = (unsigned char)input.data[i++];
        uint32_t point = c;
        size_t extra = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (extra) point = c & ((1u << (6u - extra)) - 1u);
        while (extra--) point = (point << 6) | ((unsigned char)input.data[i++] & 0x3f);
        if (!name_whitespace(point)) { if (start == input.length) start = begin; end = i; }
    }
    /* Sau khi bỏ khoảng trắng, từ chối tên rỗng hoặc vượt giới hạn byte của cột lưu trữ. */
    /* Bước 3: Từ chối tên rỗng hoặc quá dài sau cắt biên; trả StringView mượn phần tên còn lại. */
    if (end <= start || end - start > NQ_DISPLAY_NAME_MAX_BYTES) return APP_INVALID_PAYLOAD;
    *out = (StringView){input.data + start, end - start}; return APP_OK;
}

/**
 * @brief Kiểm tra kết nối đã hoàn tất HELLO và chưa đăng nhập trước khi xử lý yêu cầu xác thực.
 *
 * Kiểm tra kết nối đã HELLO và chưa có phiên. Dùng được khi payload auth chưa hợp lệ.
 * @param[in,out] services DB/registry mượn; tự mở snapshot đọc nếu có binding.
 * @param[in] context Key kết nối hiện tại.
 * @param[in] request_time Thời điểm Unix giây do bên gọi truyền; NULL dùng đồng hồ hiện tại
 *   khi cần.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK nếu chưa có phiên, ALREADY_AUTHENTICATED nếu phiên còn hiệu lực,
 *   INVALID_SESSION nếu phiên đã mất hiệu lực, hoặc lỗi handshake/DB.
 */
AppErrorCode auth_require_unauthenticated(ServiceContext *services, const RequestContext *context,
    const int64_t *request_time, AppError *error)
{
    if (!services || !services->db || !services->sessions || !context || !context->connection.id || !context->connection.generation)
        return auth_error(error, APP_INVALID_STATE);
    if (!context->hello_complete) return auth_error(error, APP_HANDSHAKE_REQUIRED);
    if (request_time && !auth_time(*request_time)) return auth_error(error, APP_INVALID_PAYLOAD);
    bool found = false; SessionRecord record = {0};
    AppErrorCode code = session_binding_lookup(services->sessions, context->connection, &found, &record, error);
    if (code != APP_OK) return code;
    /* Không có liên kết là bình thường trước đăng nhập, nhưng là lỗi nếu ngữ cảnh đang báo có phiên. */
    if (!found) return auth_error(error, context->has_session ? APP_INVALID_SESSION : APP_OK);
    /* Bước 1: binding chỉ xác định key; phải kiểm tra hạn/thu hồi/tài khoản từ DB. */
    const int64_t now = request_time ? *request_time : clock_unix_seconds();
    if (!auth_time(now)) return auth_error(error, APP_INTERNAL_ERROR);
    code = database_begin_read(services->db);
    if (code != APP_OK) return auth_error(error, code);
    code = repo_check_bound_session_tx(services->db, services->sessions, context->connection, now, &record, error);
    if (code == APP_OK) code = database_commit(services->db);
    /* Không coi lỗi đọc phiên là trạng thái đã đăng xuất. Hoàn tác giao dịch và trả lỗi kiểm tra. */
    if (code != APP_OK) database_rollback(services->db);
    /* Bước 2: giữ map để net trả INVALID_SESSION rồi đóng/gỡ theo key; không tự đổi phiên. */
    return auth_error(error, code == APP_OK ? APP_ALREADY_AUTHENTICATED : code);
}

/**
 * @brief Đăng ký tài khoản mới từ thông tin người dùng cung cấp.
 *
 * Chuẩn hóa username/tên, băm ngoài transaction rồi tạo user; không tự login.
 *
 * @par Luồng Client → Server — register() → sendAccountRequest() → REGISTER → handle_register() → service_register() → repo_register_user_tx() → repo_find_user_by_id_tx()
 *
 * @param[in,out] services DB/registry mượn, service tự quản lý transaction ghi.
 * @param[in] context Kết nối đã HELLO, chưa gắn phiên.
 * @param[in] input Dữ liệu mượn; username ASCII lower, tên trim Unicode; password giữ nguyên.
 * @param[out] out Profile độc lập role user khi commit thành công.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, USERNAME_TAKEN, INVALID_PAYLOAD, lỗi trạng thái/DB/mật mã.
 */
AppErrorCode service_register(ServiceContext *services, const RequestContext *context,
    const RegisterInput *input, User *out, AppError *error)
{
    /* Bước 1: Yêu cầu kết nối chưa đăng nhập, chuẩn hóa username/tên và kiểm tra mật khẩu. */
    AppErrorCode code = auth_require_unauthenticated(services, context, NULL, error);
    if (code != APP_OK) return code;
    if (!input || !out) return auth_error(error, APP_INVALID_PAYLOAD);
    char username[NQ_USERNAME_MAX_BYTES + 1]; StringView name = {0}; OwnedString hash = {0};
    code = username_normalize(input->username, username);
    if (code == APP_OK) code = name_normalize(input->display_name, &name);
    /* Mật khẩu không đạt chính sách thì dừng trước khi băm và mở giao dịch ghi. */
    if (code == APP_OK && !password_registration_valid(input->password)) code = APP_INVALID_PAYLOAD;
    /* Bước 2: Băm ngoài transaction để không giữ khóa ghi trong lúc tính Argon2id. */
    if (code == APP_OK) code = password_hash(input->password, &hash, error);
    /* Bước 3: Mở giao dịch ghi, INSERT User rồi commit; lỗi thì rollback và dọn User đầu ra. */
    if (code == APP_OK) code = database_begin_immediate(services->db);
    if (code == APP_OK) {
        code = repo_register_user_tx(services->db, (StringView){username, input->username.length}, name,
            (StringView){hash.data, hash.length}, out, error);
        if (code == APP_OK) code = database_commit(services->db);
        /* INSERT hoặc COMMIT lỗi thì hủy toàn bộ thay đổi và bỏ hồ sơ chưa được xác nhận. */
        if (code != APP_OK) { database_rollback(services->db); user_free(out); }
    }
    /* Bước 4: Xóa hash tạm ở mọi kết quả và trả mã xử lý đăng ký. */
    password_hash_clear(&hash);
    return auth_error(error, code);
}

/**
 * @brief Kiểm tra thông tin đăng nhập và xác định mật khẩu có khớp tài khoản hay không.
 *
 * Xác minh bằng hash thật hoặc dummy cho username không có/marker demo bị vô hiệu hóa.
 *   Chỉ nhận đúng marker đã dùng trong demo.sql; hash khác bị hỏng vẫn là lỗi nội bộ.
 * @param[in] password Mật khẩu do người dùng nhập trong yêu cầu xác thực hoặc đăng ký.
 * @param[in] record Bản ghi dùng đối chiếu đăng nhập của tài khoản do bên gọi cung cấp.
 * @param[in] found Giá trị <code>found</code> do bên gọi truyền vào.
 * @param[out] matches Ô nhận <code>matches</code> do hàm tính từ dữ liệu đầu vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode verify_credentials(StringView password, const UserAuthRecord *record, bool found, bool *matches, AppError *error)
{
    /* Bước 1: Xác định tài khoản có tồn tại và có bị đánh dấu disabled-demo-account hay không. */
    const char disabled_marker[] = "disabled-demo-account";
    const bool disabled = found && record->password_hash.length == sizeof disabled_marker - 1
        && memcmp(record->password_hash.data, disabled_marker, sizeof disabled_marker - 1) == 0;
    const bool can_authenticate = found && !disabled;
    /* Bước 2: Với tài khoản không thể đăng nhập, tạo hash giả dùng lại để vẫn thực hiện bước xác minh mật khẩu. */
    static OwnedString dummy;
    /* Nếu không thể xác thực tài khoản, vẫn kiểm tra hash giả và buộc kết quả không khớp. */
    if (!can_authenticate && !dummy.data) {
        const char text[] = "dummy-password-not-an-account";
        AppErrorCode code = password_hash((StringView){text, sizeof text - 1}, &dummy, error);
        if (code != APP_OK) return code;
    }
    /* Bước 3: Chọn hash thật hoặc giả, gọi password_verify; ép matches=false cho tài khoản không thể đăng nhập. */
    const OwnedString *hash = can_authenticate ? &record->password_hash : &dummy;
    AppErrorCode code = password_verify(password, (StringView){hash->data, hash->length}, matches, error);
    if (!can_authenticate) *matches = false;
    return code;
}

/**
 * @brief Gắn phiên đã xác minh vào kết nối hiện tại và chuẩn bị thông báo nếu thay thế kết nối cũ.
 *
 * Sau commit, bind dùng slot đã reserve; không còn cấp phát có thể lỗi.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] record Bản ghi phiên đang được lưu trong SQLite do bên gọi cung cấp.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] event Sự kiện kèm phạm vi người nhận do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode finish_binding(ServiceContext *services, const RequestContext *context, const SessionRecord *record,
    EventBatch *events, DomainEvent *event, AppError *error)
{
    /* Bước 1: Gắn SessionRecord vào kết nối hiện tại và nhận thông tin binding bị thay thế. */
    SessionBindingChange change = {0};
    AppErrorCode code = session_bind_connection(services->sessions, record, context->connection, &change, error);
    /* Bước 2: Nếu có kết nối cũ, bàn giao SESSION_REPLACED vào EventBatch; nếu không cần sự kiện hoặc có lỗi thì free vùng event đã cấp. */
    if (code == APP_OK && change.had_previous) {
        *event = (DomainEvent){ .audience = AUDIENCE_CONNECTION, .connection = change.previous,
            .payload = {.type = EVENT_SESSION_ENDED, .data.session_ended.reason = SESSION_REPLACED} };
        *events = (EventBatch){event, 1};
    } else free(event);
    return code;
}

/**
 * @brief Đăng nhập bằng tên đăng nhập và mật khẩu, tạo phiên mới gắn với kết nối hiện tại.
 *
 * Xác thực mật khẩu, lưu phiên rồi bind; không trực tiếp gửi mạng.
 *
 * @par Luồng Client → Server — login() → sendAccountRequest() → LOGIN → handle_login() → service_login() → repo_find_user_by_username_tx() → verify_credentials() → repo_find_user_by_id_tx() → repo_create_session_tx()
 *
 * @param[in,out] services DB/registry do app sở hữu; không mở transaction trước lời gọi.
 * @param[in] context Kết nối đã HELLO, chưa gắn phiên.
 * @param[in] input Username/password mượn, không ghi log.
 * @param[in] now Unix timestamp giây lúc tạo phiên, hạn tuyệt đối 24 giờ.
 * @param[out] out User và token thuộc bên gọi; chỉ LOGIN trả token trên dây.
 * @param[in,out] events Batch rỗng; LOGIN mới không thay phiên độc lập khác.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_CREDENTIALS cho sai username/password hoặc marker demo, lỗi trạng
 *   thái/DB.
 */
AppErrorCode service_login(ServiceContext *services, const RequestContext *context, const LoginInput *input,
    int64_t now, LoginResult *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = auth_require_unauthenticated(services, context, &now, error);
    if (code != APP_OK) return code;
    if (!input || !out || !events || events->count || events->items || !auth_time(now)
        || now > NQ_MAX_SAFE_INTEGER - NQ_SESSION_TTL_SECONDS) return auth_error(error, APP_INVALID_PAYLOAD);
    char username[NQ_USERNAME_MAX_BYTES + 1];
    code = username_normalize(input->username, username);
    if (code != APP_OK) return auth_error(error, code);
    UserAuthRecord record = {0}; bool found = false, matches = false;
    code = database_begin_read(services->db);
    if (code != APP_OK) return auth_error(error, code);
    /* Bước 1: đọc hash rồi nhả snapshot trước khi xác minh mật khẩu. */
    code = repo_find_user_by_username_tx(services->db, (StringView){username, input->username.length}, &found, &record, error);
    if (code == APP_OK) code = database_commit(services->db);
    /* Dừng trước khi kiểm tra mật khẩu nếu giao dịch đọc lỗi. Nhãn done dọn bản ghi xác thực. */
    if (code != APP_OK) { database_rollback(services->db); goto done; }
    code = verify_credentials(input->password, &record, found, &matches, error);
    if (code != APP_OK) goto done;
    /* Dùng cùng mã lỗi cho sai mật khẩu, tài khoản bị vô hiệu hóa và tên không tồn tại. */
    if (!matches) { code = APP_INVALID_CREDENTIALS; goto done; }
    code = session_reserve(services->sessions, error);
    /* Không bắt đầu ghi phiên nếu không dành được chỗ trong bộ nhớ cho liên kết kết nối. */
    if (code != APP_OK) goto done;
    code = database_begin_immediate(services->db);
    if (code != APP_OK) goto done;
    /* Bước 2: đọc lại role/user ở transaction ghi, lưu phiên rồi mới chuyển map. */
    code = repo_find_user_by_id_tx(services->db, record.user.id, &found, &out->user, error);
    SessionRecord session = {0};
    /* Tài khoản có thể không còn hợp lệ sau giao dịch đọc. Không cấp phiên nếu bước đọc lại thất bại. */
    if (code == APP_OK && !found) code = APP_INVALID_CREDENTIALS;
    if (code == APP_OK) code = repo_create_session_tx(services->db, record.user.id, now, &session, &out->session, error);
    if (code == APP_OK) code = database_commit(services->db);
    /* Nếu tạo phiên hoặc commit thất bại, không gắn phiên vào socket và xóa kết quả tạm tại done. */
    if (code != APP_OK) { database_rollback(services->db); goto done; }
    SessionBindingChange change = {0};
    code = session_bind_connection(services->sessions, &session, context->connection, &change, error);
done:
    user_auth_record_free(&record);
    if (code != APP_OK) login_result_free(out);
    return auth_error(error, code);
}

/**
 * @brief Khôi phục phiên đăng nhập còn hiệu lực bằng token và gắn phiên vào kết nối hiện tại.
 *
 * Khôi phục token cũ, không tạo bài/phòng/phiên mới hoặc gia hạn token.
 *
 * @par Luồng Client → Server — resumeSession() → RESUME_SESSION → handle_resume_session() → service_resume_session() → repo_lookup_valid_session_tx() → repo_find_user_by_id_tx() → finish_binding()
 *
 * @param[in,out] services DB/registry mượn, tự mở transaction đọc.
 * @param[in] context Kết nối mới đã HELLO, chưa gắn phiên.
 * @param[in] token Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] now Thời điểm kiểm tra hạn.
 * @param[out] out User và expires_at, không có token gốc.
 * @param[in,out] events Batch rỗng; nhận SESSION_REPLACED theo key cũ sau khi mất quyền.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD, INVALID_SESSION hoặc lỗi trạng thái/DB.
 */
AppErrorCode service_resume_session(ServiceContext *services, const RequestContext *context, StringView token,
    int64_t now, ResumeResult *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = auth_require_unauthenticated(services, context, &now, error);
    if (code != APP_OK) return code;
    if (!out || !events || events->items || events->count || !auth_time(now)) return auth_error(error, APP_INVALID_PAYLOAD);
    code = session_reserve(services->sessions, error);
    if (code != APP_OK) return code;
    DomainEvent *event = calloc(1, sizeof *event);
    if (!event) return auth_error(error, APP_INTERNAL_ERROR);
    code = database_begin_read(services->db);
    /* Chưa mở được giao dịch nên chỉ giải phóng sự kiện đã cấp, không rollback giao dịch khác. */
    if (code != APP_OK) { free(event); return auth_error(error, code); }
    SessionRecord record = {0}; bool found = false;
    /* Bước 1: tra token và profile trong cùng snapshot, không tạo/gia hạn token. */
    code = repo_lookup_valid_session_tx(services->db, token, now, &record, error);
    if (code == APP_OK) code = repo_find_user_by_id_tx(services->db, record.user_id, &found, &out->user, error);
    /* Token còn hạn nhưng không còn người dùng tương ứng thì không thể khôi phục phiên. */
    if (code == APP_OK && !found) code = APP_INVALID_SESSION;
    if (code == APP_OK) code = database_commit(services->db);
    /* Hủy cả hồ sơ và sự kiện tạm để không báo thay đổi kết nối khi giao dịch thất bại. */
    if (code != APP_OK) { database_rollback(services->db); free(event); resume_result_free(out); return auth_error(error, code); }
    /* Bước 2: map cũ mất quyền trước khi trả SESSION_REPLACED cho net. */
    out->session.expires_at = record.expires_at;
    code = finish_binding(services, context, &record, events, event, error);
    if (code != APP_OK) resume_result_free(out);
    return auth_error(error, code);
}

/**
 * @brief Đăng xuất bằng cách thu hồi phiên hiện tại và gỡ liên kết phiên khỏi kết nối.
 *
 * Thu hồi phiên DB trước commit rồi mới gỡ map; không sửa bài/phòng.
 *
 * @par Luồng Client → Server — logout() → LOGOUT → handle_logout() → service_logout() → repo_check_bound_session_tx() → repo_revoke_session_tx() → session_detach_connection()
 *
 * @param[in,out] services DB/registry mượn.
 * @param[in] context Kết nối hiện tại, danh tính lấy từ registry.
 * @param[in] now Thời điểm logout.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi xác thực/DB; commit lỗi giữ binding và phiên cũ.
 */
AppErrorCode service_logout(ServiceContext *services, const RequestContext *context, int64_t now, AppError *error)
{
    /* Bước 1: Mở giao dịch ghi; xác minh danh tính và phiên thực sự gắn với kết nối. */
    if (!services || !context) return auth_error(error, APP_INVALID_STATE);
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return auth_error(error, code);
    User user = {0}; SessionRecord session = {0};
    code = require_authenticated_tx(services, context, now, &user, error);
    if (code == APP_OK) code = repo_check_bound_session_tx(services->db, services->sessions, context->connection, now, &session, error);
    /* Bước 2: Thu hồi phiên trong DB rồi commit; lỗi ở bất kỳ bước nào thì rollback. */
    if (code == APP_OK) code = repo_revoke_session_tx(services->db, session.id, now, error);
    if (code == APP_OK) code = database_commit(services->db);
    /* Chỉ gỡ liên kết trong RAM sau khi DB xác nhận thu hồi. Nếu commit lỗi, giữ liên kết cũ. */
    if (code != APP_OK) database_rollback(services->db);
    /* Bước 3: Chỉ detach registry sau commit thành công, dọn User tạm và trả mã lỗi. */
    else session_detach_connection(services->sessions, context->connection);
    user_free(&user);
    return auth_error(error, code);
}

/**
 * @brief Lấy thông tin hồ sơ và quyền hiện tại của tài khoản đang đăng nhập.
 *
 * Đọc profile/role hiện tại, không trả hash hoặc token.
 *
 * @par Luồng Client → Server — getProfile() → sendAccountRequest() → GET_PROFILE → handle_get_profile() → service_get_profile() → require_authenticated() → require_authenticated_tx() → repo_find_user_by_id_tx()
 *
 * @param[in,out] services DB/registry mượn, tự mở transaction đọc.
 * @param[in] context Snapshot kết nối hiện hành.
 * @param[in] now Thời điểm kiểm tra phiên.
 * @param[out] out User độc lập thuộc bên gọi.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi xác thực/DB.
 */
AppErrorCode service_get_profile(ServiceContext *services, const RequestContext *context, int64_t now, User *out, AppError *error)
{
    /* Bước 1: Chuyển services, context và thời gian kiểm tra cho require_authenticated. Trả nguyên kết quả xác minh phiên và User do helper điền vào out. */
    return require_authenticated(services, context, now, out, error);
}

/**
 * @brief Cập nhật tên hiển thị của tài khoản đang đăng nhập và chuẩn bị thông báo cập nhật danh sách phòng khi cần.
 *
 * Chỉ đổi tên chính mình; nếu đổi tên chủ phòng, tạo invalidation sau commit.
 *
 * @par Luồng Client → Server — updateProfile() → sendAccountRequest() → UPDATE_PROFILE → handle_update_profile() → service_update_profile() → repo_update_profile_tx() → repo_find_user_by_id_tx()
 *
 * @param[in,out] services DB/registry mượn, tự mở transaction ghi.
 * @param[in] context Danh tính server xác minh, bỏ qua user_id/role từ payload.
 * @param[in] display_name Tên UTF-8 sau trim phải dài 1–200 byte.
 * @param[in] now Thời điểm kiểm tra phiên.
 * @param[out] out User độc lập sau commit.
 * @param[in,out] events Batch rỗng, có thể nhận ROOM_LIST_UPDATED; bên gọi phát sau response.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD hoặc lỗi xác thực/DB; rollback không trả sự kiện.
 */
AppErrorCode service_update_profile(ServiceContext *services, const RequestContext *context, StringView display_name,
    int64_t now, User *out, EventBatch *events, AppError *error)
{
    if (!services || !context || !out || !events || events->count || events->items) return auth_error(error, APP_INVALID_STATE);
    StringView name = {0}; AppErrorCode code = name_normalize(display_name, &name);
    if (code != APP_OK) return auth_error(error, code);
    code = database_begin_immediate(services->db);
    if (code != APP_OK) return auth_error(error, code);
    User current = {0}; bool found = false; DomainEvent *event = NULL;
    code = require_authenticated_tx(services, context, now, &current, error);
    /* Nếu xác thực lỗi, đi thẳng tới nhánh hoàn tác, không cập nhật tên hay tạo sự kiện. */
    if (code != APP_OK) goto done;
    bool changed = current.display_name.length != name.length || memcmp(current.display_name.data, name.data, name.length);
    /* Bước 1: chỉ tạo invalidation khi tên đổi và user đang sở hữu phòng. */
    if (changed) {
        sqlite3_stmt *stmt = NULL;
        int rc = sqlite3_prepare_v2(services->db, "SELECT 1 FROM exams WHERE mode='room' AND owner_id=?1 LIMIT 1", -1, &stmt, NULL);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, current.id);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) { event = calloc(1, sizeof *event); if (!event) code = APP_INTERNAL_ERROR; }
        else if (rc != SQLITE_DONE) code = database_sqlite_error_code(rc);
        sqlite3_finalize(stmt);
    }
    if (code == APP_OK) code = repo_update_profile_tx(services->db, current.id, name, &found, out, error);
    /* Không tìm thấy người dùng sau cập nhật thì phiên không còn xác định được chủ tài khoản. */
    if (code == APP_OK && !found) code = APP_INVALID_SESSION;
done:
    if (code == APP_OK) code = database_commit(services->db);
    /* Hủy cả hồ sơ trả về lẫn thông báo phòng nếu đổi tên chưa được commit. */
    if (code != APP_OK) { database_rollback(services->db); user_free(out); free(event); }
    else if (event) {
        /* Bước 2: bàn giao sự kiện sau commit; net gửi response trước event. */
        *event = (DomainEvent){ .audience = AUDIENCE_ALL_AUTHENTICATED, .payload.type = EVENT_ROOM_LIST_UPDATED };
        *events = (EventBatch){event, 1};
    }
    user_free(&current);
    return auth_error(error, code);
}
