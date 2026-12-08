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
