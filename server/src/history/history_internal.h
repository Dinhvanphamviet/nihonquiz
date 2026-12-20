/* T15.1 - Đinh Văn Phạm Việt: tiện ích nội bộ của module đọc lịch sử cá nhân. */
#ifndef NIHONQUIZ_HISTORY_INTERNAL_H
#define NIHONQUIZ_HISTORY_INTERNAL_H
#include "history.h"
#include "database.h"
#include "permissions.h"
#include "protocol.h"
#include "service_context.h"

/** Đặt lỗi tĩnh an toàn, không chuyển lỗi SQLite hoặc đường dẫn ra giao thức. */
static inline AppErrorCode history_error(AppError *error, AppErrorCode code)
{ app_error_set(error, code); return code; }

extern const char *const history_modes[];
extern const char *const history_statuses[];
extern const char *const history_reasons[];
bool my_exams_filter_valid(const MyExamsFilter *filter);
bool history_filter_valid(const HistoryFilter *filter);
#endif
