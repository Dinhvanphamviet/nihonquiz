#include "auth.h"
#include "assets.h"
#include "exam_plan.h"
#include "history.h"
#include "password.h"
#include "users.h"
#include "config.h"
#include "exam.h"
#include "rooms.h"
#include "question_bank.h"
#include <sodium.h>
#include <stdlib.h>

const BankUploadLimits NQ_BANK_UPLOAD_DEFAULT_LIMITS = {
    .maximum_file_bytes = INT64_C(104857600),
    .idle_timeout_seconds = 120,
    .maximum_uploads = 2
};

/**
 * @brief Giải phóng chuỗi có vùng nhớ sở hữu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp.
 */
void owned_string_free(OwnedString *v) { if (v) { free(v->data); *v = (OwnedString){0}; } }
/**
 * @brief Giải phóng mảng byte có vùng nhớ sở hữu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Mảng byte có vùng nhớ riêng và độ dài thực do bên gọi cung cấp.
 */
void owned_bytes_free(OwnedBytes *v) { if (v) { free(v->data); *v = (OwnedBytes){0}; } }
/**
 * @brief Giải phóng người dùng và các vùng nhớ thuộc đối tượng.
 * @param[out] v ID tài khoản, tên đăng nhập và tên hiển thị do bên gọi cung cấp.
 */
void user_free(User *v)
{
    if (!v) return;
    owned_string_free(&v->username); owned_string_free(&v->display_name); *v = (User){0};
}
/**
 * @brief Xóa token gốc tại bên gọi.
 * @param[in,out] v Giá trị <code>v</code> của bên gọi, được cập nhật trong lượt này.
 */
void session_credentials_clear(SessionCredentials *v) { if (v) sodium_memzero(v, sizeof *v); }
/**
 * @brief Xóa hash trước giải phóng.
 * @param[in,out] v Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp; hàm cập
 *   nhật phần trạng thái liên quan.
 */
void password_hash_clear(OwnedString *v)
{
    if (!v) return;
    if (v->data) sodium_memzero(v->data, v->length);
    owned_string_free(v);
}
/**
 * @brief Xóa hash và giải phóng profile.
 * @param[out] v Bản ghi dùng đối chiếu đăng nhập của tài khoản do bên gọi cung cấp.
 */
void user_auth_record_free(UserAuthRecord *v)
{
    if (!v) return;
    user_free(&v->user); password_hash_clear(&v->password_hash); *v = (UserAuthRecord){0};
}
/**
 * @brief Xóa token và giải phóng user.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void login_result_free(LoginResult *v)
{
    if (!v) return;
    user_free(&v->user); session_credentials_clear(&v->session); *v = (LoginResult){0};
}
/**
 * @brief Giải phóng user và đặt về 0.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void resume_result_free(ResumeResult *v) { if (v) { user_free(&v->user); *v = (ResumeResult){0}; } }
/**
 * @brief Giải phóng cấu hình đề và các vùng nhớ thuộc đối tượng.
 * @param[out] v Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi cung
 *   cấp.
 */
void exam_config_free(ExamConfig *v) { if (v) { free(v->type_quotas); *v = (ExamConfig){0}; } }
/**
 * @brief Giải phóng kết quả và các vùng nhớ thuộc đối tượng.
 * @param[out] v Số câu đúng, tổng số câu và thời điểm chốt của một lượt do bên gọi cung cấp.
 */
void result_free(Result *v) { if (v) { owned_string_free(&v->room_code); *v = (Result){0}; } }
/**
 * @brief Giải phóng phòng thi kết quả và các vùng nhớ thuộc đối tượng.
 * @param[out] v Điểm và thông tin hiển thị của một thành viên do bên gọi cung cấp.
 */
void room_result_free(RoomResult *v)
{
    if (!v) return;
    result_free(&v->result); owned_string_free(&v->display_name); *v = (RoomResult){0};
}
/**
 * @brief Giải phóng phòng thi bản tóm tắt và các vùng nhớ thuộc đối tượng.
 * @param[out] v Thông tin tóm tắt của phòng do bên gọi cung cấp.
 */
void room_summary_free(RoomSummary *v)
{
    if (!v) return;
    owned_string_free(&v->room_code); owned_string_free(&v->owner_name); *v = (RoomSummary){0};
}
/**
 * @brief Giải phóng thành viên và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void member_free(Member *v) { if (v) { owned_string_free(&v->display_name); *v = (Member){0}; } }
/**
 * @brief Giải phóng trạng thái bài thi và các vùng nhớ thuộc đối tượng.
 * @param[out] v Trạng thái bài thi, phần thi và lượt của người đang làm do bên gọi cung cấp.
 */
void exam_state_free(ExamState *v)
{
    if (!v) return;
    exam_config_free(&v->config); free(v->sections);
    result_free(&v->result); *v = (ExamState){0};
}
/**
 * @brief Giải phóng đáp án trang dữ liệu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Trang đáp án đã lưu và mốc đọc tiếp do bên gọi cung cấp.
 */
void answer_page_free(AnswerPage *v) { if (v) { free(v->items); *v = (AnswerPage){0}; } }
/**
 * @brief Giải phóng nội dung nội dung có cấu trúc và các vùng nhớ thuộc đối tượng.
 * @param[in] v Giá trị <code>v</code> do bên gọi truyền vào.
 */
void content_document_free(ContentDocument *v) { if (v) owned_string_free(&v->json); }
/**
 * @brief Giải phóng tệp media thông tin mô tả và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void asset_metadata_free(AssetMetadata *v)
{
    if (!v) return;
    owned_string_free(&v->id); owned_string_free(&v->media_type); *v = (AssetMetadata){0};
}
/**
 * @brief Giải phóng bài thi câu hỏi và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void exam_question_free(ExamQuestion *v)
{
    if (!v) return;
    content_document_free(&v->prompt); owned_string_free(&v->target_ref_id);
    if (v->options) {
        for (size_t i = 0; i < v->option_count; ++i) content_document_free(&v->options[i].content);
    }
    free(v->options); owned_string_free(&v->explanation); *v = (ExamQuestion){0};
}
/**
 * @brief Giải phóng bài thi nhóm câu hỏi và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void exam_group_free(ExamGroup *v)
{
    if (!v) return;
    content_document_free(&v->instructions);
    if (v->stimuli) {
        for (size_t i = 0; i < v->stimulus_count; ++i) {
            owned_string_free(&v->stimuli[i].label); content_document_free(&v->stimuli[i].content);
        }
    }
    if (v->questions) for (size_t i = 0; i < v->question_count; ++i) exam_question_free(&v->questions[i]);
    if (v->assets) for (size_t i = 0; i < v->asset_count; ++i) asset_metadata_free(&v->assets[i]);
    free(v->stimuli); free(v->questions); free(v->assets); *v = (ExamGroup){0};
}
/**
 * @brief Giải phóng nhóm câu hỏi trang dữ liệu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Các nhóm câu thuộc một trang của phần thi do bên gọi cung cấp.
 */
void group_page_free(GroupPage *v)
{
    if (!v) return;
    if (v->groups) for (size_t i = 0; i < v->count; ++i) exam_group_free(&v->groups[i]);
    free(v->groups); *v = (GroupPage){0};
}
/**
 * @brief Giải phóng chủ đề trang dữ liệu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void topic_page_free(TopicPage *v)
{
    if (!v) return;
    if (v->items) for (size_t i = 0; i < v->count; ++i) owned_string_free(&v->items[i].name);
    free(v->items); *v = (TopicPage){0};
}
/**
 * @brief Giải phóng chủ đề và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void topic_free(Topic *v) { if (v) { owned_string_free(&v->name); *v = (Topic){0}; } }
/**
 * @brief Giải phóng dạng câu hỏi trang dữ liệu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void question_type_page_free(QuestionTypePage *v) { if (v) { free(v->items); *v = (QuestionTypePage){0}; } }
/**
 * @brief Giải phóng danh sách các phần thi và các vùng nhớ thuộc đối tượng.
 * @param[out] v Danh sách phần thi và thời lượng từng phần do bên gọi cung cấp.
 */
void section_list_free(SectionList *v) { if (v) { free(v->items); *v = (SectionList){0}; } }
/**
 * @brief Giải phóng danh sách ứng viên ghép đề và các vùng nhớ thuộc đối tượng.
 * @param[out] v Các nhóm câu đủ điều kiện từ kho do bên gọi cung cấp.
 */
void candidate_list_free(CandidateList *v) { if (v) { free(v->items); *v = (CandidateList){0}; } }
/**
 * @brief Giải phóng danh sách nhóm đã chọn và các vùng nhớ thuộc đối tượng.
 * @param[out] v Các vị trí và ID nhóm câu đã chọn do bên gọi cung cấp.
 */
void group_selection_free(GroupSelection *v) { if (v) { free(v->items); *v = (GroupSelection){0}; } }
/**
 * @brief Giải phóng kế hoạch ghép đề và các vùng nhớ thuộc đối tượng.
 * @param[out] v Kế hoạch ghép gồm phần thi và payload cố định của từng nhóm câu do bên gọi
 *   cung cấp.
 */
void exam_plan_free(ExamPlan *v)
{
    if (!v) return;
    if (v->groups) for (size_t i = 0; i < v->group_count; ++i) owned_string_free(&v->groups[i].snapshot_json);
    free(v->groups); free(v->sections); *v = (ExamPlan){0};
}
/**
 * @brief Giải phóng mã phòng/mảng và đặt trang về 0; NULL hoặc gọi lặp an toàn.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void my_exam_page_free(MyExamPage *v)
{
    if (!v) return;
    if (v->items) for (size_t i = 0; i < v->count; ++i) owned_string_free(&v->items[i].room_code);
    free(v->items); *v = (MyExamPage){0};
}
/**
 * @brief Giải phóng từng Result và mảng, đặt trang về 0.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void history_page_free(HistoryPage *v)
{
    if (!v) return;
    if (v->items) for (size_t i = 0; i < v->count; ++i) result_free(&v->items[i]);
    free(v->items); *v = (HistoryPage){0};
}
/**
 * @brief Giải phóng tệp media <code>access</code> và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void asset_access_free(AssetAccess *v)
{
    if (!v) return;
    asset_metadata_free(&v->metadata); owned_string_free(&v->storage_key); *v = (AssetAccess){0};
}
/**
 * @brief Giải phóng một đoạn dữ liệu media và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void asset_chunk_free(AssetChunk *v)
{
    if (!v) return;
    owned_string_free(&v->asset_id); owned_string_free(&v->data_base64); *v = (AssetChunk){0};
}
/**
 * @brief Giải phóng một đoạn dữ liệu media <code>data</code> và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void asset_chunk_data_free(AssetChunkData *v)
{
    if (!v) return;
    owned_string_free(&v->asset_id); owned_string_free(&v->data_base64); *v = (AssetChunkData){0};
}
/**
 * @brief Tính hoặc chuyển dạng câu hỏi chuỗi dùng trong kiểu dữ liệu dùng chung.
 * @param[in] type Giá trị kiểu do bên gọi truyền vào.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
const char *question_type_string(QuestionType type)
{
    switch (type) {
#define NQ_TYPE_CASE(symbol, wire) case QUESTION_##symbol: return #wire;
    NQ_QUESTION_TYPES(NQ_TYPE_CASE)
#undef NQ_TYPE_CASE
    default: return NULL;
    }
}

/**
 * @brief Giải phóng cấu hình.
 * @param[out] v Cấu hình cổng, đường dẫn DB, TLS, media và số client do bên gọi cung cấp.
 */
void config_free(ServerConfig *v)
{
    if (!v) return;
    owned_string_free(&v->host); owned_string_free(&v->database_path);
    owned_string_free(&v->certificate_path); owned_string_free(&v->private_key_path);
    owned_string_free(&v->log_path); owned_string_free(&v->media_root); *v = (ServerConfig){0};
}
/**
 * @brief Giải phóng bài thi <code>record</code> và các vùng nhớ thuộc đối tượng.
 * @param[out] v Bản ghi bài thi từ SQLite, gồm cấu hình và các mốc thời gian do bên gọi cung
 *   cấp.
 */
void exam_record_free(ExamRecord *v)
{
    if (!v) return;
    owned_string_free(&v->room_code); exam_config_free(&v->config); *v = (ExamRecord){0};
}
/**
 * @brief Giải phóng phòng thi <code>details</code> và các vùng nhớ thuộc đối tượng.
 * @param[out] v Chi tiết phòng, gồm trạng thái và cấu hình đề do bên gọi cung cấp.
 */
void room_details_free(RoomDetails *v)
{
    if (!v) return;
    room_summary_free(&v->room); exam_config_free(&v->config); *v = (RoomDetails){0};
}
/**
 * @brief Giải phóng phòng thi trang dữ liệu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Trang danh sách phòng do bên gọi cung cấp.
 */
void room_page_free(RoomPage *v)
{
    if (!v) return;
    if (v->items) for (size_t i = 0; i < v->count; ++i) room_summary_free(&v->items[i]);
    free(v->items); *v = (RoomPage){0};
}
/**
 * @brief Giải phóng thành viên trang dữ liệu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Trang thành viên phòng do bên gọi cung cấp.
 */
void member_page_free(MemberPage *v)
{
    if (!v) return;
    if (v->items) for (size_t i = 0; i < v->count; ++i) member_free(&v->items[i]);
    free(v->items); *v = (MemberPage){0};
}
/**
 * @brief Giải phóng phòng thi kết quả trang dữ liệu và các vùng nhớ thuộc đối tượng.
 * @param[out] v Trang kết quả của các thành viên do bên gọi cung cấp.
 */
void room_result_page_free(RoomResultPage *v)
{
    if (!v) return;
    if (v->items) for (size_t i = 0; i < v->count; ++i) room_result_free(&v->items[i]);
    free(v->items); *v = (RoomResultPage){0};
}

/**
 * @brief Giải phóng ngân hàng câu hỏi câu hỏi và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_question_free(BankQuestion *v)
{
    if (!v) return;
    content_document_free(&v->prompt); owned_string_free(&v->target_ref_id);
    if (v->options) for (size_t i = 0; i < v->option_count; ++i) content_document_free(&v->options[i].content);
    free(v->options); *v = (BankQuestion){0};
}
/**
 * @brief Giải phóng ngân hàng câu hỏi nhóm câu hỏi <code>detail</code> và các vùng nhớ thuộc
 *   đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_group_detail_free(BankGroupDetail *v)
{
    if (!v) return;
    content_document_free(&v->instructions); owned_string_free(&v->transcript);
    if (v->stimuli) for (size_t i = 0; i < v->stimulus_count; ++i) {
        owned_string_free(&v->stimuli[i].label); content_document_free(&v->stimuli[i].content);
    }
    if (v->questions) for (size_t i = 0; i < v->question_count; ++i) bank_question_free(&v->questions[i]);
    if (v->assets) for (size_t i = 0; i < v->asset_count; ++i) asset_metadata_free(&v->assets[i]);
    free(v->stimuli); free(v->questions); free(v->assets); *v = (BankGroupDetail){0};
}
/**
 * @brief Giải phóng ngân hàng câu hỏi nhóm câu hỏi trang dữ liệu và các vùng nhớ thuộc đối
 *   tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_group_page_free(BankGroupPage *v) { if (v) { free(v->items); *v = (BankGroupPage){0}; } }
/**
 * @brief Giải phóng ngân hàng câu hỏi <code>validation</code> và các vùng nhớ thuộc đối
 *   tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_validation_free(BankValidation *v)
{
    if (!v) return;
    if (v->items) for (size_t i = 0; i < v->count; ++i) {
        owned_string_free(&v->items[i].field); owned_string_free(&v->items[i].message);
    }
    free(v->items); *v = (BankValidation){0};
}
/**
 * @brief Giải phóng ngân hàng câu hỏi kiểu danh mục và các vùng nhớ thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_type_catalog_free(BankTypeCatalog *v) { if (v) { free(v->items); *v = (BankTypeCatalog){0}; } }
/**
 * @brief Giải phóng ngân hàng câu hỏi tệp media trang dữ liệu và các vùng nhớ thuộc đối
 *   tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_asset_page_free(BankAssetPage *v)
{
    if (!v) return;
    if (v->items) for (size_t i = 0; i < v->count; ++i) asset_metadata_free(&v->items[i]);
    free(v->items); *v = (BankAssetPage){0};
}
/**
 * @brief Giải phóng ngân hàng câu hỏi một đoạn dữ liệu media và các vùng nhớ thuộc đối tượng.
 * @param[in] v Giá trị <code>v</code> do bên gọi truyền vào.
 */
void bank_asset_chunk_free(BankAssetChunk *v)
{
    asset_chunk_data_free(v);
}
/**
 * @brief Giải phóng ngân hàng câu hỏi lượt tải tệp lên <code>state</code> và các vùng nhớ
 *   thuộc đối tượng.
 * @param[out] v Ô nhận <code>v</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_upload_state_free(BankUploadState *v) { if (v) { owned_string_free(&v->upload_id); *v = (BankUploadState){0}; } }
