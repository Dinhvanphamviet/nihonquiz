/*
 * Tệp: exam_plan.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: Kiểu dữ liệu và API chọn nhóm câu hỏi, xây dựng, kiểm tra và lưu snapshot đề.
 * Dùng chung cho thi phòng và luyện tập; Việt gọi lại từ module practice.
 */

#ifndef NIHONQUIZ_EXAM_PLAN_H
#define NIHONQUIZ_EXAM_PLAN_H
#include "questions.h"

typedef struct {
    int64_t group_id, section_position, type_position;
    QuestionType question_type; SelectionUnit selection_unit;
    NullableInt selection_difficulty;
    int64_t question_count, difficulty_counts[5];
} GroupCandidate;
typedef struct { GroupCandidate *items; size_t count; } CandidateList;
typedef struct { int64_t group_id, section_position, position; } SelectedGroup;
typedef struct { SelectedGroup *items; size_t count; } GroupSelection;
typedef struct {
    SelectedGroup placement;
    OwnedString snapshot_json;
} PlannedGroup;
typedef struct {
    Section *sections; size_t section_count;
    PlannedGroup *groups; size_t group_count;
    int64_t question_count, difficulty_counts[5];
} ExamPlan;

/** Đọc ứng viên hợp lệ theo cấu hình và phần thi trong cùng transaction với lần ghép. */
AppErrorCode question_candidates_load_tx(ServiceContext *, const ExamConfig *, const SectionList *,
                                          CandidateList *out, AppError *);
/** Khớp tổng mỗi độ khó, giữ nguyên nhóm và chọn ít nhất một nhóm cho mỗi phần. */
AppErrorCode select_groups_total(const CandidateList *, const int64_t quotas[5], size_t section_count,
                                  GroupSelection *out, AppError *);
/** Chọn theo dạng và đơn vị kho; dùng quota độ khó trước quota wildcard. */
AppErrorCode select_groups_by_type(const CandidateList *, const TypeQuota *, size_t quota_count,
                                    GroupSelection *out, AppError *);
/** Đọc kho hiện tại, ghép đề và tạo snapshot. Caller giữ transaction và sở hữu out khi thành công. */
AppErrorCode exam_plan_build_tx(ServiceContext *, const ExamConfig *, ExamPlan *out, AppError *);
/** Kiểm tra mỗi nhóm vừa một frame GET_EXAM_SECTION của người thi. */
AppErrorCode exam_plan_validate_payload_sizes(const ExamPlan *, AppError *);
/** Kiểm nhóm đã lưu theo cùng giới hạn kích thước khung phản hồi như nhóm mới ghép. */
AppErrorCode exam_plan_group_fits(StringView snapshot, int64_t group_position, const Section *);
/** Thay snapshot của đề chưa bắt đầu trong transaction ghi của caller.
 *  Giữ nguyên snapshot cũ nếu lỗi. Caller có thể bắt đầu kỳ thi rồi commit trong cùng transaction. */
AppErrorCode exam_plan_store_tx(ServiceContext *, int64_t exam_id, const ExamPlan *, AppError *);
/* Ưu tiên bốc bộ đề khác cho từng thành viên. Nếu không tìm được bộ phù hợp khác, dùng đề gốc. */
/** @brief Ưu tiên phát bản đề riêng cùng số câu; nếu không có bộ phù hợp khác thì thành viên dùng đề gốc. */
AppErrorCode exam_room_versions_store_tx(ServiceContext *, int64_t exam_id, int64_t owner_id,
                                         const ExamConfig *, const ExamPlan *);
void candidate_list_free(CandidateList *value);
void group_selection_free(GroupSelection *value);
void exam_plan_free(ExamPlan *value);
#endif
