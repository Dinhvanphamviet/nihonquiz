/**
 * @file questions_internal.h
 * @author Nguyễn Minh Quân
 * @brief Danh mục cấu hình, chọn câu đơn và ghép snapshot đề theo quota.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Danh mục cấu hình, chọn câu đơn và ghép snapshot đề theo quota.
 */

#ifndef NIHONQUIZ_QUESTIONS_INTERNAL_H
#define NIHONQUIZ_QUESTIONS_INTERNAL_H

#include "database.h"
#include "exam_plan.h"
#include "protocol.h"
#include "service_context.h"

extern const char *const section_codes[];
extern const char *const category_names[];
const char *jlpt_level_name(JlptLevel level);
AppErrorCode questions_result(AppError *error, AppErrorCode code);
AppErrorCode questions_db_result(int rc);

#endif
