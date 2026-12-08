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

/**
 * Tự mở transaction đọc, xác minh binding/DB rồi lấy User hiện tại.
 * @param services DB/registry mượn; không được có transaction lồng.
 * @param context Snapshot kết nối; không dùng user_id/role do payload khai báo.
 * @param now Unix timestamp giây.
 * @param out User thuộc caller khi thành công.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, HANDSHAKE_REQUIRED, AUTH_REQUIRED, INVALID_SESSION hoặc lỗi DB.
 */
AppErrorCode require_authenticated(ServiceContext *services, const RequestContext *context, int64_t now,
                                   User *out, AppError *error);

/**
 * Xác minh như require_authenticated nhưng dùng transaction caller.
 * @param services DB/registry mượn.
 * @param context Kết nối đã được server tạo.
 * @param now Thời gian giây dùng kiểm tra hạn phiên.
 * @param out User độc lập, role đọc từ DB.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi xác thực/DB; không tự commit/rollback.
 */
AppErrorCode require_authenticated_tx(ServiceContext *services, const RequestContext *context, int64_t now,
                                      User *out, AppError *error);
/**
 * Xác minh phiên và role admin hiện tại, không có bypass quyền phòng/bài.
 * @param services DB có transaction và registry hiện hành.
 * @param context Kết nối đã xác minh phía server.
 * @param now Thời gian giây.
 * @param out User thuộc caller; rỗng khi FORBIDDEN.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, FORBIDDEN hoặc lỗi xác thực/DB.
 */
AppErrorCode require_admin_tx(ServiceContext *services, const RequestContext *context, int64_t now,
                              User *out, AppError *error);
/**
 * Kiểm tra membership attempts của phòng; không tự xác thực user.
 * @param db DB trong transaction caller.
 * @param user_id ID đã được require_authenticated xác minh.
 * @param exam_id Phải là phòng mode room.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return ROOM_NOT_FOUND nếu thiếu/sai mode; FORBIDDEN nếu chưa là thành viên.
 */
AppErrorCode require_room_member_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error);
/**
 * Kiểm tra chủ phòng theo owner_id, không yêu cầu role admin.
 * @param db DB trong transaction caller.
 * @param user_id Danh tính đã được xác minh.
 * @param exam_id Phòng cần kiểm tra.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, ROOM_NOT_FOUND, FORBIDDEN hoặc lỗi DB.
 */
AppErrorCode require_room_owner_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error);
/**
 * Kiểm tra user có attempt của bài, áp dụng cả room/practice.
 * @param db DB trong transaction caller.
 * @param user_id Danh tính đã xác minh, không lấy từ payload.
 * @param exam_id ID bài cần kiểm tra.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, EXAM_NOT_FOUND, FORBIDDEN hoặc lỗi DB.
 */
AppErrorCode require_attempt_owner_tx(sqlite3 *db, int64_t user_id, int64_t exam_id, AppError *error);
#endif
