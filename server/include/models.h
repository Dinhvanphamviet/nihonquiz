/*
 * Tệp: models.h
 * Người phụ trách: Đinh Văn Phạm Việt
 * Phối hợp/review: Nguyễn Minh Quân
 *
 * Tổng quan: Các kiểu dữ liệu và enum dùng chung của server.
 * Bao gồm tài khoản, phiên, cấu hình, trạng thái bài, phòng, kết quả và phân trang.
 */

#ifndef NIHONQUIZ_MODELS_H
#define NIHONQUIZ_MODELS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "errors.h"

#define NQ_MAX_SAFE_INTEGER INT64_C(9007199254740991)
#define NQ_TOKEN_HEX_LENGTH 64

typedef struct ServiceContext ServiceContext;
typedef struct RequestContext RequestContext;

typedef struct { const char *data; size_t length; } StringView;
typedef struct { char *data; size_t length; } OwnedString;
typedef struct { unsigned char *data; size_t length; } OwnedBytes;
typedef struct { bool has_value; int64_t value; } NullableInt;
typedef struct { uint64_t id; uint64_t generation; } ConnectionKey;

typedef enum { ROLE_USER, ROLE_ADMIN } UserRole;
typedef enum { MODE_ROOM, MODE_PRACTICE } ExamMode;
typedef enum { STATUS_WAITING, STATUS_RUNNING, STATUS_FINISHED } ExamStatus;
typedef enum { FORMAT_CUSTOM, FORMAT_JLPT } ExamFormat;
typedef enum { SELECT_TOTAL, SELECT_BY_TYPE } SelectionMode;
typedef enum { LEVEL_NONE, LEVEL_N1, LEVEL_N2, LEVEL_N3, LEVEL_N4, LEVEL_N5 } JlptLevel;
typedef enum { SUBMIT_NONE, SUBMIT_MANUAL, SUBMIT_TIMEOUT, SUBMIT_ROOM_CLOSED } SubmitReason;
typedef enum { CATEGORY_VOCABULARY, CATEGORY_GRAMMAR, CATEGORY_READING, CATEGORY_LISTENING } Category;
typedef enum { UNIT_QUESTION, UNIT_GROUP } SelectionUnit;
typedef enum { SECTION_CUSTOM, SECTION_KNOWLEDGE_READING, SECTION_VOCABULARY,
               SECTION_GRAMMAR_READING, SECTION_LISTENING } SectionCode;

#define NQ_QUESTION_TYPES(X) \
    X(KANJI_READING, kanji_reading) X(ORTHOGRAPHY, orthography) \
    X(WORD_FORMATION, word_formation) X(CONTEXTUAL_EXPRESSION, contextual_expression) \
    X(PARAPHRASE, paraphrase) X(USAGE, usage) X(GRAMMAR_FORM, grammar_form) \
    X(SENTENCE_COMPOSITION, sentence_composition) X(TEXT_GRAMMAR, text_grammar) \
    X(READING_SHORT, reading_short) X(READING_MEDIUM, reading_medium) X(READING_LONG, reading_long) \
    X(READING_INTEGRATED, reading_integrated) X(READING_THEMATIC, reading_thematic) \
    X(READING_INFORMATION, reading_information) X(LISTENING_TASK, listening_task) \
    X(LISTENING_POINTS, listening_points) X(LISTENING_OUTLINE, listening_outline) \
    X(LISTENING_UTTERANCE, listening_utterance) X(LISTENING_QUICK, listening_quick) \
    X(LISTENING_INTEGRATED, listening_integrated)
typedef enum {
    QUESTION_TYPE_NONE,
#define NQ_TYPE_ENUM(symbol, wire) QUESTION_##symbol,
    NQ_QUESTION_TYPES(NQ_TYPE_ENUM)
#undef NQ_TYPE_ENUM
} QuestionType;
const char *question_type_string(QuestionType type);

typedef struct { int64_t id; OwnedString username, display_name; UserRole role; } User;
typedef struct { int64_t expires_at; } SessionInfo;
typedef struct { char resume_token[NQ_TOKEN_HEX_LENGTH + 1]; int64_t expires_at; } SessionCredentials;
typedef struct { int64_t limit, offset; } Pagination;
typedef struct { bool has_limit, has_offset; int64_t limit, offset; } PaginationInput;
typedef struct { QuestionType question_type; NullableInt difficulty; int64_t quantity; } TypeQuota;
typedef struct {
    ExamFormat exam_format;
    SelectionMode selection_mode;
    NullableInt topic_id;
    JlptLevel jlpt_level;
    NullableInt duration_seconds;
    int64_t difficulty_quotas[5];
    TypeQuota *type_quotas; size_t type_quota_count;
} ExamConfig;
typedef struct {
    int64_t position; SectionCode section_code;
    int64_t duration_seconds, start_offset_seconds;
} Section;
typedef struct {
    int64_t exam_id, user_id; ExamMode mode;
    OwnedString room_code;
    int64_t started_at, submitted_at; SubmitReason submit_reason;
    int64_t correct_count, question_count;
} Result;
typedef struct { Result result; OwnedString display_name; } RoomResult;
typedef struct {
    int64_t exam_id; OwnedString room_code; int64_t owner_id; OwnedString owner_name;
    ExamStatus status; int64_t member_count; NullableInt question_count;
    int64_t duration_seconds; NullableInt deadline_at;
    ExamFormat exam_format; JlptLevel jlpt_level; SelectionMode selection_mode;
} RoomSummary;
typedef struct {
    int64_t user_id; OwnedString display_name; bool is_owner;
    int64_t joined_at; NullableInt submitted_at;
} Member;
typedef struct {
    int64_t joined_at; NullableInt submitted_at; SubmitReason submit_reason;
    int64_t answer_count, answers_revision;
} AttemptState;
typedef struct {
    int64_t exam_id; ExamMode mode; ExamStatus status; ExamConfig config;
    NullableInt question_count; int64_t created_at;
    NullableInt started_at, deadline_at, closed_at;
    Section *sections; size_t section_count;
    NullableInt current_section_position;
    AttemptState attempt; bool has_result; Result result;
} ExamState;
typedef struct { int64_t position, selected_option_position; } SavedAnswer;
typedef struct {
    int64_t exam_id, answers_revision, answer_count;
    SavedAnswer *items; size_t count; NullableInt next_after_position;
} AnswerPage;

void owned_string_free(OwnedString *value);
void owned_bytes_free(OwnedBytes *value);
void user_free(User *value);
void session_credentials_clear(SessionCredentials *value);
void exam_config_free(ExamConfig *value);
void result_free(Result *value);
void room_result_free(RoomResult *value);
void room_summary_free(RoomSummary *value);
void member_free(Member *value);
void exam_state_free(ExamState *value);
void answer_page_free(AnswerPage *value);

#endif
