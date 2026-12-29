/* T09.2.2–T09.2.5 - Đinh Văn Phạm Việt: tiện ích riêng cho danh mục/đọc/ghi/trạng thái câu hỏi admin. */
#ifndef NIHONQUIZ_BANK_INTERNAL_H
#define NIHONQUIZ_BANK_INTERNAL_H
#include "question_bank.h"
#include "database.h"
#include "permissions.h"
#include "service_context.h"

/**
 * @brief Ghi mã kết quả vào AppError rồi trả nguyên mã đó để giá trị trả về và thông tin lỗi luôn thống nhất.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static inline AppErrorCode bank_error(AppError *error, AppErrorCode code)
{
    /* Bước 1: Ghi code vào AppError bằng bộ gán lỗi chung. Trả nguyên code để kết quả hàm khớp với chi tiết lỗi đã ghi. */
    app_error_set(error, code); return code;
}
/**
 * @brief Kiểm tra kết nối SQLite tồn tại và đang có giao dịch, giúp repository chỉ chạy trong giao dịch do
 *   bên gọi quản lý.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static inline bool bank_tx(sqlite3 *db) {
    /* Bước 1: Kiểm tra DB khác NULL trước khi truy vấn trạng thái giao dịch. Trả true khi SQLite đang tắt autocommit, false khi chưa có giao dịch. */
    return db && !sqlite3_get_autocommit(db);
}
/**
 * @brief Kiểm tra ID là số nguyên dương và không vượt NQ_MAX_SAFE_INTEGER để có thể truyền an toàn giữa
 *   server và client.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static inline bool bank_id(int64_t id) {
    /* Bước 1: Kiểm tra ID lớn hơn 0. Kết hợp trần NQ_MAX_SAFE_INTEGER để chỉ chấp nhận ID biểu diễn an toàn trên giao thức. */
    return id > 0 && id <= NQ_MAX_SAFE_INTEGER;
}
/**
 * @brief Kiểm tra tham số phân trang có limit trong 1..100 và offset trong 0..NQ_MAX_SAFE_INTEGER.
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
static inline bool bank_page_valid(const Pagination *page)
{
    /* Bước 1: Yêu cầu page tồn tại và limit trong khoảng 1..100. Kiểm tra offset không âm và không vượt miền số an toàn rồi trả kết quả kết hợp. */
    return page && page->limit >= 1 && page->limit <= 100 && page->offset >= 0 && page->offset <= NQ_MAX_SAFE_INTEGER;
}

extern const char *const bank_categories[4];
extern const char *const bank_levels[6];
AppErrorCode bank_name_normalize(StringView input, StringView *out);
bool bank_text_valid(StringView input);
AppErrorCode bank_topic_fits(const Topic *topic);
AppErrorCode bank_topics_payload_fits(const TopicPage *page);
AppErrorCode bank_filter_validate(const BankFilter *filter);
AppErrorCode repo_bank_get_question_summary_tx(sqlite3 *db, int64_t id, BankQuestionSummary *out, AppError *error);
AppErrorCode repo_bank_question_public_fits_tx(sqlite3 *db, int64_t id, AppError *error);
/* JSON tạm đã qua codec T03; caller sở hữu và giải phóng bằng json_decref. */
AppErrorCode bank_entry_input_prepare(const BankEntryInput *input, json_t **out);
json_t *bank_entry_detail_json(const BankEntryDetail *entry);
AppErrorCode bank_entry_readback_fits(const BankEntryDetail *entry);

/* Helper envelope và JSON dùng chung giữa hai nhóm handler. */
AppErrorCode bank_handler_prepare(const ProtocolRequest *request, ProtocolAction action, int64_t now,
                           ProtocolResponse *out, EventBatch *events, AppError *error);
AppErrorCode bank_handler_respond(const ProtocolRequest *request, int64_t now, json_t *payload,
                           ProtocolResponse *out, AppError *error);
json_t *bank_handler_page_json(json_t *items, Pagination page, bool has_more);
AppErrorCode bank_handler_read_page(const json_t *payload, Pagination *out);
json_t *bank_handler_asset_json(const AssetMetadata *asset);
json_t *bank_handler_assets_json(const AssetMetadata *assets, size_t count);
StringView bank_handler_wire_text(const json_t *value);
#endif
