/**
 * @file room_internal.h
 * @author Nguyễn Minh Quân
 * @brief Tạo, đọc, tham gia và điều phối vòng đời phòng thi, thành viên và kết quả.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Tạo, đọc, tham gia và điều phối vòng đời phòng thi, thành viên và kết quả.
 */

#ifndef NIHONQUIZ_ROOM_INTERNAL_H
#define NIHONQUIZ_ROOM_INTERNAL_H

#include "rooms.h"
#include "../exam/exam_internal.h"

/* Thứ tự các tên trạng thái phải khớp ExamStatus vì handler dùng cùng bảng để đổi tên trên giao
 * thức sang enum.
 */
extern const char *const room_status_names[3];
/* Hai phép kiểm dựng phản hồi ở kích thước tối đa trước commit. Nếu gói không vừa, nghiệp vụ có
 * thể rollback thay vì công bố thay đổi.
 */
AppErrorCode room_created_response_fits(const RoomDetails *);
AppErrorCode room_started_response_fits(const ExamState *);

#endif
