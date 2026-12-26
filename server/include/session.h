/*
 * Tệp: session.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: Kiểu dữ liệu và API tạo, tra cứu, thu hồi, gắn và khôi phục phiên bằng token.
 * Quản lý liên kết theo ID và generation; tầng net của Quân chịu trách nhiệm đóng socket.
 */

#ifndef NIHONQUIZ_SESSION_H
#define NIHONQUIZ_SESSION_H
#include <sqlite3.h>
#include "events.h"
#define NQ_SESSION_TTL_SECONDS INT64_C(86400)
#define NQ_SESSION_RANDOM_BYTES 32u
#define NQ_SESSION_HASH_BYTES 32u

typedef struct SessionRegistry SessionRegistry;
typedef struct { int64_t id, user_id, created_at, expires_at; } SessionRecord;
typedef struct { bool had_previous; ConnectionKey previous; } SessionBindingChange;

/**
 * Tạo map phiên cho vòng I/O một luồng; registry không sở hữu socket/token gốc.
 * @param out Registry rỗng thuộc caller, thường là app của Quân.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc INTERNAL_ERROR khi cấp phát lỗi.
 */
AppErrorCode session_registry_create(SessionRegistry **out, AppError *error);
/** Hủy registry và đặt NULL. @param registry Con trỏ sở hữu hoặc NULL; gọi lặp an toàn. */
void session_registry_destroy(SessionRegistry **registry);

/**
 * Tạo token CSPRNG 32 byte, lưu SHA-256 của 64 byte ASCII vào BLOB DB v6.
 * @param db DB trong transaction ghi của caller.
 * @param user_id Tài khoản đã xác thực.
 * @param now Thời điểm LOGIN; hạn tuyệt đối now+86400, có kiểm tra tràn.
 * @param out_record Record nội bộ, chưa gắn kết nối.
 * @param out_credentials Token gốc chỉ dùng cho response LOGIN; caller phải clear.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi dữ liệu/DB/cấp phát; không commit hoặc bind.
 */
AppErrorCode repo_create_session_tx(sqlite3 *db, int64_t user_id, int64_t now,
                               SessionRecord *out_record, SessionCredentials *out_credentials, AppError *error);

/**
 * Tra token hợp lệ trong snapshot caller, không gia hạn hoặc đổi token.
 * @param db DB trong transaction caller.
 * @param token Đúng 64 ký tự hex thường; token sai định dạng là INVALID_PAYLOAD.
 * @param now Token hợp lệ khi now < expires_at và chưa thu hồi.
 * @param out Record không chứa token/hash.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; token không có/hết hạn/thu hồi cùng trả INVALID_SESSION; lỗi DB riêng.
 */
AppErrorCode repo_lookup_valid_session_tx(sqlite3 *db, StringView token, int64_t now,
                                     SessionRecord *out, AppError *error);

/**
 * Thu hồi một phiên trong DB; chưa gỡ registry trước khi caller commit.
 * @param db DB có transaction ghi.
 * @param session_id Phiên cần thu hồi, không tác động phiên độc lập khác.
 * @param now Thời điểm thu hồi, không trước created_at.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_SESSION hoặc lỗi DB.
 */
AppErrorCode repo_revoke_session_tx(sqlite3 *db, int64_t session_id, int64_t now, AppError *error);

/**
 * Chuyển binding nguyên tử trên vòng I/O một luồng; không giữ con trỏ socket.
 * @param registry Map do app sở hữu.
 * @param session Record đã được service xác minh và commit.
 * @param connection Key đầy đủ ID/generation của kết nối mới.
 * @param out Key cũ cần SESSION_REPLACED/đóng nếu had_previous=true.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; ALREADY_AUTHENTICATED nếu key đã gắn phiên khác; lỗi cấp phát không đổi map.
 */
AppErrorCode session_bind_connection(SessionRegistry *registry, const SessionRecord *session, ConnectionKey connection,
                                     SessionBindingChange *out, AppError *error);
/** Gỡ đúng ID/generation, không thu hồi DB. @param registry Map mượn. @param connection Key EOF/đóng. */
void session_detach_connection(SessionRegistry *registry, ConnectionKey connection);

/**
 * Sao chép binding để net cập nhật context; không thay kiểm tra DB/hạn phiên.
 * @param registry Map mượn.
 * @param connection Key cần tra.
 * @param found false khi không còn gắn phiên.
 * @param out Bản sao record, không giữ con trỏ vào map.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc INVALID_STATE khi thiếu map/key/đầu ra.
 */
AppErrorCode session_binding_lookup(const SessionRegistry *registry, ConnectionKey connection,
                                     bool *found, SessionRecord *out, AppError *error);

/**
 * Xác minh binding hiện hành với DB trong transaction caller.
 * @param db DB đang có transaction.
 * @param registry Map mượn, luôn kiểm tra cả ID và generation.
 * @param connection Key kết nối hiện tại.
 * @param now Thời gian giây.
 * @param out Record đã xác minh; không chứa role/token.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_SESSION hoặc lỗi DB/trạng thái.
 */
AppErrorCode repo_check_bound_session_tx(sqlite3 *db, const SessionRegistry *registry, ConnectionKey connection,
                                    int64_t now, SessionRecord *out, AppError *error);

/**
 * Tự mở snapshot đọc, gom hết hạn/thu hồi rồi gỡ binding sau thành công.
 * @param services DB/registry do app sở hữu, không được có transaction lồng.
 * @param now Net gọi ít nhất mỗi giây bằng thời gian UTC hiện tại.
 * @param out Batch rỗng đầu vào, trả SESSION_ENDED theo key để net gửi/đóng.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; lỗi DB/cấp phát giữ map nguyên vẹn và không trả batch một phần.
 */
AppErrorCode session_sweep_expired(ServiceContext *services, int64_t now, EventBatch *out, AppError *error);
/** Xóa token gốc tại caller. @param value Credentials sở hữu hoặc NULL; gọi lặp an toàn. */
void session_credentials_clear(SessionCredentials *value);
#endif
