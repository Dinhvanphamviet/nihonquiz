/*
 * Tệp: question_bank.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: DTO và API admin quản lý nhóm/câu hỏi, lựa chọn, chủ đề và media ngân hàng.
 * Việt quản trị dữ liệu kho trên DB v6 và xem trước khi biên tập.
 */

#ifndef NIHONQUIZ_QUESTION_BANK_H
#define NIHONQUIZ_QUESTION_BANK_H
#include <sqlite3.h>
#include "assets.h"
#include "questions.h"
#include "protocol.h"

typedef struct { bool has_value; bool value; } NullableBool;
typedef struct {
    Pagination page;
    NullableBool is_active;
    NullableInt topic_id, question_difficulty, group_difficulty;
    bool has_group_difficulty;
    bool has_jlpt_level, has_question_type;
    JlptLevel jlpt_level;
    QuestionType question_type;
} BankFilter;

typedef struct {
    int64_t position;
    OptionPresentation presentation;
    StringView content_json;
} BankOptionInput;
typedef struct { int64_t position; StringView label, content_json; } BankStimulusInput;
typedef struct {
    int64_t position, topic_id;
    JlptLevel jlpt_level;
    QuestionType question_type;
    int64_t difficulty;
    StringView prompt_json, target_ref_id;
    int64_t correct_option_position;
    bool is_active;
    const BankOptionInput *options; size_t option_count;
} BankQuestionInput;
typedef struct {
    StringView instructions_json, transcript;
    NullableInt difficulty;
    bool is_active;
    const BankStimulusInput *stimuli; size_t stimulus_count;
    const BankQuestionInput *questions; size_t question_count;
} BankGroupInput;

typedef struct { bool eligible_now; NullableBool jlpt_options_valid; } BankReadiness;
typedef struct {
    int64_t id, question_count;
    NullableInt difficulty;
    bool is_active, is_referenced;
    BankReadiness readiness;
} BankGroupSummary;
typedef struct {
    BankGroupSummary *items; size_t count; Pagination page; bool has_more;
} BankGroupPage;
typedef struct {
    int64_t id, position, topic_id;
    JlptLevel jlpt_level;
    QuestionType question_type;
    int64_t difficulty;
    ContentDocument prompt;
    OwnedString target_ref_id;
    int64_t correct_option_position;
    bool is_active;
    QuestionOption *options; size_t option_count;
} BankQuestion;
typedef struct {
    int64_t id;
    ContentDocument instructions;
    OwnedString transcript;
    NullableInt difficulty;
    bool is_active, is_referenced;
    BankReadiness readiness;
    Stimulus *stimuli; size_t stimulus_count;
    BankQuestion *questions; size_t question_count;
    AssetMetadata *assets; size_t asset_count;
} BankGroupDetail;
typedef struct { int64_t group_id; NullableInt previous_group_id; bool created_version; } BankWriteResult;
typedef struct { OwnedString field, message; } BankIssue;
typedef struct { BankIssue *items; size_t count; } BankValidation;
typedef struct {
    QuestionType code; Category category; int64_t position, option_count;
    SelectionUnit selection_unit;
    JlptLevel levels[5]; size_t level_count;
} BankType;
typedef struct { BankType *items; size_t count; } BankTypeCatalog;
typedef struct { AssetMetadata *items; size_t count; Pagination page; bool has_more; } BankAssetPage;
typedef struct { StringView asset_id; int64_t offset, length; } BankAssetChunkInput;
typedef AssetChunkData BankAssetChunk;

typedef struct BankUploadRegistry BankUploadRegistry;
typedef struct { AssetKind kind; StringView media_type; int64_t byte_size; } BankUploadInput;
typedef struct { OwnedString upload_id; int64_t next_offset, byte_size, expires_at; } BankUploadState;
typedef struct { int64_t maximum_file_bytes, idle_timeout_seconds; size_t maximum_uploads; } BankUploadLimits;
extern const BankUploadLimits NQ_BANK_UPLOAD_DEFAULT_LIMITS;

void bank_question_free(BankQuestion *value);
void bank_group_detail_free(BankGroupDetail *value);
void bank_group_page_free(BankGroupPage *value);
void bank_validation_free(BankValidation *value);
void bank_type_catalog_free(BankTypeCatalog *value);
void bank_asset_page_free(BankAssetPage *value);
void bank_asset_chunk_free(BankAssetChunk *value);
void bank_upload_state_free(BankUploadState *value);

AppErrorCode bank_topics_page_tx(sqlite3 *, const Pagination *, TopicPage *out, AppError *);
AppErrorCode bank_topic_insert_tx(sqlite3 *, StringView name, Topic *out, AppError *);
AppErrorCode bank_topic_update_tx(sqlite3 *, int64_t topic_id, StringView name, Topic *out, AppError *);
AppErrorCode bank_type_catalog_tx(sqlite3 *, BankTypeCatalog *out, AppError *);
AppErrorCode bank_groups_page_tx(sqlite3 *, const BankFilter *, BankGroupPage *out, AppError *);
AppErrorCode bank_group_load_tx(sqlite3 *, int64_t group_id, BankGroupDetail *out, AppError *);
AppErrorCode bank_group_is_referenced_tx(sqlite3 *, int64_t group_id, bool *out, AppError *);
AppErrorCode bank_group_readiness_tx(sqlite3 *, int64_t group_id, BankReadiness *out, AppError *);
AppErrorCode bank_group_validate_input(const BankGroupInput *, BankValidation *out, AppError *);
AppErrorCode bank_group_validate_links_tx(sqlite3 *, const BankGroupInput *, BankValidation *out, AppError *);
AppErrorCode bank_group_insert_tx(sqlite3 *, const BankGroupInput *, int64_t *out_group_id, AppError *);
AppErrorCode bank_group_update_metadata_tx(sqlite3 *, int64_t group_id, const BankGroupInput *, AppError *);
AppErrorCode bank_group_replace_children_tx(sqlite3 *, int64_t group_id, const BankGroupInput *, AppError *);
AppErrorCode bank_group_set_active_tx(sqlite3 *, int64_t group_id, bool active, AppError *);
AppErrorCode bank_assets_page_tx(sqlite3 *, const Pagination *, BankAssetPage *out, AppError *);
AppErrorCode bank_asset_find_tx(sqlite3 *, StringView asset_id, AssetAccess *out, AppError *);
AppErrorCode bank_asset_insert_tx(sqlite3 *, const AssetAccess *version, AssetMetadata *out, AppError *);

AppErrorCode bank_list_topics(ServiceContext *, const RequestContext *, const Pagination *, int64_t now, TopicPage *out, AppError *);
AppErrorCode bank_create_topic(ServiceContext *, const RequestContext *, StringView name, int64_t now, Topic *out, AppError *);
AppErrorCode bank_update_topic(ServiceContext *, const RequestContext *, int64_t topic_id, StringView name, int64_t now, Topic *out, AppError *);
AppErrorCode bank_get_type_catalog(ServiceContext *, const RequestContext *, int64_t now, BankTypeCatalog *out, AppError *);
AppErrorCode bank_list_groups(ServiceContext *, const RequestContext *, const BankFilter *, int64_t now, BankGroupPage *out, AppError *);
AppErrorCode bank_get_group(ServiceContext *, const RequestContext *, int64_t group_id, int64_t now, BankGroupDetail *out, AppError *);
AppErrorCode bank_create_group(ServiceContext *, const RequestContext *, const BankGroupInput *, int64_t now, BankWriteResult *out, AppError *);
AppErrorCode bank_update_group(ServiceContext *, const RequestContext *, int64_t group_id, const BankGroupInput *, int64_t now, BankWriteResult *out, AppError *);
AppErrorCode bank_set_group_active(ServiceContext *, const RequestContext *, int64_t group_id, bool active, int64_t now, BankGroupSummary *out, AppError *);
AppErrorCode bank_list_assets(ServiceContext *, const RequestContext *, const Pagination *, int64_t now, BankAssetPage *out, AppError *);
AppErrorCode bank_get_asset_chunk(ServiceContext *, const RequestContext *, const BankAssetChunkInput *, int64_t now, BankAssetChunk *out, AppError *);

AppErrorCode bank_upload_registry_create(const BankUploadLimits *, BankUploadRegistry **out, AppError *);
void bank_upload_registry_destroy(BankUploadRegistry **value);
void bank_upload_expire(BankUploadRegistry *, int64_t now);
AppErrorCode bank_upload_begin(ServiceContext *, const RequestContext *, BankUploadRegistry *, const BankUploadInput *, int64_t now, BankUploadState *out, AppError *);
AppErrorCode bank_upload_write_chunk(ServiceContext *, const RequestContext *, BankUploadRegistry *, StringView upload_id, int64_t offset, const unsigned char *bytes, size_t length, int64_t now, BankUploadState *out, AppError *);
AppErrorCode bank_upload_finish(ServiceContext *, const RequestContext *, BankUploadRegistry *, StringView upload_id, int64_t now, AssetMetadata *out, AppError *);
AppErrorCode bank_upload_abort(ServiceContext *, const RequestContext *, BankUploadRegistry *, StringView upload_id, int64_t now, AppError *);

#define NQ_BANK_ACTIONS(X) \
    X(BANK_LIST_TOPICS, bank_list_topics) X(BANK_CREATE_TOPIC, bank_create_topic) \
    X(BANK_UPDATE_TOPIC, bank_update_topic) X(BANK_GET_TYPE_CATALOG, bank_get_type_catalog) \
    X(BANK_LIST_GROUPS, bank_list_groups) X(BANK_GET_GROUP, bank_get_group) \
    X(BANK_CREATE_GROUP, bank_create_group) X(BANK_UPDATE_GROUP, bank_update_group) \
    X(BANK_SET_GROUP_ACTIVE, bank_set_group_active) X(BANK_LIST_ASSETS, bank_list_assets) \
    X(BANK_GET_ASSET_CHUNK, bank_get_asset_chunk) X(BANK_UPLOAD_BEGIN, bank_upload_begin) \
    X(BANK_UPLOAD_CHUNK, bank_upload_chunk) X(BANK_UPLOAD_FINISH, bank_upload_finish) \
    X(BANK_UPLOAD_ABORT, bank_upload_abort)
#define NQ_BANK_HANDLER_DECL(action, name) AppErrorCode handle_##name(ServiceContext *, const RequestContext *, const ProtocolRequest *, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *);
NQ_BANK_ACTIONS(NQ_BANK_HANDLER_DECL)
#undef NQ_BANK_HANDLER_DECL
#endif
