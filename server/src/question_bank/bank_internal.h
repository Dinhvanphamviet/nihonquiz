/* T09.2.2–T09.2.5 - Đinh Văn Phạm Việt: tiện ích riêng cho danh mục/đọc/ghi/trạng thái nhóm admin. */
#ifndef NIHONQUIZ_BANK_INTERNAL_H
#define NIHONQUIZ_BANK_INTERNAL_H
#include "question_bank.h"
#include "database.h"
#include "permissions.h"
#include "service_context.h"

static inline AppErrorCode bank_error(AppError *error, AppErrorCode code)
{ app_error_set(error, code); return code; }
static inline bool bank_tx(sqlite3 *db) { return db && !sqlite3_get_autocommit(db); }
static inline bool bank_id(int64_t id) { return id > 0 && id <= NQ_MAX_SAFE_INTEGER; }
static inline bool bank_page_valid(const Pagination *page)
{ return page && page->limit >= 1 && page->limit <= 100 && page->offset >= 0 && page->offset <= NQ_MAX_SAFE_INTEGER; }

extern const char *const bank_categories[4];
extern const char *const bank_units[2];
extern const char *const bank_levels[6];
AppErrorCode bank_name_normalize(StringView input, StringView *out);
bool bank_text_valid(StringView input);
AppErrorCode bank_topic_fits(const Topic *topic);
AppErrorCode bank_topics_payload_fits(const TopicPage *page);
AppErrorCode bank_filter_validate(const BankFilter *filter);
AppErrorCode bank_group_summary_tx(sqlite3 *db, int64_t id, BankGroupSummary *out, AppError *error);
AppErrorCode bank_group_public_fits_tx(sqlite3 *db, int64_t id, AppError *error);
/* JSON tạm đã qua codec T03; caller sở hữu và giải phóng bằng json_decref. */
AppErrorCode bank_group_input_prepare(const BankGroupInput *input, json_t **out);
json_t *bank_group_detail_json(const BankGroupDetail *group);
AppErrorCode bank_group_readback_fits(const BankGroupDetail *group);
#endif
