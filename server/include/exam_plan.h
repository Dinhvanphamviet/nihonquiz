/*
 * Tệp: exam_plan.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: Kiểu dữ liệu và API chọn câu hỏi, xây dựng, kiểm tra và lưu snapshot đề.
 * Dùng chung cho thi phòng và luyện tập; Việt gọi lại từ module practice.
 */

#ifndef NIHONQUIZ_EXAM_PLAN_H
#define NIHONQUIZ_EXAM_PLAN_H
#include "questions.h"

typedef struct {
    int64_t entry_id, section_position, type_position;
    QuestionType question_type;
    int64_t difficulty;
} QuestionCandidate;
typedef struct { QuestionCandidate *items; size_t count; } CandidateList;
typedef struct { int64_t entry_id, section_position, position; } SelectedQuestion;
typedef struct { SelectedQuestion *items; size_t count; } QuestionSelection;
typedef struct {
    SelectedQuestion placement;
    OwnedString snapshot_json;
} PlannedQuestion;
typedef struct {
    Section *sections; size_t section_count;
    PlannedQuestion *snapshots; size_t snapshot_count;
    int64_t question_count, difficulty_counts[5];
} ExamPlan;

/** @brief Đọc ứng viên hợp lệ theo cấu hình và phần thi trong cùng transaction với lần ghép. */
AppErrorCode repo_question_candidates_load_tx(ServiceContext *, const ExamConfig *, const SectionList *,
                                          CandidateList *out, AppError *);
/** @brief Khớp tổng mỗi độ khó, giữ nguyên câu và chọn ít nhất một câu cho mỗi phần. */
AppErrorCode select_questions_total(const CandidateList *, const int64_t quotas[5], size_t section_count,
                                  QuestionSelection *out, AppError *);
/** @brief Chọn theo dạng và đơn vị kho; dùng quota độ khó trước quota wildcard. */
AppErrorCode select_questions_by_type(const CandidateList *, const TypeQuota *, size_t quota_count,
                                    QuestionSelection *out, AppError *);
/** @brief Đọc kho hiện tại, ghép đề và tạo snapshot. Caller giữ transaction và sở hữu out khi thành công. */
AppErrorCode service_exam_plan_build_tx(ServiceContext *, const ExamConfig *, ExamPlan *out, AppError *);
/** @brief Kiểm tra mỗi câu vừa một frame GET_EXAM_SECTION của người thi. */
AppErrorCode exam_plan_validate_payload_sizes(const ExamPlan *, AppError *);
/** @brief Kiểm câu đã lưu theo cùng giới hạn kích thước khung phản hồi như câu mới ghép. */
AppErrorCode exam_plan_question_fits(StringView snapshot, int64_t position, const Section *);
/** @brief Thay snapshot của đề chưa bắt đầu trong transaction ghi của caller.
 *  Giữ nguyên snapshot cũ nếu lỗi. Caller có thể bắt đầu kỳ thi rồi commit trong cùng transaction. */
AppErrorCode repo_exam_plan_store_tx(ServiceContext *, int64_t exam_id, const ExamPlan *, AppError *);
/** @brief Ưu tiên phát bản đề riêng cùng số câu; nếu không có bộ phù hợp khác thì thành viên dùng đề gốc. */
AppErrorCode service_exam_room_versions_store_tx(ServiceContext *, int64_t exam_id, int64_t owner_id,
                                         const ExamConfig *, const ExamPlan *);
void candidate_list_free(CandidateList *value);
void question_selection_free(QuestionSelection *value);
void exam_plan_free(ExamPlan *value);
#endif
