/** @file practice_service.c
 * @brief Điều phối giao dịch tạo và bắt đầu lượt luyện tập.
 */
#include "practice_internal.h"
#include "exam_plan.h"
#include "permissions.h"
#include "../exam/exam_internal.h"

/** @brief Tạo và bắt đầu luyện tập trong một giao dịch bằng các helper hiện có. */
AppErrorCode practice_start(ServiceContext *services, const RequestContext *context, const ExamConfig *input,
                            int64_t now, ExamState *out, EventBatch *events, AppError *error)
{
    if (!services || !services->db || !context || !input || !out || !exam_events_ready(events) ||
        now < 0 || now > NQ_MAX_SAFE_INTEGER)
        return exam_error(error, APP_INVALID_PAYLOAD);
    /* BEGIN thất bại không được rollback giao dịch đang thuộc bên gọi. */
    AppErrorCode code = database_begin_immediate(services->db);
    if (code != APP_OK) return exam_error(error, code);
    User user = {0};
    ExamConfig config = {0};
    ExamPlan plan = {0};
    ExamState result = {0};
    EventBatch pending = {0};
    int64_t id = 0;
    code = require_authenticated_tx(services, context, now, &user, NULL);
    if (code == APP_OK) code = exam_config_validate_tx(services, input, &config, NULL);
    if (code == APP_OK) code = exam_plan_build_tx(services, &config, &plan, NULL);
    if (code == APP_OK) code = practice_exam_insert_at_tx(services->db, user.id, &config, now, &id, NULL);
    if (code == APP_OK) code = exam_plan_store_tx(services, id, &plan, NULL);
    if (code == APP_OK) code = exam_start_tx(services, id, now, &pending, NULL);
    if (code == APP_OK) code = exam_get_state_tx(services, user.id, id, now, &result, NULL);
    if (code == APP_OK) code = exam_started_response_fits(&result, "START_PRACTICE");
    user_free(&user);
    exam_config_free(&config);
    exam_plan_free(&plan);
    code = exam_finish(services, code, &pending, events, error);
    if (code == APP_OK) *out = result;
    else exam_state_free(&result);
    return code;
}
