/*
 * Tệp: rooms.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: Kiểu dữ liệu và API tạo, liệt kê, tham gia, rời, bắt đầu và đóng phòng thi.
 * Bao gồm thành viên, kết quả phòng; gọi bộ ghép đề và lõi exam dùng chung của Quân.
 */

#ifndef NIHONQUIZ_ROOMS_H
#define NIHONQUIZ_ROOMS_H
#include "events.h"
#include <sqlite3.h>

#define NQ_NEW_ROOM_CODE_LENGTH 6u
typedef struct { Pagination page; bool has_status; ExamStatus status; } RoomFilter;
typedef struct { int64_t exam_id; Pagination page; } RoomPageInput;
typedef struct { RoomSummary room; ExamConfig config; } RoomDetails;
typedef struct { RoomSummary *items; size_t count; Pagination page; bool has_more; } RoomPage;
typedef struct { Member *items; size_t count; Pagination page; bool has_more; } MemberPage;
typedef struct {
    int64_t exam_id, question_count; RoomResult *items; size_t count;
    Pagination page; bool has_more;
} RoomResultPage;
typedef struct { int64_t exam_id, closed_at; } RoomClosed;
void room_details_free(RoomDetails *value);
void room_page_free(RoomPage *value);
void member_page_free(MemberPage *value);
void room_result_page_free(RoomResultPage *value);

AppErrorCode room_insert_tx(sqlite3 *, int64_t owner_id, StringView code, const ExamConfig *, int64_t *out_id, AppError *);
AppErrorCode room_find_by_code_tx(sqlite3 *, StringView normalized_code, int64_t *out_id, AppError *);
AppErrorCode room_summary_load_tx(sqlite3 *, int64_t exam_id, RoomSummary *out, AppError *);
AppErrorCode room_list_tx(sqlite3 *, const RoomFilter *, RoomPage *out, AppError *);
AppErrorCode room_members_page_tx(sqlite3 *, const RoomPageInput *, MemberPage *out, AppError *);
AppErrorCode room_member_insert_tx(sqlite3 *, int64_t exam_id, int64_t user_id, AppError *);
AppErrorCode room_member_delete_tx(sqlite3 *, int64_t exam_id, int64_t user_id, AppError *);
AppErrorCode room_results_page_tx(sqlite3 *, const RoomPageInput *, RoomResultPage *out, AppError *);

AppErrorCode room_code_generate(char out[NQ_NEW_ROOM_CODE_LENGTH + 1], AppError *);

AppErrorCode room_create(ServiceContext *, const RequestContext *, const ExamConfig *, int64_t now,
                          RoomDetails *out, EventBatch *events, AppError *);
AppErrorCode room_list(ServiceContext *, const RequestContext *, const RoomFilter *, int64_t now,
                        RoomPage *out, EventBatch *events, AppError *);
AppErrorCode room_join(ServiceContext *, const RequestContext *, StringView code, int64_t now,
                        RoomSummary *out, EventBatch *events, AppError *);
AppErrorCode room_get(ServiceContext *, const RequestContext *, int64_t exam_id, int64_t now,
                       RoomDetails *out, EventBatch *events, AppError *);
AppErrorCode room_list_members(ServiceContext *, const RequestContext *, const RoomPageInput *, int64_t now,
                                MemberPage *out, EventBatch *events, AppError *);
AppErrorCode room_leave(ServiceContext *, const RequestContext *, int64_t exam_id, int64_t now,
                         EventBatch *events, AppError *);
AppErrorCode room_start(ServiceContext *, const RequestContext *, int64_t exam_id, int64_t now,
                         ExamState *out, EventBatch *events, AppError *);
AppErrorCode room_close(ServiceContext *, const RequestContext *, int64_t exam_id, int64_t now,
                         RoomClosed *out, EventBatch *events, AppError *);
AppErrorCode room_get_results(ServiceContext *, const RequestContext *, const RoomPageInput *, int64_t now,
                               RoomResultPage *out, EventBatch *events, AppError *);
#endif
