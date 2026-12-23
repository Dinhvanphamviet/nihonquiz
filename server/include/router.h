/*
 * Tệp: router.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: API kiểm tra trạng thái giao thức và phân phối request đến handler tương ứng.
 * Khai báo handler của Quân; router không chứa SQL hoặc thao tác socket.
 */

#ifndef NIHONQUIZ_ROUTER_H
#define NIHONQUIZ_ROUTER_H
#include "protocol.h"

/** Kiểm tra action có cần phiên đang hoạt động hay không. */
bool router_requires_session(ProtocolAction action);

/* Kiểm theo thứ tự bắt tay giao thức, action và phiên trước khi báo lỗi nội dung yêu cầu. */
AppErrorCode router_rejection(const RequestContext *, const ProtocolRequest *);
AppErrorCode router_dispatch(ServiceContext *, const RequestContext *, const ProtocolRequest *,
                              int64_t now, ProtocolResponse *out, EventBatch *events, AppError *);

#define NQ_QUAN_HANDLERS(X) \
    X(list_topics) X(list_question_types) \
    X(hello) X(ping) X(create_room) X(list_rooms) X(join_room) X(get_room) \
    X(list_room_members) X(leave_room) X(start_room) X(close_room) X(get_room_results) \
    X(get_exam) X(get_exam_section) X(get_asset) X(update_answer) X(clear_answer) X(submit_exam)
#define NQ_QUAN_HANDLER_DECL(name) AppErrorCode handle_##name(ServiceContext *, const RequestContext *, \
    const ProtocolRequest *, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *);
NQ_QUAN_HANDLERS(NQ_QUAN_HANDLER_DECL)
#undef NQ_QUAN_HANDLER_DECL
#endif
