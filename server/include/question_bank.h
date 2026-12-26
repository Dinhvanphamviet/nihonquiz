/*
 * Tệp: question_bank.h
 * Người phụ trách: Đinh Văn Phạm Việt
 *
 * Tổng quan: DTO và API admin quản lý câu hỏi, lựa chọn, chủ đề và media ngân hàng.
 * Việt quản trị dữ liệu kho trên schema 8 và xem trước khi biên tập.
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
    NullableInt topic_id, question_difficulty;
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
    const BankQuestionInput *question;
} BankEntryInput;

typedef struct { bool eligible_now; NullableBool jlpt_options_valid; } BankReadiness;
typedef struct {
    int64_t id;
    NullableInt difficulty, question_difficulty;
    bool is_active, is_referenced;
    BankReadiness readiness;
} BankQuestionSummary;
typedef struct {
    BankQuestionSummary *items; size_t count; Pagination page; bool has_more;
} BankQuestionPage;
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
    BankQuestion *question;
    AssetMetadata *assets; size_t asset_count;
} BankEntryDetail;

/* Sở hữu các mảng input; chuỗi/document mượn BankEntryDetail nguồn đến khi lưu xong. */
typedef struct {
    BankEntryInput input;
    BankStimulusInput *stimuli;
    BankQuestionInput *question;
    BankOptionInput *options;
} BankEntryEdit;
typedef struct { int64_t question_id; NullableInt previous_question_id; bool created_version; } BankWriteResult;
typedef struct { OwnedString field, message; } BankIssue;
typedef struct { BankIssue *items; size_t count; } BankValidation;
typedef struct {
    QuestionType code; Category category; int64_t position, option_count;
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
void bank_entry_detail_free(BankEntryDetail *value);
void bank_question_page_free(BankQuestionPage *value);
void bank_validation_free(BankValidation *value);
void bank_type_catalog_free(BankTypeCatalog *value);
void bank_asset_page_free(BankAssetPage *value);
void bank_asset_chunk_free(BankAssetChunk *value);
void bank_upload_state_free(BankUploadState *value);

/**
 * Chuyển DTO đã đọc sang input biên tập, chuẩn hóa riêng vị trí ngữ liệu theo thứ tự cũ.
 * @param entry Câu hỏi nguồn giữ nguyên; phải còn sống đến khi dùng xong input biên tập.
 * @param out Ban đầu rỗng; sở hữu các mảng stimuli/question/options, dùng bank_entry_edit_free.
 * Chuỗi/document chỉ mượn nguồn. Giữ nguyên position câu/options và mọi ID node/target.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD khi DTO sai hoặc INTERNAL_ERROR khi cấp phát lỗi.
 */
AppErrorCode bank_entry_prepare_edit(const BankEntryDetail *entry, BankEntryEdit *out, AppError *error);
/** Giải phóng mảng input biên tập, không giải phóng chuỗi/document nguồn. @param edit Có thể NULL/rỗng. */
void bank_entry_edit_free(BankEntryEdit *edit);

/**
 * Đọc trang chủ đề admin theo id giảm dần, lấy thêm một dòng để xác định has_more.
 * @param db DB trong transaction caller; không tự commit/rollback.
 * @param page Limit 1..100 và offset không âm đã chuẩn hóa.
 * @param out DTO thuộc caller; giải phóng bằng topic_page_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD, INVALID_STATE hoặc lỗi DB/bộ nhớ.
 */
AppErrorCode repo_bank_list_topics_tx(sqlite3 *db, const Pagination *page, TopicPage *out, AppError *error);
/**
 * Trim tên UTF-8, thêm chủ đề và đọc lại id/name bằng statement có bind.
 * @param db DB trong transaction ghi caller.
 * @param name Chuỗi mượn; không đổi hoa/thường hoặc khoảng trắng giữa tên.
 * @param out Topic độc lập; caller dùng topic_free, vẫn cần commit transaction.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; INVALID_PAYLOAD khi tên rỗng/sai/trùng; hoặc lỗi DB/trạng thái.
 */
AppErrorCode repo_bank_create_topic_tx(sqlite3 *db, StringView name, Topic *out, AppError *error);
/**
 * Đổi tên chủ đề, giữ nguyên ID và các tham chiếu trong câu hỏi/đề.
 * @param db DB trong transaction ghi caller.
 * @param topic_id ID an toàn của chủ đề tồn tại.
 * @param name Tên UTF-8 mượn, được trim như khi thêm.
 * @param out Topic thuộc caller; giải phóng bằng topic_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD khi ID thiếu/tên sai hoặc trùng, hoặc lỗi DB.
 */
AppErrorCode repo_bank_update_topic_tx(sqlite3 *db, int64_t topic_id, StringView name, Topic *out, AppError *error);
/**
 * Đọc quy tắc dạng/cấp từ catalog JLPT, không lọc theo kho câu hỏi sẵn sàng.
 * @param db DB trong transaction đọc caller.
 * @param out Catalog theo position; levels theo N1..N5; caller dùng bank_type_catalog_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi trạng thái/DB/dữ liệu catalog không hợp lệ.
 */
AppErrorCode repo_bank_get_type_catalog_tx(sqlite3 *db, BankTypeCatalog *out, AppError *error);
/**
 * Đọc trang câu hỏi admin theo ID giảm dần, kể cả câu hỏi tắt hoặc chưa sẵn sàng.
 * @param db Transaction đọc của caller. @param filter Filter đã có pagination 1..100.
 * @param out Trang thuộc caller; dùng bank_question_page_free. @param error Lỗi tĩnh.
 * @return APP_OK; INVALID_PAYLOAD nếu topic_id không tồn tại; hoặc lỗi nhập/trạng thái/DB.
 *         Filter cấp câu khớp cùng một câu; topic hợp lệ không có câu hỏi vẫn trả trang rỗng.
 */
AppErrorCode repo_bank_list_questions_tx(sqlite3 *db, const BankFilter *filter, BankQuestionPage *out, AppError *error);
/**
 * Đọc toàn bộ câu hỏi và con trong snapshot caller; không lấy payload đã lọc của bộ ghép.
 * @param db Transaction caller. @param question_id ID câu hỏi dương trong miền JS an toàn.
 * @param out Câu hỏi sở hữu document/mảng/metadata, dùng bank_entry_detail_free. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND, PAYLOAD_TOO_LARGE hoặc lỗi nhập/DB/dữ liệu lưu.
 */
AppErrorCode repo_bank_get_question_tx(sqlite3 *db, int64_t question_id, BankEntryDetail *out, AppError *error);
/**
 * Kiểm tra mọi exam_groups, bao gồm đề đang chờ; không thay snapshot hoặc nội dung.
 * @param db Transaction caller. @param question_id ID câu hỏi cần tồn tại.
 * @param out Cờ tham chiếu. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND hoặc lỗi nhập/trạng thái/DB.
 */
AppErrorCode repo_bank_question_is_referenced_tx(sqlite3 *db, int64_t question_id, bool *out, AppError *error);
/**
 * Đọc readiness từ view; không có dòng trả false/null, không tự kiểm tra quy tắc ghép.
 * @param db Transaction caller. @param question_id ID câu hỏi cần tồn tại.
 * @param out eligible_now và jlpt_options_valid nullable. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND hoặc lỗi nhập/trạng thái/DB.
 */
AppErrorCode repo_bank_get_question_readiness_tx(sqlite3 *db, int64_t question_id, BankReadiness *out, AppError *error);
/**
 * Kiểm tra thuần aggregate: wire T03, vị trí, lựa chọn, ID node và target; không đọc DB.
 * @param input Dữ liệu mượn, document là JSON UTF-8; không giữ con trỏ sau lời gọi.
 * @param out Issues sở hữu field/message, ban đầu rỗng; free cả khi trả lỗi bằng bank_validation_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD, PAYLOAD_TOO_LARGE hoặc INTERNAL_ERROR.
 */
AppErrorCode bank_entry_validate_input(const BankEntryInput *input, BankValidation *out, AppError *error);
/**
 * Kiểm tra thuần và chủ đề/cấp/dạng/media trong cùng snapshot caller.
 * @param db DB đang có transaction; không tự BEGIN/COMMIT/ROLLBACK.
 * @param input Aggregate mượn. @param out Issues sở hữu, dùng bank_validation_free kể cả khi lỗi.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, ASSET_NOT_FOUND, INVALID_PAYLOAD hoặc lỗi frame/trạng thái/DB.
 */
AppErrorCode bank_entry_validate_links_tx(sqlite3 *db, const BankEntryInput *input, BankValidation *out, AppError *error);
/**
 * Chèn câu hỏi, stimuli, câu và options trên transaction caller; không kiểm tra quyền.
 * @param db Transaction ghi của caller; FK đáp án hoãn được kiểm tra khi caller COMMIT.
 * @param input Aggregate hợp lệ; service phải kiểm tra links/readiness và rollback toàn bộ nếu lỗi.
 * @param out_question_id ID câu hỏi do DB cấp khi thành công; kết quả chưa được commit.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi nhập/frame/trạng thái/DB.
 */
AppErrorCode repo_bank_create_question_tx(sqlite3 *db, const BankEntryInput *input, int64_t *out_question_id, AppError *error);
/**
 * Thay câu hỏi và ngữ liệu trong giao dịch của bên gọi.
 * Câu đã được đề tham chiếu phải đi qua luồng tạo phiên bản.
 */
AppErrorCode repo_bank_update_question_tx(sqlite3 *db, int64_t question_id, const BankEntryInput *input, AppError *error);
/**
 * Chỉ cập nhật bank_question_details.is_active; không đổi nội dung hoặc is_active của các câu.
 * @param db Transaction ghi caller; không tự BEGIN/COMMIT/ROLLBACK hoặc kiểm tra quyền.
 * @param question_id ID câu hỏi tồn tại. @param active Cờ mới; gọi lại cùng giá trị vẫn thành công.
 * Caller phải kiểm tra readiness sau khi bật rồi commit/rollback toàn transaction.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, QUESTION_NOT_FOUND, INVALID_PAYLOAD, INVALID_STATE hoặc lỗi DB.
 */
AppErrorCode repo_bank_set_question_active_tx(sqlite3 *db, int64_t question_id, bool active, AppError *error);
/**
 * Đọc metadata theo id tăng dần, tự rút ngắn trang để vừa frame, không trả storage_key.
 * @param db Transaction caller, không tự kiểm quyền/commit. @param page limit 1..100, offset >=0 trong miền V1.
 * @param out Trang sở hữu, dọn bằng bank_asset_page_free. @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD/INVALID_STATE, PAYLOAD_TOO_LARGE nếu một mục không vừa frame, hoặc lỗi DB.
 */
AppErrorCode repo_bank_list_assets_tx(sqlite3 *db, const Pagination *page, BankAssetPage *out, AppError *error);
/**
 * Đọc metadata và storage_key nội bộ; không xuất đường dẫn này lên wire.
 * @param db Transaction caller. @param asset_id ID UTF-8 mượn, không phải đường dẫn.
 * @param out Sở hữu, dọn bằng asset_access_free. @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, ASSET_NOT_FOUND hoặc lỗi nhập/trạng thái/DB.
 */
AppErrorCode repo_bank_find_asset_tx(sqlite3 *db, StringView asset_id, AssetAccess *out, AppError *error);
/**
 * INSERT phiên bản mới, không UPDATE/UPSERT/DELETE; caller đã hoàn tất file và tự commit/rollback.
 * @param db Transaction ghi caller. @param version Metadata/key nội bộ mượn, không nhận trực tiếp từ client.
 * @param out Metadata sở hữu, dọn bằng asset_metadata_free. @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD nếu trùng ID/key hoặc metadata sai, PAYLOAD_TOO_LARGE hoặc lỗi DB.
 */
AppErrorCode repo_bank_insert_asset_tx(sqlite3 *db, const AssetAccess *version, AssetMetadata *out, AppError *error);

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
AppErrorCode service_bank_list_topics(ServiceContext *services, const RequestContext *context, const Pagination *page,
                              int64_t now, TopicPage *out, AppError *error);
/**
 * Tự mở transaction đọc, xác minh admin rồi lấy toàn bộ catalog dạng/cấp JLPT.
 * @param services DB/registry mượn, không có transaction đang mở.
 * @param context Key phiên admin; role đọc lại từ DB.
 * @param now Unix giây kiểm tra hạn/thu hồi phiên.
 * @param out Catalog thuộc caller; dùng bank_type_catalog_free.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi quyền/trạng thái/DB.
 */
AppErrorCode service_bank_get_type_catalog(ServiceContext *services, const RequestContext *context, int64_t now,
                                  BankTypeCatalog *out, AppError *error);
/**
 * Mở snapshot đọc và xác minh admin hiện tại trước khi lấy danh sách câu hỏi.
 * @param services DB/registry mượn, không có transaction đang mở. @param context Key phiên hiện hành.
 * @param filter Filter C đã chuẩn hóa pagination. @param now Unix giây kiểm tra phiên.
 * @param out Trang thuộc caller sau COMMIT; dùng bank_question_page_free. @param error Lỗi tĩnh.
 * @return APP_OK hoặc lỗi quyền/nhập/DB; lỗi không rollback transaction có sẵn của caller.
 */
AppErrorCode service_bank_list_questions(ServiceContext *services, const RequestContext *context, const BankFilter *filter,
                             int64_t now, BankQuestionPage *out, AppError *error);
/**
 * Mở snapshot đọc đầy đủ câu hỏi dành cho admin, gồm transcript và đáp án đúng.
 * @param services DB/registry mượn, tự quản lý transaction. @param context Key phiên admin.
 * @param question_id ID câu hỏi. @param now Unix giây kiểm tra phiên.
 * @param out Câu hỏi thuộc caller sau COMMIT; dùng bank_entry_detail_free. @param error Lỗi tĩnh.
 * @return APP_OK, QUESTION_NOT_FOUND, PAYLOAD_TOO_LARGE hoặc lỗi quyền/nhập/DB.
 */
AppErrorCode service_bank_get_question(ServiceContext *services, const RequestContext *context, int64_t question_id,
                           int64_t now, BankEntryDetail *out, AppError *error);
/**
 * Tạo câu hỏi bằng quyền admin; validate, ghi, kiểm tra readiness/frame rồi COMMIT nguyên tử.
 * @param services DB/registry mượn. @param context Kết nối/phiên hiện hành, không tin role từ client.
 * @param input Aggregate mượn; câu hỏi tắt vẫn phải thỏa CHECK/FK, câu hỏi bật phải đủ bank_ready_questions.
 * @param now Unix giây kiểm tra phiên. @param out ID sau COMMIT, previous_question_id=null, created_version=false.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi quyền/nhập/media/frame/DB; lỗi rollback toàn bộ.
 */
AppErrorCode service_bank_create_question(ServiceContext *services, const RequestContext *context, const BankEntryInput *input,
                              int64_t now, BankWriteResult *out, AppError *error);
/**
 * Sửa tại chỗ nếu chưa tham chiếu; nếu đã dùng thì tạo câu hỏi mới và tắt câu hỏi cũ cùng transaction.
 * @param services DB/registry mượn. @param context Phiên admin còn hiệu lực.
 * @param question_id Câu hỏi cần sửa. @param input Nội dung thay thế mượn; không nhận ID câu từ client.
 * @param now Unix giây. @param out ID thực tế sau COMMIT, cờ tạo bản và ID trước đó; caller tải lại chi tiết.
 * @param error Lỗi tĩnh. @return APP_OK, QUESTION_NOT_FOUND hoặc lỗi quyền/nhập/media/frame/DB.
 */
AppErrorCode service_bank_update_question(ServiceContext *services, const RequestContext *context, int64_t question_id,
                              const BankEntryInput *input, int64_t now, BankWriteResult *out, AppError *error);
/**
 * Bật/tắt câu hỏi bằng quyền admin trong một transaction ghi; không tạo phiên bản nội dung mới.
 * @param services DB/registry mượn. @param context Phiên admin hiện hành; role được đọc lại từ DB.
 * @param question_id Câu hỏi cần bật/tắt. @param active Khi bật phải có dòng bank_ready_questions sau UPDATE,
 * và vừa frame GET_EXAM_SECTION câu đơn với dự phòng metadata lớn nhất V1.
 * jlpt_options_valid=false vẫn hợp lệ cho custom; khi tắt không yêu cầu câu hỏi sẵn sàng.
 * @param now Unix giây kiểm tra phiên. @param out Summary sau COMMIT; giữ rỗng khi lỗi.
 * @param error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, QUESTION_NOT_FOUND, INVALID_PAYLOAD khi bật câu hỏi chưa sẵn sàng,
 * PAYLOAD_TOO_LARGE khi payload công khai vượt frame, hoặc lỗi quyền/DB.
 */
AppErrorCode service_bank_set_question_active(ServiceContext *services, const RequestContext *context, int64_t question_id,
                                 bool active, int64_t now, BankQuestionSummary *out, AppError *error);
/**
 * Xác minh admin và đọc trang trong một transaction riêng; không phát event.
 * @param services DB/registry phiên mượn. @param context Kết nối hiện hành, role đọc lại từ DB.
 * @param page limit/offset đã chuẩn hóa. @param now Unix giây. @param out Trang sở hữu sau COMMIT.
 * @param error Lỗi tĩnh. @return APP_OK hoặc lỗi quyền/phân trang/frame/DB; lỗi không công bố output.
 */
AppErrorCode service_bank_list_assets(ServiceContext *services, const RequestContext *context, const Pagination *page,
                             int64_t now, BankAssetPage *out, AppError *error);
/**
 * Preview admin, xác minh lại phiên/role mỗi chunk rồi gọi asset_read_chunk; không phụ thuộc exam_id.
 * @param services Có config.media_root. @param context Phiên admin hiện hành.
 * @param input ID mượn; offset 0..byte_size, length 1..49152 (handler áp mặc định nếu omit).
 * @param now Unix giây. @param out Chunk sở hữu sau COMMIT, dọn bằng bank_asset_chunk_free.
 * @param error Lỗi tĩnh. @return APP_OK, ASSET_NOT_FOUND, INVALID_PAYLOAD hoặc lỗi quyền/DB/frame.
 */
AppErrorCode service_bank_get_asset_chunk(ServiceContext *services, const RequestContext *context,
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
AppErrorCode service_bank_upload_begin(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    const BankUploadInput *input, int64_t now, BankUploadState *out, AppError *error);
/**
 * Ghi tuần tự 1..49152 byte đã được handler giải mã base64; xác minh admin và chủ phiên upload mỗi lần.
 * @param services DB/phiên mượn. @param context Kết nối hiện hành. @param registry Registry caller.
 * @param upload_id ID mượn. @param offset Phải bằng next_offset. @param bytes Byte mượn. @param length Số byte.
 * @param now Unix giây. @param out Tiến độ sở hữu sau ghi đủ; gia hạn idle timeout. @param error Lỗi tĩnh.
 * @return APP_OK, FORBIDDEN nếu khác phiên, INVALID_STATE nếu thiếu/hết hạn, INVALID_PAYLOAD hoặc lỗi quyền/I/O.
 * Ghi lỗi I/O hủy upload vì file có thể đã ghi một phần; không tự gửi lại chunk mất response.
 */
AppErrorCode service_bank_upload_chunk(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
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
AppErrorCode service_bank_upload_finish(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView upload_id, int64_t now, AssetMetadata *out, AppError *error);
/**
 * Hủy upload của đúng phiên admin, xóa tệp tạm và giải phóng slot; không xóa asset đã hoàn tất.
 * @param services DB/phiên mượn. @param context Phiên admin hiện hành. @param registry Registry caller.
 * @param upload_id ID mượn. @param now Unix giây. @param error Lỗi tĩnh.
 * @return APP_OK, FORBIDDEN, INVALID_STATE nếu thiếu/hết hạn/đã hoàn tất, hoặc lỗi quyền/DB.
 */
AppErrorCode service_bank_upload_abort(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView upload_id, int64_t now, AppError *error);

#define NQ_BANK_ACTIONS(X) \
    X(BANK_LIST_TOPICS, bank_list_topics) \
    X(BANK_GET_TYPE_CATALOG, bank_get_type_catalog) \
    X(BANK_LIST_QUESTIONS, bank_list_questions) X(BANK_GET_QUESTION, bank_get_question) \
    X(BANK_CREATE_QUESTION, bank_create_question) X(BANK_UPDATE_QUESTION, bank_update_question) \
    X(BANK_SET_QUESTION_ACTIVE, bank_set_question_active) X(BANK_LIST_ASSETS, bank_list_assets) \
    X(BANK_GET_ASSET_CHUNK, bank_get_asset_chunk) X(BANK_UPLOAD_BEGIN, bank_upload_begin) \
    X(BANK_UPLOAD_CHUNK, bank_upload_chunk) X(BANK_UPLOAD_FINISH, bank_upload_finish) \
    X(BANK_UPLOAD_ABORT, bank_upload_abort)
#define NQ_BANK_HANDLER_DECL(action, name) AppErrorCode handle_##name(ServiceContext *, const RequestContext *, const ProtocolRequest *, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *);
NQ_BANK_ACTIONS(NQ_BANK_HANDLER_DECL)
#undef NQ_BANK_HANDLER_DECL
#endif
