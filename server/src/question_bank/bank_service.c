/* T09.2.2–T09.2.5 - Đinh Văn Phạm Việt: quyền admin và transaction danh mục/đọc/ghi/trạng thái ngân hàng. */
#include "bank_internal.h"
#include <stdlib.h>

/**
 * @brief Mượn chuỗi đã được DTO đọc sở hữu, không sao chép hoặc thay nội dung.
 * @param[in] text Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp.
 * @return Giá trị kiểu <code>StringView</code> tương ứng với kết quả xử lý.
 */
static StringView borrowed(const OwnedString *text)
{
    /*
     * Bước 1: Lấy con trỏ và số byte từ OwnedString hiện tại.
     * Bước 2: Trả StringView mượn dữ liệu; quyền sở hữu vẫn thuộc OwnedString gốc.
     */
    return (StringView){text->data,text->length};
}

/**
 * @brief So sánh vị trí không dùng phép trừ để tránh tràn số.
 * @param[in] first Giá trị <code>first</code> do bên gọi truyền vào.
 * @param[in] second Giá trị <code>second</code> do bên gọi truyền vào.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int stimulus_order(const void *first, const void *second)
{
    /*
     * Bước 1: Đọc position của hai BankStimulusInput được bộ sắp xếp truyền vào.
     * Bước 2: Trả -1, 0 hoặc 1 theo quan hệ thứ tự, tránh lấy hiệu hai số int64.
     */
    int64_t a = ((const BankStimulusInput *)first)->position, b = ((const BankStimulusInput *)second)->position;
    return (a > b) - (a < b);
}

/**
 * @brief Chỉ dọn mảng đã cấp; chuỗi và document vẫn thuộc DTO nguồn.
 * @param[out] edit Ô nhận <code>edit</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_group_edit_free(BankGroupEdit *edit)
{
    /*
     * Bước 1: Bỏ qua edit NULL, free các mảng stimuli, questions và options được edit sở hữu.
     * Bước 2: Đặt BankGroupEdit về 0 để xóa các con trỏ và trạng thái cũ.
     */
    if (!edit) return;
    free(edit->stimuli); free(edit->questions); free(edit->options);
    *edit = (BankGroupEdit){0};
}

/**
 * @brief Chuẩn bị input biên tập từ DTO đọc, xem ownership đầy đủ tại question_bank.h.
 * @param[in] group Giá trị nhóm câu hỏi do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
AppErrorCode bank_group_prepare_edit(const BankGroupDetail *group, BankGroupEdit *out, AppError *error)
{
    /* Kiểm tra kích thước các mảng trước khi nhân với kích thước từng phần tử để tránh tràn số. */
    if (!group || !out || out->stimuli || out->questions || out->options || out->input.stimuli || out->input.questions
        || (group->stimulus_count && !group->stimuli) || (group->question_count && !group->questions)
        || group->stimulus_count > NQ_MAX_SAFE_INTEGER || group->stimulus_count > SIZE_MAX / sizeof(BankStimulusInput)
        || group->question_count > SIZE_MAX / sizeof(BankQuestionInput)) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: đếm options trước khi cấp phát; không sửa DTO nguồn hoặc DB. */
    size_t option_count = 0;
    for (size_t i = 0; i < group->question_count; ++i) {
        const BankQuestion *question = &group->questions[i];
        if ((question->option_count && !question->options)
            || question->option_count > SIZE_MAX / sizeof(BankOptionInput) - option_count)
            return bank_error(error, APP_INVALID_PAYLOAD);
        option_count += question->option_count;
    }
    BankGroupEdit edit = {0};
    if (group->stimulus_count) edit.stimuli = calloc(group->stimulus_count, sizeof *edit.stimuli);
    if (group->question_count) edit.questions = calloc(group->question_count, sizeof *edit.questions);
    if (option_count) edit.options = calloc(option_count, sizeof *edit.options);
    AppErrorCode code = (group->stimulus_count && !edit.stimuli) || (group->question_count && !edit.questions)
        || (option_count && !edit.options) ? APP_INTERNAL_ERROR : APP_OK;
    /* Bước 2: chỉ chuẩn hóa stimuli.position, sau khi đã xác minh vị trí nguồn dương/duy nhất. */
    for (size_t i = 0; code == APP_OK && i < group->stimulus_count; ++i) {
        const Stimulus *stimulus = &group->stimuli[i];
        if (!bank_id(stimulus->position)) { code = APP_INVALID_PAYLOAD; break; }
        edit.stimuli[i] = (BankStimulusInput){stimulus->position,borrowed(&stimulus->label),borrowed(&stimulus->content.json)};
    }
    if (code == APP_OK && group->stimulus_count) {
        qsort(edit.stimuli, group->stimulus_count, sizeof *edit.stimuli, stimulus_order);
        for (size_t i = 1; i < group->stimulus_count; ++i)
            /* Hai ngữ liệu trùng vị trí không có thứ tự duy nhất. Từ chối trước khi đánh số lại. */
            if (edit.stimuli[i-1].position == edit.stimuli[i].position) { code = APP_INVALID_PAYLOAD; break; }
        if (code == APP_OK)
            for (size_t i = 0; i < group->stimulus_count; ++i) edit.stimuli[i].position = (int64_t)i + 1;
    }
    /* Bước 3: giữ nguyên thứ tự câu/options, thuộc tính và ID node/target trong các view mượn. */
    size_t offset = 0;
    for (size_t i = 0; code == APP_OK && i < group->question_count; ++i) {
        const BankQuestion *question = &group->questions[i];
        edit.questions[i] = (BankQuestionInput){.position=question->position,.topic_id=question->topic_id,
            .jlpt_level=question->jlpt_level,.question_type=question->question_type,.difficulty=question->difficulty,
            .prompt_json=borrowed(&question->prompt.json),.target_ref_id=borrowed(&question->target_ref_id),
            .correct_option_position=question->correct_option_position,.is_active=question->is_active,
            .options=question->option_count ? edit.options + offset : NULL,.option_count=question->option_count};
        for (size_t j = 0; j < question->option_count; ++j) {
            const QuestionOption *option = &question->options[j];
            edit.options[offset++] = (BankOptionInput){option->position,option->presentation,borrowed(&option->content.json)};
        }
    }
    edit.input = (BankGroupInput){.instructions_json=borrowed(&group->instructions.json),.transcript=borrowed(&group->transcript),
        .difficulty=group->difficulty,.is_active=group->is_active,.stimuli=edit.stimuli,.stimulus_count=group->stimulus_count,
        .questions=edit.questions,.question_count=group->question_count};
    /* Bước 4: chỉ bàn giao mảng hoàn chỉnh; mọi nhánh lỗi giữ output rỗng và không động vào nguồn. */
    /* Bản chỉnh sửa chưa hoàn chỉnh vẫn có thể sở hữu nhiều mảng đã cấp phát, phải giải phóng cùng lúc. */
    if (code == APP_OK) *out = edit;
    else bank_group_edit_free(&edit);
    return bank_error(error, code);
}

/**
 * @brief Chỉ rollback transaction do dịch vụ này đã mở; không phá transaction bên gọi.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] write Giá trị ghi do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode begin(ServiceContext *services, const RequestContext *context, int64_t now, bool write, AppError *error)
{
    /*
     * Bước 1: Kiểm tra services, DB, registry, context và thời gian; chọn giao dịch đọc hoặc ghi.
     * Bước 2: Mở giao dịch rồi xác minh role admin trong snapshot đó và dọn User tạm.
     * Bước 3: Nếu xác thực lỗi thì rollback; thành công giữ giao dịch mở cho nghiệp vụ tiếp theo.
     */
    if (!services || !services->db || !services->sessions || !context) return bank_error(error, APP_INVALID_STATE);
    if (now < 0 || now > NQ_MAX_SAFE_INTEGER) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = write ? database_begin_immediate(services->db) : database_begin_read(services->db);
    /* BEGIN lỗi thì chưa sở hữu giao dịch, không được rollback công việc của bên gọi. */
    if (code != APP_OK) return bank_error(error, code);
    User user = {0};
    code = require_admin_tx(services, context, now, &user, error);
    user_free(&user);
    /* Nếu kiểm tra admin thất bại, kết thúc ngay giao dịch vừa mở để không giữ khóa DB. */
    if (code != APP_OK) database_rollback(services->db);
    return bank_error(error, code);
}

/**
 * @brief COMMIT chỉ khi nghiệp vụ thành công; COMMIT lỗi vẫn phải dọn transaction.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode finish(sqlite3 *db, AppErrorCode code, AppError *error)
{
    /*
     * Bước 1: Commit khi nghiệp vụ trả APP_OK.
     * Bước 2: Rollback khi còn lỗi hoặc commit thất bại, rồi cập nhật AppError và trả mã cuối.
     */
    if (code == APP_OK) code = database_commit(db);
    /* COMMIT cũng có thể lỗi sau truy vấn thành công. Không chuyển kết quả ra ngoài khi đó. */
    if (code != APP_OK) database_rollback(db);
    return bank_error(error, code);
}

/**
 * @brief Tự mở transaction đọc, xác minh admin và chặn payload trang vượt trần V1. Handler
 *   kiểm tra toàn response bằng codec theo envelope thực tế của request.
 *
 * @par Luồng Client → Server — listBankTopics() → sendBankRequest() → BANK_LIST_TOPICS → handle_bank_list_topics() → service_bank_list_topics() → repo_bank_list_topics_tx()
 *
 * @param[in,out] services DB/registry mượn; không có transaction bên gọi đang mở.
 * @param[in] context Key kết nối; không lấy quyền từ payload hoặc cache role.
 * @param[in] page Trang đã chuẩn hóa.
 * @param[in] now Unix giây dùng kiểm tra hạn phiên.
 * @param[out] out DTO thuộc bên gọi sau commit; giải phóng bằng topic_page_free.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi quyền/payload/DB/kích thước.
 */
AppErrorCode service_bank_list_topics(ServiceContext *services, const RequestContext *context, const Pagination *page,
                             int64_t now, TopicPage *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra out, mở giao dịch đọc và xác minh admin.
     * Bước 2: Đọc trang chủ đề, kiểm tra kích thước payload rồi kết thúc giao dịch.
     * Bước 3: Chỉ chuyển result sang out khi thành công; lỗi thì dọn TopicPage tạm.
     */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    TopicPage result = {0};
    code = repo_bank_list_topics_tx(services->db, page, &result, error);
    if (code == APP_OK) code = bank_topics_payload_fits(&result);
    code = finish(services->db, code, error);
    /* Hủy trang đã đọc nếu bước kiểm tra kích thước hoặc kết thúc giao dịch không thành công. */
    if (code == APP_OK) *out = result;
    else topic_page_free(&result);
    return code;
}

/**
 * @brief Tự mở transaction đọc, xác minh admin rồi lấy toàn bộ catalog dạng/cấp JLPT.
 *
 * @par Luồng Client → Server — getBankTypeCatalog() → sendBankRequest() → BANK_GET_TYPE_CATALOG → handle_bank_get_type_catalog() → service_bank_get_type_catalog() → repo_bank_get_type_catalog_tx()
 *
 * @param[in,out] services DB/registry mượn, không có transaction đang mở.
 * @param[in] context Key phiên admin; role đọc lại từ DB.
 * @param[in] now Unix giây kiểm tra hạn/thu hồi phiên.
 * @param[out] out Catalog thuộc bên gọi; dùng bank_type_catalog_free.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi quyền/trạng thái/DB.
 */
AppErrorCode service_bank_get_type_catalog(ServiceContext *services, const RequestContext *context, int64_t now,
                                 BankTypeCatalog *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra out, mở giao dịch đọc có quyền admin.
     * Bước 2: Đọc catalog rồi kết thúc giao dịch; thành công bàn giao dữ liệu, lỗi thì dọn catalog
     * tạm.
     */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankTypeCatalog result = {0};
    code = repo_bank_get_type_catalog_tx(services->db, &result, error);
    code = finish(services->db, code, error);
    /* Không trả danh mục đọc từ giao dịch đã lỗi. Dọn các mảng cấp phát trong kết quả. */
    if (code == APP_OK) *out = result;
    else bank_type_catalog_free(&result);
    return code;
}

/**
 * @brief Mở snapshot đọc và xác minh admin hiện tại trước khi lấy danh sách nhóm.
 *
 * @par Luồng Client → Server — listBankGroups() → sendBankRequest() → BANK_LIST_GROUPS → handle_bank_list_groups() → service_bank_list_groups() → repo_bank_list_groups_tx() → repo_bank_get_group_readiness_tx()
 *
 * @param[in,out] services DB/registry mượn, không có transaction đang mở. @param context Key
 *   phiên hiện hành.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] filter Filter C đã chuẩn hóa pagination. @param now Unix giây kiểm tra phiên.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Trang thuộc bên gọi sau COMMIT; dùng bank_group_page_free. @param error Lỗi
 *   tĩnh.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK hoặc lỗi quyền/nhập/DB; lỗi không rollback transaction có sẵn của bên gọi.
 */
AppErrorCode service_bank_list_groups(ServiceContext *services, const RequestContext *context, const BankFilter *filter,
                             int64_t now, BankGroupPage *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: xác minh phiên/role trong snapshot; repository không tự mở transaction. */
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankGroupPage result = {0};
    code = repo_bank_list_groups_tx(services->db, filter, &result, error);
    code = finish(services->db, code, error);
    /* Bước 2: chỉ bàn giao kết quả sau COMMIT, lỗi luôn dọn DTO đọc dở. */
    /* Không để giao diện hiển thị một phần danh sách nếu truy vấn hay commit thất bại. */
    if (code == APP_OK) *out = result;
    else bank_group_page_free(&result);
    return code;
}

/**
 * @brief Mở snapshot đọc đầy đủ nhóm dành cho admin, gồm transcript và đáp án đúng.
 *
 * @par Luồng Client → Server — getBankGroup() → sendBankRequest() → BANK_GET_GROUP → handle_bank_get_group() → service_bank_get_group() → repo_bank_get_group_tx() → repo_bank_group_is_referenced_tx() → repo_bank_get_group_readiness_tx()
 *
 * @param[in,out] services DB/registry mượn, tự quản lý transaction. @param context Key phiên
 *   admin.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Nhóm thuộc bên gọi sau COMMIT; dùng bank_group_detail_free. @param error Lỗi
 *   tĩnh.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK, QUESTION_NOT_FOUND, PAYLOAD_TOO_LARGE hoặc lỗi quyền/nhập/DB.
 */
AppErrorCode service_bank_get_group(ServiceContext *services, const RequestContext *context, int64_t id,
                           int64_t now, BankGroupDetail *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra out và mở giao dịch đọc đã xác minh admin.
     * Bước 2: Load chi tiết nhóm theo ID, kết thúc giao dịch rồi bàn giao kết quả hoặc dọn dữ liệu tạm
     * khi lỗi.
     */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankGroupDetail result = {0};
    code = repo_bank_get_group_tx(services->db, id, &result, error);
    code = finish(services->db, code, error);
    /* Khi lỗi, giải phóng cả câu hỏi, lựa chọn và media đã đọc vào nhóm tạm. */
    if (code == APP_OK) *out = result;
    else bank_group_detail_free(&result);
    return code;
}

/**
 * @brief Ghi aggregate với một transaction; không sửa bài làm, snapshot hoặc phát event.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] update Chọn sửa nhóm; nhóm có tham chiếu được sao thành phiên bản mới.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK sau COMMIT; mọi lỗi rollback cả bản mới và cờ hoạt động bản cũ.
 */
static AppErrorCode write_group(ServiceContext *services, const RequestContext *context, bool update,
    int64_t id, const BankGroupInput *input, int64_t now, BankWriteResult *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: khóa ghi rồi kiểm tra quyền hiện tại; không đụng transaction caller nếu BEGIN lỗi. */
    AppErrorCode code = begin(services, context, now, true, error);
    if (code != APP_OK) return code;
    bool referenced = false;
    BankValidation issues = {0};
    BankWriteResult result = {0};
    if (update) code = repo_bank_group_is_referenced_tx(services->db, id, &referenced, error);
    if (code == APP_OK) code = bank_group_validate_links_tx(services->db, input, &issues, error);
    bank_validation_free(&issues);
    /* Bước 2: sửa tại chỗ hoặc tạo bản mới; không sửa nội dung nhóm đã được tham chiếu. */
    if (code == APP_OK && update && !referenced) {
        result.group_id = id;
        code = repo_bank_update_group_metadata_tx(services->db, id, input, error);
        if (code == APP_OK) code = repo_bank_update_group_replace_children_tx(services->db, id, input, error);
    } else if (code == APP_OK) {
        code = repo_bank_create_group_tx(services->db, input, &result.group_id, error);
        if (code == APP_OK && referenced) {
            sqlite3_stmt *stmt = NULL;
            int rc = sqlite3_prepare_v2(services->db, "UPDATE question_groups SET is_active=0 WHERE id=?1", -1, &stmt, NULL);
            if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
            if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
            code = rc == SQLITE_DONE ? APP_OK : database_sqlite_error_code(rc);
            sqlite3_finalize(stmt);
            result.previous_group_id = (NullableInt){true,id}; result.created_version = true;
        }
    }
    /* Bước 3: bản bật phải đủ điều kiện kho; bản tắt vẫn phải thỏa CHECK/FK và đọc lại được. */
    BankGroupDetail detail = {0};
    if (code == APP_OK) code = repo_bank_get_group_tx(services->db, result.group_id, &detail, error);
    /* Bản đang bật phải dùng được ngay. Nếu không đạt, hoàn tác thay vì lưu một nhóm lỗi vào kho thi. */
    if (code == APP_OK && input->is_active && !detail.readiness.eligible_now) code = APP_INVALID_PAYLOAD;
    if (code == APP_OK) code = bank_group_readback_fits(&detail);
    bank_group_detail_free(&detail);
    /* Bước 4: FK hoãn được kiểm tra tại COMMIT. Chỉ lỗi FK là lỗi nhập, không giấu lỗi DB khác. */
    if (code == APP_OK) {
        code = database_commit(services->db);
        /* Khóa ngoại có thể chỉ được kiểm tra lúc commit. Phân biệt liên kết không hợp lệ với lỗi DB khác. */
        if (code != APP_OK && sqlite3_extended_errcode(services->db) == SQLITE_CONSTRAINT_FOREIGNKEY) code = APP_INVALID_PAYLOAD;
    }
    /* Một bước lỗi phải hủy cả thay đổi nhóm cũ và phiên bản mới, không trả ID chưa commit. */
    if (code != APP_OK) database_rollback(services->db);
    else *out = result;
    return bank_error(error, code);
}

/**
 * @brief Tạo nhóm admin nguyên tử, trả BankWriteResult sau COMMIT; contract đầy đủ ở
 *   question_bank.h.
 *
 * @par Luồng Client → Server — createBankGroup() → sendBankRequest() → BANK_CREATE_GROUP → handle_bank_create_group() → service_bank_create_group() → repo_bank_create_group_tx() → repo_bank_get_group_tx()
 *
 * Hai hàm write_group() trong bank_handler.c và bank_service.c lần lượt đọc và ghi nhóm.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode service_bank_create_group(ServiceContext *services, const RequestContext *context, const BankGroupInput *input,
    int64_t now, BankWriteResult *out, AppError *error)
{
    /*
     * Bước 1: Chọn chế độ tạo mới cho write_group bằng cờ false và ID=0.
     * Bước 2: Chuyển input/context/thời gian cho helper điều phối giao dịch và trả BankWriteResult
     * hoặc lỗi.
     */
    return write_group(services, context, false, 0, input, now, out, error);
}

/**
 * @brief Sửa hoặc tạo phiên bản mới trong cùng transaction, bảo toàn mọi snapshot/bài làm
 *   hiện có.
 *
 * @par Luồng Client → Server — updateBankGroup() → sendBankRequest() → BANK_UPDATE_GROUP → handle_bank_update_group() → service_bank_update_group() → repo_bank_group_is_referenced_tx()
 *
 * Hai hàm write_group() trong bank_handler.c và bank_service.c lần lượt đọc và ghi nhóm.
 * Sửa tại chỗ → repo_bank_update_group_metadata_tx() → repo_bank_update_group_replace_children_tx().
 * Đã được tham chiếu → repo_bank_create_group_tx() tạo phiên bản mới và service tắt bản cũ.
 * Cả hai nhánh đều đọc lại bằng repo_bank_get_group_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode service_bank_update_group(ServiceContext *services, const RequestContext *context, int64_t id,
    const BankGroupInput *input, int64_t now, BankWriteResult *out, AppError *error)
{
    /*
     * Bước 1: Chọn chế độ cập nhật cho write_group bằng cờ true và ID nhóm cần sửa.
     * Bước 2: Chuyển input/context/thời gian cho helper xử lý phiên bản/giao dịch và trả kết quả hoặc
     * lỗi.
     */
    return write_group(services, context, true, id, input, now, out, error);
}

/**
 * @brief Bật/tắt nhóm nguyên tử và trả summary sau COMMIT; contract đầy đủ tại
 *   question_bank.h.
 *
 * @par Luồng Client → Server — setBankGroupActive() → sendBankRequest() → BANK_SET_GROUP_ACTIVE → handle_bank_set_group_active() → service_bank_set_group_active() → repo_bank_set_group_active_tx() → repo_bank_get_group_summary_tx() → repo_bank_get_group_readiness_tx()
 *
 * Khi bật nhóm, service còn gọi repo_bank_group_public_fits_tx() để kiểm tra kích thước.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] active Giá trị đang hoạt động do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_bank_set_group_active(ServiceContext *services, const RequestContext *context, int64_t id,
    bool active, int64_t now, BankGroupSummary *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: khóa ghi và xác minh lại phiên/role admin trong transaction này. */
    AppErrorCode code = begin(services, context, now, true, error);
    if (code != APP_OK) return code;
    BankGroupSummary result = {0};
    code = repo_bank_set_group_active_tx(services->db, id, active, error);
    /* Bước 2: đọc view sau khi đặt cờ, vì view loại nhóm tắt khỏi tập sẵn sàng. */
    if (code == APP_OK) code = repo_bank_get_group_summary_tx(services->db, id, &result, error);
    /* Nếu nhóm chưa đủ điều kiện hoặc không vừa frame đề, giao dịch phải khôi phục cờ kích hoạt cũ. */
    if (code == APP_OK && active && !result.readiness.eligible_now) code = APP_INVALID_PAYLOAD;
    /* Bước 3: nhóm bật phải vừa frame công khai; transcript lớn không bị tính vào payload thí sinh. */
    if (code == APP_OK && active) code = repo_bank_group_public_fits_tx(services->db, id, error);
    /* Bước 4: lỗi readiness/frame/DB/COMMIT rollback cả cờ; chỉ bàn giao summary đã commit. */
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    return code;
}
