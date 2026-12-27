/*
 * Tệp: content.h
 * Người phụ trách: Đinh Văn Phạm Việt
 * Phối hợp/review: Nguyễn Minh Quân
 *
 * Tổng quan: Các kiểu dữ liệu nội dung công khai: câu hỏi, lựa chọn, tư liệu và metadata media.
 * DTO dùng chung cho protocol và module exam/assets của Quân; chỉ chứa đáp án đúng sau khi service cho phép xem lại.
 */

#ifndef NIHONQUIZ_CONTENT_H
#define NIHONQUIZ_CONTENT_H
#include "models.h"

typedef struct { OwnedString json; } ContentDocument;
typedef enum { OPTION_CONTENT, OPTION_NUMBER_ONLY } OptionPresentation;
typedef struct {
    int64_t position; OptionPresentation presentation;
    ContentDocument content;
} QuestionOption;
typedef struct {
    int64_t position;
    JlptLevel jlpt_level; QuestionType question_type;
    ContentDocument prompt; OwnedString target_ref_id;
    QuestionOption *options; size_t option_count;
    int64_t correct_option_position; OwnedString explanation;
} ExamQuestion;
typedef struct { int64_t position; OwnedString label; ContentDocument content; } Stimulus;
typedef enum { ASSET_IMAGE, ASSET_AUDIO } AssetKind;
typedef struct {
    OwnedString id; AssetKind kind; OwnedString media_type;
    char sha256[65]; int64_t byte_size;
} AssetMetadata;
/** @brief Một câu của lượt thi, sở hữu toàn bộ ngữ liệu và media đính kèm. */
typedef struct {
    ExamQuestion question; ContentDocument instructions;
    Stimulus *stimuli; size_t stimulus_count;
    AssetMetadata *assets; size_t asset_count;
} ExamItem;
/** @brief Trang câu của một phần; cursor dùng vị trí toàn đề. */
typedef struct {
    int64_t exam_id; Section section;
    ExamItem *items; size_t count; NullableInt next_after_position;
} QuestionPage;
typedef struct {
    int64_t exam_id, section_position, after_position, limit;
    bool review;
} QuestionPageInput;
void content_document_free(ContentDocument *value);
void asset_metadata_free(AssetMetadata *value);
void exam_question_free(ExamQuestion *value);
void exam_item_free(ExamItem *value);
void question_page_free(QuestionPage *value);
#endif
