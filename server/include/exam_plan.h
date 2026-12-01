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

AppErrorCode question_candidates_load_tx(ServiceContext *, const ExamConfig *, const SectionList *,
                                          CandidateList *out, AppError *);
AppErrorCode select_groups_total(const CandidateList *, const int64_t quotas[5], size_t section_count,
                                  GroupSelection *out, AppError *);
AppErrorCode select_groups_by_type(const CandidateList *, const TypeQuota *, size_t quota_count,
                                    GroupSelection *out, AppError *);
AppErrorCode exam_plan_build_tx(ServiceContext *, const ExamConfig *, ExamPlan *out, AppError *);
AppErrorCode exam_plan_validate_payload_sizes(const ExamPlan *, AppError *);
AppErrorCode exam_plan_store_tx(ServiceContext *, int64_t exam_id, const ExamPlan *, AppError *);
void candidate_list_free(CandidateList *value);
void group_selection_free(GroupSelection *value);
void exam_plan_free(ExamPlan *value);
#endif
