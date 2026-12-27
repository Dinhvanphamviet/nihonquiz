/*
 * Tệp: questions.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: API đọc danh mục phục vụ cấu hình, kiểm tra kho và chuẩn bị đề dùng chung.
 * Chuẩn hóa cấu hình và dựng phần thi cho thi phòng/luyện tập; không quản trị ngân hàng.
 */

#ifndef NIHONQUIZ_QUESTIONS_H
#define NIHONQUIZ_QUESTIONS_H
#include "models.h"

typedef struct { int64_t id; OwnedString name; } Topic;
typedef struct { Topic *items; size_t count; Pagination page; bool has_more; } TopicPage;
typedef struct {
    QuestionType question_type; Category category; SelectionUnit selection_unit;
    int64_t available_count, level_counts[5], unrated_count;
} AvailableQuestionType;
typedef struct {
    AvailableQuestionType *items; size_t count; Pagination page; bool has_more;
} QuestionTypePage;
typedef struct { JlptLevel jlpt_level; NullableInt topic_id; Pagination page; } CatalogFilter;
typedef struct { Section *items; size_t count; } SectionList;

/** Đọc trang chủ đề cho kết nối có phiên hợp lệ. Caller giải phóng out bằng topic_page_free. */
AppErrorCode service_topic_list(ServiceContext *, const RequestContext *, const Pagination *, TopicPage *out, AppError *);
/** Đếm kho sẵn sàng theo cấp, chủ đề và đơn vị chọn của từng dạng. */
AppErrorCode service_question_type_list_available(ServiceContext *, const RequestContext *, const CatalogFilter *,
                                          QuestionTypePage *out, AppError *);

/** Chuẩn hóa cấu hình và kiểm tra catalog trong transaction của caller.
 *  out sở hữu bản sao quota; dùng exam_config_free. Số lượng trong kho được kiểm tra khi ghép đề. */
AppErrorCode service_exam_config_validate_tx(ServiceContext *, const ExamConfig *, ExamConfig *out, AppError *);
/** Dựng thứ tự phần thi từ cấu hình custom hoặc catalog JLPT trong transaction của caller. */
AppErrorCode service_exam_sections_build_tx(ServiceContext *, const ExamConfig *, SectionList *out, AppError *);
void topic_page_free(TopicPage *value);
void topic_free(Topic *value);
void question_type_page_free(QuestionTypePage *value);
void section_list_free(SectionList *value);
#endif
