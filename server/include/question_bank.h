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

/* Sở hữu các mảng input; chuỗi/document mượn BankGroupDetail nguồn đến khi lưu xong. */
typedef struct {
    BankGroupInput input;
    BankStimulusInput *stimuli;
    BankQuestionInput *questions;
    BankOptionInput *options;
} BankGroupEdit;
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

/**
 * Chuyển DTO đã đọc sang input biên tập, chuẩn hóa riêng vị trí ngữ liệu theo thứ tự cũ.
 * @param group Nhóm nguồn giữ nguyên; phải còn sống đến khi dùng xong input biên tập.
 * @param out Ban đầu rỗng; sở hữu các mảng stimuli/questions/options, dùng bank_group_edit_free.
 * Chuỗi/document chỉ mượn nguồn. Giữ nguyên position câu/options và mọi ID node/target.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD khi DTO sai hoặc INTERNAL_ERROR khi cấp phát lỗi.
 */
AppErrorCode bank_group_prepare_edit(const BankGroupDetail *group, BankGroupEdit *out, AppError *error);
/** Giải phóng mảng input biên tập, không giải phóng chuỗi/document nguồn. @param edit Có thể NULL/rỗng. */
void bank_group_edit_free(BankGroupEdit *edit);

/**
 * Đọc trang chủ đề admin theo id giảm dần, lấy thêm một dòng để xác định has_more.
 * @param db DB trong transaction caller; không tự commit/rollback.
 * @param page Limit 1..100 và offset không âm đã chuẩn hóa.
 * @param out DTO thuộc caller; giải phóng bằng topic_page_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD, INVALID_STATE hoặc lỗi DB/bộ nhớ.
 */
AppErrorCode bank_topics_page_tx(sqlite3 *db, const Pagination *page, TopicPage *out, AppError *error);
/**
 * Trim tên UTF-8, thêm chủ đề và đọc lại id/name bằng statement có bind.
 * @param db DB trong transaction ghi caller.
 * @param name Chuỗi mượn; không đổi hoa/thường hoặc khoảng trắng giữa tên.
 * @param out Topic độc lập; caller dùng topic_free, vẫn cần commit transaction.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; INVALID_PAYLOAD khi tên rỗng/sai/trùng; hoặc lỗi DB/trạng thái.
 */
AppErrorCode bank_topic_insert_tx(sqlite3 *db, StringView name, Topic *out, AppError *error);
/**
 * Đổi tên chủ đề, giữ nguyên ID và các tham chiếu trong câu hỏi/đề.
 * @param db DB trong transaction ghi caller.
 * @param topic_id ID an toàn của chủ đề tồn tại.
 * @param name Tên UTF-8 mượn, được trim như khi thêm.
 * @param out Topic thuộc caller; giải phóng bằng topic_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD khi ID thiếu/tên sai hoặc trùng, hoặc lỗi DB.
 */
AppErrorCode bank_topic_update_tx(sqlite3 *db, int64_t topic_id, StringView name, Topic *out, AppError *error);
/**
 * Đọc quy tắc dạng/cấp từ catalog JLPT, không lọc theo kho câu hỏi sẵn sàng.
 * @param db DB trong transaction đọc caller.
 * @param out Catalog theo position; levels theo N1..N5; caller dùng bank_type_catalog_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi trạng thái/DB/dữ liệu catalog không hợp lệ.
 */
AppErrorCode bank_type_catalog_tx(sqlite3 *db, BankTypeCatalog *out, AppError *error);
/**
 * Đọc trang nhóm admin theo ID giảm dần, kể cả nhóm tắt hoặc chưa sẵn sàng.
 * @param db Transaction đọc của caller. @param filter Filter đã có pagination 1..100.
 * @param out Trang thuộc caller; dùng bank_group_page_free. @param error Lỗi tĩnh.
 * @return APP_OK; INVALID_PAYLOAD nếu topic_id không tồn tại; hoặc lỗi nhập/trạng thái/DB.
 *         Filter cấp câu khớp cùng một câu; topic hợp lệ không có nhóm vẫn trả trang rỗng.
 */
AppErrorCode bank_groups_page_tx(sqlite3 *db, const BankFilter *filter, BankGroupPage *out, AppError *error);
/**
 * Đọc toàn bộ nhóm và con trong snapshot caller; không lấy payload đã lọc của bộ ghép.
 * @param db Transaction caller. @param group_id ID nhóm dương trong miền JS an toàn.
 * @param out Nhóm sở hữu document/mảng/metadata, dùng bank_group_detail_free. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND, PAYLOAD_TOO_LARGE hoặc lỗi nhập/DB/dữ liệu lưu.
 */
AppErrorCode bank_group_load_tx(sqlite3 *db, int64_t group_id, BankGroupDetail *out, AppError *error);
/**
 * Kiểm tra mọi exam_groups, bao gồm đề đang chờ; không thay snapshot hoặc nội dung.
 * @param db Transaction caller. @param group_id ID nhóm cần tồn tại.
 * @param out Cờ tham chiếu. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND hoặc lỗi nhập/trạng thái/DB.
 */
AppErrorCode bank_group_is_referenced_tx(sqlite3 *db, int64_t group_id, bool *out, AppError *error);
/**
 * Đọc readiness từ view; không có dòng trả false/null, không tự kiểm tra quy tắc ghép.
 * @param db Transaction caller. @param group_id ID nhóm cần tồn tại.
 * @param out eligible_now và jlpt_options_valid nullable. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND hoặc lỗi nhập/trạng thái/DB.
 */
AppErrorCode bank_group_readiness_tx(sqlite3 *db, int64_t group_id, BankReadiness *out, AppError *error);
/**
 * Kiểm tra thuần aggregate: wire T03, vị trí, lựa chọn, ID node và target; không đọc DB.
 * @param input Dữ liệu mượn, document là JSON UTF-8; không giữ con trỏ sau lời gọi.
 * @param out Issues sở hữu field/message, ban đầu rỗng; free cả khi trả lỗi bằng bank_validation_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD, PAYLOAD_TOO_LARGE hoặc INTERNAL_ERROR.
 */
AppErrorCode bank_group_validate_input(const BankGroupInput *input, BankValidation *out, AppError *error);
/**
 * Kiểm tra thuần và chủ đề/cấp/dạng/media trong cùng snapshot caller.
 * @param db DB đang có transaction; không tự BEGIN/COMMIT/ROLLBACK.
 * @param input Aggregate mượn. @param out Issues sở hữu, dùng bank_validation_free kể cả khi lỗi.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, ASSET_NOT_FOUND, INVALID_PAYLOAD hoặc lỗi frame/trạng thái/DB.
 */
AppErrorCode bank_group_validate_links_tx(sqlite3 *db, const BankGroupInput *input, BankValidation *out, AppError *error);
/**
 * Chèn nhóm, stimuli, câu và options trên transaction caller; không kiểm tra quyền.
 * @param db Transaction ghi của caller; FK đáp án hoãn được kiểm tra khi caller COMMIT.
 * @param input Aggregate hợp lệ; service phải kiểm tra links/readiness và rollback toàn bộ nếu lỗi.
 * @param out_group_id ID nhóm do DB cấp khi thành công; kết quả chưa được commit.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi nhập/frame/trạng thái/DB.
 */
AppErrorCode bank_group_insert_tx(sqlite3 *db, const BankGroupInput *input, int64_t *out_group_id, AppError *error);
/**
 * Sửa metadata nhóm chưa được đề tham chiếu; không thay thành phần con.
 * @param db Transaction ghi caller. @param group_id ID nhóm tồn tại, chưa có exam_groups.
 * @param input Aggregate mượn. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND, INVALID_STATE khi đã tham chiếu hoặc lỗi nhập/DB.
 */
AppErrorCode bank_group_update_metadata_tx(sqlite3 *db, int64_t group_id, const BankGroupInput *input, AppError *error);
/**
 * Thay toàn bộ stimuli/câu/options của nhóm chưa được tham chiếu; ID câu lấy lại từ DB.
 * @param db Transaction ghi caller; caller rollback nếu bất kỳ bước nào lỗi.
 * @param group_id ID nhóm chưa có exam_groups. @param input Nội dung thay thế mượn.
 * @param error Lỗi tĩnh. @return APP_OK, QUESTION_NOT_FOUND, INVALID_STATE hoặc lỗi nhập/DB.
 */
AppErrorCode bank_group_replace_children_tx(sqlite3 *db, int64_t group_id, const BankGroupInput *input, AppError *error);
/**
 * Chỉ cập nhật question_groups.is_active; không đổi nội dung hoặc is_active của các câu.
 * @param db Transaction ghi caller; không tự BEGIN/COMMIT/ROLLBACK hoặc kiểm tra quyền.
 * @param group_id ID nhóm tồn tại. @param active Cờ mới; gọi lại cùng giá trị vẫn thành công.
 * Caller phải kiểm tra readiness sau khi bật rồi commit/rollback toàn transaction.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, QUESTION_NOT_FOUND, INVALID_PAYLOAD, INVALID_STATE hoặc lỗi DB.
 */
AppErrorCode bank_group_set_active_tx(sqlite3 *db, int64_t group_id, bool active, AppError *error);
/**
 * Đọc metadata theo id tăng dần, tự rút ngắn trang để vừa frame, không trả storage_key.
 * @param db Transaction caller, không tự kiểm quyền/commit. @param page limit 1..100, offset >=0 trong miền V1.
 * @param out Trang sở hữu, dọn bằng bank_asset_page_free. @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD/INVALID_STATE, PAYLOAD_TOO_LARGE nếu một mục không vừa frame, hoặc lỗi DB.
 */
AppErrorCode bank_assets_page_tx(sqlite3 *db, const Pagination *page, BankAssetPage *out, AppError *error);
/**
 * Đọc metadata và storage_key nội bộ; không xuất đường dẫn này lên wire.
 * @param db Transaction caller. @param asset_id ID UTF-8 mượn, không phải đường dẫn.
 * @param out Sở hữu, dọn bằng asset_access_free. @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, ASSET_NOT_FOUND hoặc lỗi nhập/trạng thái/DB.
 */
AppErrorCode bank_asset_find_tx(sqlite3 *db, StringView asset_id, AssetAccess *out, AppError *error);
/**
 * INSERT phiên bản mới, không UPDATE/UPSERT/DELETE; caller đã hoàn tất file và tự commit/rollback.
 * @param db Transaction ghi caller. @param version Metadata/key nội bộ mượn, không nhận trực tiếp từ client.
 * @param out Metadata sở hữu, dọn bằng asset_metadata_free. @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD nếu trùng ID/key hoặc metadata sai, PAYLOAD_TOO_LARGE hoặc lỗi DB.
 */
AppErrorCode bank_asset_insert_tx(sqlite3 *db, const AssetAccess *version, AssetMetadata *out, AppError *error);

/**
 * Tự mở transaction đọc, xác minh admin và chặn payload trang vượt trần V1.
 * Handler kiểm tra toàn response bằng codec theo envelope thực tế của request.
 * @param services DB/registry mượn; không có transaction caller đang mở.
 * @param context Key kết nối; không lấy quyền từ payload hoặc cache role.
 * @param page Trang đã chuẩn hóa.
 * @param now Unix giây dùng kiểm tra hạn phiên.
 * @param out DTO thuộc caller sau commit; giải phóng bằng topic_page_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi quyền/payload/DB/kích thước.
 */
AppErrorCode bank_list_topics(ServiceContext *services, const RequestContext *context, const Pagination *page,
                              int64_t now, TopicPage *out, AppError *error);
/**
 * Thêm chủ đề admin bằng transaction ghi; kiểm tra kích thước response trước commit.
 * @param services DB/registry mượn; dịch vụ tự BEGIN/COMMIT/ROLLBACK.
 * @param context Phiên được kiểm tra với role hiện tại trong DB.
 * @param name Tên UTF-8 mượn; trim hai đầu, không tự cắt tên hoặc thêm giới hạn ký tự.
 * @param now Unix giây kiểm tra phiên.
 * @param out Topic thuộc caller chỉ sau commit; dùng topic_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi quyền/nhập/DB/frame; lỗi không để lại chủ đề mới.
 */
AppErrorCode bank_create_topic(ServiceContext *services, const RequestContext *context, StringView name,
                               int64_t now, Topic *out, AppError *error);
/**
 * Đổi tên chủ đề bằng quyền admin, giữ nguyên khóa và dữ liệu tham chiếu.
 * @param services DB/registry mượn; tự quản lý transaction ghi.
 * @param context Key phiên hiện hành.
 * @param topic_id ID an toàn, thiếu trả INVALID_PAYLOAD.
 * @param name Tên UTF-8 mượn; chuẩn hóa như khi thêm.
 * @param now Unix giây kiểm tra phiên.
 * @param out Topic thuộc caller; giải phóng bằng topic_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi quyền/nhập/DB/frame; commit lỗi giữ nguyên tên cũ.
 */
AppErrorCode bank_update_topic(ServiceContext *services, const RequestContext *context, int64_t topic_id,
                               StringView name, int64_t now, Topic *out, AppError *error);
/**
 * Tự mở transaction đọc, xác minh admin rồi lấy toàn bộ catalog dạng/cấp JLPT.
 * @param services DB/registry mượn, không có transaction đang mở.
 * @param context Key phiên admin; role đọc lại từ DB.
 * @param now Unix giây kiểm tra hạn/thu hồi phiên.
 * @param out Catalog thuộc caller; dùng bank_type_catalog_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi quyền/trạng thái/DB.
 */
AppErrorCode bank_get_type_catalog(ServiceContext *services, const RequestContext *context, int64_t now,
                                  BankTypeCatalog *out, AppError *error);
/**
 * Mở snapshot đọc và xác minh admin hiện tại trước khi lấy danh sách nhóm.
 * @param services DB/registry mượn, không có transaction đang mở. @param context Key phiên hiện hành.
 * @param filter Filter C đã chuẩn hóa pagination. @param now Unix giây kiểm tra phiên.
 * @param out Trang thuộc caller sau COMMIT; dùng bank_group_page_free. @param error Lỗi tĩnh.
 * @return APP_OK hoặc lỗi quyền/nhập/DB; lỗi không rollback transaction có sẵn của caller.
 */
AppErrorCode bank_list_groups(ServiceContext *services, const RequestContext *context, const BankFilter *filter,
                             int64_t now, BankGroupPage *out, AppError *error);
/**
 * Mở snapshot đọc đầy đủ nhóm dành cho admin, gồm transcript và đáp án đúng.
 * @param services DB/registry mượn, tự quản lý transaction. @param context Key phiên admin.
 * @param group_id ID nhóm. @param now Unix giây kiểm tra phiên.
 * @param out Nhóm thuộc caller sau COMMIT; dùng bank_group_detail_free. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND, PAYLOAD_TOO_LARGE hoặc lỗi quyền/nhập/DB.
 */
AppErrorCode bank_get_group(ServiceContext *services, const RequestContext *context, int64_t group_id,
                           int64_t now, BankGroupDetail *out, AppError *error);
/**
 * Tạo nhóm bằng quyền admin; validate, ghi, kiểm tra readiness/frame rồi COMMIT nguyên tử.
 * @param services DB/registry mượn. @param context Kết nối/phiên hiện hành, không tin role từ client.
 * @param input Aggregate mượn; nhóm tắt vẫn phải thỏa CHECK/FK, nhóm bật phải đủ bank_ready_groups.
 * @param now Unix giây kiểm tra phiên. @param out ID sau COMMIT, previous_group_id=null, created_version=false.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi quyền/nhập/media/frame/DB; lỗi rollback toàn bộ.
 */
AppErrorCode bank_create_group(ServiceContext *services, const RequestContext *context, const BankGroupInput *input,
                              int64_t now, BankWriteResult *out, AppError *error);
/**
 * Sửa tại chỗ nếu chưa tham chiếu; nếu đã dùng thì tạo nhóm mới và tắt nhóm cũ cùng transaction.
 * @param services DB/registry mượn. @param context Phiên admin còn hiệu lực.
 * @param group_id Nhóm cần sửa. @param input Nội dung thay thế mượn; không nhận ID câu từ client.
 * @param now Unix giây. @param out ID thực tế sau COMMIT, cờ tạo bản và ID trước đó; caller tải lại chi tiết.
 * @param error Lỗi tĩnh. @return APP_OK, QUESTION_NOT_FOUND hoặc lỗi quyền/nhập/media/frame/DB.
 */
AppErrorCode bank_update_group(ServiceContext *services, const RequestContext *context, int64_t group_id,
                              const BankGroupInput *input, int64_t now, BankWriteResult *out, AppError *error);
/**
 * Bật/tắt nhóm bằng quyền admin trong một transaction ghi; không tạo phiên bản nội dung mới.
 * @param services DB/registry mượn. @param context Phiên admin hiện hành; role được đọc lại từ DB.
 * @param group_id Nhóm cần bật/tắt. @param active Khi bật phải có dòng bank_ready_groups sau UPDATE,
 * và vừa frame GET_EXAM_SECTION theo exam_plan_group_fits với dự phòng metadata lớn nhất V1.
 * jlpt_options_valid=false vẫn hợp lệ cho custom; khi tắt không yêu cầu nhóm sẵn sàng.
 * @param now Unix giây kiểm tra phiên. @param out Summary sau COMMIT; giữ rỗng khi lỗi.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, QUESTION_NOT_FOUND, INVALID_PAYLOAD khi bật nhóm chưa sẵn sàng,
 * PAYLOAD_TOO_LARGE khi payload công khai vượt frame, hoặc lỗi quyền/DB.
 */
AppErrorCode bank_set_group_active(ServiceContext *services, const RequestContext *context, int64_t group_id,
                                 bool active, int64_t now, BankGroupSummary *out, AppError *error);
/**
 * Xác minh admin và đọc trang trong một transaction riêng; không phát event.
 * @param services DB/registry phiên mượn. @param context Kết nối hiện hành, role đọc lại từ DB.
 * @param page limit/offset đã chuẩn hóa. @param now Unix giây. @param out Trang sở hữu sau COMMIT.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi quyền/phân trang/frame/DB; lỗi không công bố output.
 */
AppErrorCode bank_list_assets(ServiceContext *services, const RequestContext *context, const Pagination *page,
                             int64_t now, BankAssetPage *out, AppError *error);
/**
 * Preview admin, xác minh lại phiên/role mỗi chunk rồi gọi asset_read_chunk; không phụ thuộc exam_id.
 * @param services Có config.media_root. @param context Phiên admin hiện hành.
 * @param input ID mượn; offset 0..byte_size, length 1..49152 (handler áp mặc định nếu omit).
 * @param now Unix giây. @param out Chunk sở hữu sau COMMIT, dọn bằng bank_asset_chunk_free.
 * @param error Lỗi tĩnh. @return APP_OK, ASSET_NOT_FOUND, INVALID_PAYLOAD hoặc lỗi quyền/DB/frame.
 */
AppErrorCode bank_get_asset_chunk(ServiceContext *services, const RequestContext *context,
    const BankAssetChunkInput *input, int64_t now, BankAssetChunk *out, AppError *error);

/**
 * Tạo registry một luồng; không mở file/DB hoặc tự gắn vào ServiceContext.
 * @param limits Dùng NQ_BANK_UPLOAD_DEFAULT_LIMITS cho mặc định V1.
 * @param out Con trỏ NULL đầu vào; caller sở hữu registry. @param error Lỗi tĩnh.
 * @return APP_OK, INVALID_PAYLOAD hoặc INTERNAL_ERROR.
 */
AppErrorCode bank_upload_registry_create(const BankUploadLimits *limits, BankUploadRegistry **out, AppError *error);
/** Hủy registry, đóng descriptor và dọn tệp tạm đang sở hữu; không xóa asset hoàn tất. @param value Địa chỉ con trỏ, gọi lặp an toàn. */
void bank_upload_registry_destroy(BankUploadRegistry **value);
/** Dọn upload khi now>=expires_at, không gia hạn phiên và không quét file ngoài registry. @param registry Có thể NULL. @param now Unix giây. */
void bank_upload_expire(BankUploadRegistry *registry, int64_t now);
/**
 * Bắt đầu upload admin dưới media_root có sẵn; sinh ID/key, không dùng filename/path client.
 * @param services DB/config/phiên mượn. @param context Phiên admin. @param registry Registry caller.
 * @param input kind/MIME/byte_size mượn; định dạng hỗ trợ ghi trong protocol mục media.
 * @param now Unix giây. @param out Tiến độ sở hữu, dọn bằng bank_upload_state_free. @param error Lỗi tĩnh.
 * @return APP_OK, PAYLOAD_TOO_LARGE, SERVER_BUSY khi hết slot hoặc lỗi quyền/input/file/DB.
 */
AppErrorCode bank_upload_begin(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    const BankUploadInput *input, int64_t now, BankUploadState *out, AppError *error);
/**
 * Ghi tuần tự 1..49152 byte đã được handler giải mã base64; xác minh admin và chủ phiên upload mỗi lần.
 * @param services DB/phiên mượn. @param context Kết nối hiện hành. @param registry Registry caller.
 * @param upload_id ID mượn. @param offset Phải bằng next_offset. @param bytes Byte mượn. @param length Số byte.
 * @param now Unix giây. @param out Tiến độ sở hữu sau ghi đủ; gia hạn idle timeout. @param error Lỗi tĩnh.
 * @return APP_OK, FORBIDDEN nếu khác phiên, INVALID_STATE nếu thiếu/hết hạn, INVALID_PAYLOAD hoặc lỗi quyền/I/O.
 * Ghi lỗi I/O hủy upload vì file có thể đã ghi một phần; không tự gửi lại chunk mất response.
 */
AppErrorCode bank_upload_write_chunk(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView upload_id, int64_t offset, const unsigned char *bytes, size_t length, int64_t now,
    BankUploadState *out, AppError *error);
/**
 * Kiểm đủ byte, header MIME, hash/size thực; công bố file mới rồi INSERT/COMMIT metadata trong transaction riêng.
 * @param services DB/config/phiên mượn. @param context Phiên admin sở hữu upload. @param registry Registry caller.
 * @param upload_id ID mượn. @param now Unix giây. @param out Metadata sở hữu sau COMMIT, dọn asset_metadata_free.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi quyền/trạng thái/input/frame/file/DB.
 * FINISH sớm giữ upload; lỗi sau bước kiểm đủ byte hủy file mới/slot. BEGIN DB thất bại không thay upload.
 * Lỗi đọc header/hash (kể cả EOF bất ngờ) trả INTERNAL_ERROR; sai định dạng/MIME trả INVALID_PAYLOAD.
 * EINTR được thử lại và đọc một phần được ghép đủ, không bị coi là sai định dạng.
 * Gọi lặp sau thành công trả INVALID_STATE. Crash giữa file/DB có thể để file mồ côi, không ghi đè phiên bản cũ.
 */
AppErrorCode bank_upload_finish(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView upload_id, int64_t now, AssetMetadata *out, AppError *error);
/**
 * Hủy upload của đúng phiên admin, xóa tệp tạm và giải phóng slot; không xóa asset đã hoàn tất.
 * @param services DB/phiên mượn. @param context Phiên admin hiện hành. @param registry Registry caller.
 * @param upload_id ID mượn. @param now Unix giây. @param error Lỗi tĩnh.
 * @return APP_OK, FORBIDDEN, INVALID_STATE nếu thiếu/hết hạn/đã hoàn tất, hoặc lỗi quyền/DB.
 */
AppErrorCode bank_upload_abort(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView upload_id, int64_t now, AppError *error);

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
