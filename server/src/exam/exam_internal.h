#ifndef NIHONQUIZ_EXAM_INTERNAL_H
#define NIHONQUIZ_EXAM_INTERNAL_H
#include "exam.h"
#include "assets.h"
#include "database.h"
#include "protocol.h"
#include "service_context.h"

extern const char *const exam_levels[6], *const exam_section_codes[5], *const exam_submit_reasons[4];
AppErrorCode exam_error(AppError *, AppErrorCode);
AppErrorCode exam_sql(int rc);
bool exam_has_tx(const ServiceContext *);
int exam_enum(const char *, const char *const *, size_t);
QuestionType exam_type(const char *);
bool exam_copy(OwnedString *, const char *, size_t);
NullableInt exam_nullable(sqlite3_stmt *, int);
AppErrorCode exam_answer_target_tx(ServiceContext *, int64_t exam_id, int64_t section,
                                   int64_t position, NullableInt option);
AppErrorCode exam_begin_owned(ServiceContext *, const RequestContext *, int64_t exam_id,
                               int64_t now, int64_t *user_id, EventBatch *events);
AppErrorCode exam_finish(ServiceContext *, AppErrorCode, EventBatch *pending,
                          EventBatch *out, AppError *);
AppErrorCode exam_finish_request(ServiceContext *, int64_t exam_id, int64_t now, AppErrorCode,
                                  EventBatch *pending, EventBatch *out, AppError *);
AppErrorCode exam_add_event(EventBatch *, DomainEvent);
bool exam_events_ready(const EventBatch *);
AppErrorCode exam_emit_result_tx(ServiceContext *, int64_t exam_id, int64_t user_id, EventBatch *);
AppErrorCode exam_emit_practice_closed(const ExamRecord *, int64_t, EventBatch *);
AppErrorCode asset_find_for_section_tx(ServiceContext *, int64_t exam_id, int64_t section,
                                      StringView asset_id, AssetAccess *);
AppErrorCode exam_respond(const ProtocolRequest *, json_t *payload, int64_t now,
                          ProtocolResponse *, AppError *);
#endif
