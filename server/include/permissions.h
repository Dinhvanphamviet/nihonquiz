/*
 * Tệp: permissions.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: API kiểm tra phiên, quyền admin, thành viên, chủ phòng và chủ bài làm.
 * Các dịch vụ gọi lại để kiểm tra quyền; không tin user_id hoặc role từ client.
 */

#ifndef NIHONQUIZ_PERMISSIONS_H
#define NIHONQUIZ_PERMISSIONS_H
#include <sqlite3.h>
#include "models.h"

AppErrorCode require_authenticated(ServiceContext *, const RequestContext *, int64_t now,
                                   User *out, AppError *);

AppErrorCode require_authenticated_tx(ServiceContext *, const RequestContext *, int64_t now,
                                      User *out, AppError *);
AppErrorCode require_admin_tx(ServiceContext *, const RequestContext *, int64_t now,
                              User *out, AppError *);
AppErrorCode require_room_member_tx(sqlite3 *, int64_t user_id, int64_t exam_id, AppError *);
AppErrorCode require_room_owner_tx(sqlite3 *, int64_t user_id, int64_t exam_id, AppError *);
AppErrorCode require_attempt_owner_tx(sqlite3 *, int64_t user_id, int64_t exam_id, AppError *);
#endif
