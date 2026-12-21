/* T10 - Đinh Văn Phạm Việt: tiện ích riêng của truy vấn lựa chọn cá nhân theo revision. */
#ifndef NIHONQUIZ_ANSWER_READER_INTERNAL_H
#define NIHONQUIZ_ANSWER_READER_INTERNAL_H
#include "answer_reader.h"
#include "database.h"
#include "permissions.h"
#include "protocol.h"
#include "service_context.h"

static inline AppErrorCode answer_reader_error(AppError *error, AppErrorCode code)
{ app_error_set(error, code); return code; }

bool answer_reader_input_valid(const AnswerPageInput *input);
#endif
