/* T09.2.2–T09.2.5 - Đinh Văn Phạm Việt: quyền admin và transaction danh mục/đọc/ghi/trạng thái ngân hàng. */
#include "../bank_internal.h"
#include <stdlib.h>

/**
 * @brief Tạo StringView mượn từ OwnedString để dùng lại dữ liệu chuỗi đã đọc mà không cấp phát hoặc sao chép
 *   nội dung.
 * @param[in] text Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp.
 * @return Giá trị kiểu <code>StringView</code> tương ứng với kết quả xử lý.
 */
static StringView borrowed(const OwnedString *text)
{
    /* Bước 1: Lấy con trỏ và số byte từ OwnedString hiện tại. Trả StringView mượn dữ liệu; quyền sở hữu vẫn thuộc OwnedString gốc. */
    return (StringView){text->data,text->length};
}

/**
 * @brief So sánh vị trí của hai ngữ liệu để sắp xếp theo thứ tự tăng dần, tránh lấy hiệu hai số có thể gây
 *   tràn.
 * @param[in] first Giá trị <code>first</code> do bên gọi truyền vào.
 * @param[in] second Giá trị <code>second</code> do bên gọi truyền vào.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int stimulus_order(const void *first, const void *second)
{
    /* Bước 1: Đọc position của hai BankStimulusInput được bộ sắp xếp truyền vào. */
    int64_t a = ((const BankStimulusInput *)first)->position, b = ((const BankStimulusInput *)second)->position;
    /* Bước 2: Trả -1, 0 hoặc 1 theo quan hệ thứ tự, tránh lấy hiệu hai số int64. */
    return (a > b) - (a < b);
}

/**
 * @brief Giải phóng các mảng tạm của dữ liệu biên tập và đặt struct về rỗng; chuỗi, tài liệu mượn vẫn do dữ
 *   liệu nguồn sở hữu.
 * @param[out] edit Ô nhận <code>edit</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_entry_edit_free(BankEntryEdit *edit)
{
    /* Bước 1: Bỏ qua edit NULL, free các stimuli, câu hỏi và các options được edit sở hữu. */
    if (!edit) return;
    free(edit->stimuli); free(edit->question); free(edit->options);
    /* Bước 2: Đặt BankEntryEdit về 0 để xóa các con trỏ và trạng thái cũ. */
    *edit = (BankEntryEdit){0};
}

/**
 * @brief Chuyển chi tiết câu hỏi đã đọc thành dữ liệu nhập để biên tập, cấp các mảng tạm và đánh lại vị trí
 *   ngữ liệu liên tiếp theo thứ tự cũ.
 * @param[in] entry Giá trị câu hỏi do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
AppErrorCode bank_entry_prepare_edit(const BankEntryDetail *entry, BankEntryEdit *out, AppError *error)
{
    if (!entry || !out || out->stimuli || out->question || out->options || out->input.stimuli || out->input.question
        || !entry->question || (entry->stimulus_count && !entry->stimuli)
        || entry->stimulus_count > NQ_MAX_SAFE_INTEGER || entry->stimulus_count > SIZE_MAX / sizeof(BankStimulusInput))
        return bank_error(error, APP_INVALID_PAYLOAD);
    const BankQuestion *question = entry->question;
    if ((question->option_count && !question->options) || question->option_count > SIZE_MAX / sizeof(BankOptionInput))
        return bank_error(error, APP_INVALID_PAYLOAD);

    BankEntryEdit edit = {0};
    if (entry->stimulus_count) edit.stimuli = calloc(entry->stimulus_count, sizeof *edit.stimuli);
    edit.question = calloc(1, sizeof *edit.question);
    if (question->option_count) edit.options = calloc(question->option_count, sizeof *edit.options);
    AppErrorCode code = (entry->stimulus_count && !edit.stimuli) || !edit.question
        || (question->option_count && !edit.options) ? APP_INTERNAL_ERROR : APP_OK;
    /* Bước 2: chỉ chuẩn hóa stimuli.position, sau khi đã xác minh vị trí nguồn dương/duy nhất. */
    for (size_t i = 0; code == APP_OK && i < entry->stimulus_count; ++i) {
        const Stimulus *stimulus = &entry->stimuli[i];
        if (!bank_id(stimulus->position)) { code = APP_INVALID_PAYLOAD; break; }
        edit.stimuli[i] = (BankStimulusInput){stimulus->position,borrowed(&stimulus->label),borrowed(&stimulus->content.json)};
    }
    if (code == APP_OK && entry->stimulus_count) {
        qsort(edit.stimuli, entry->stimulus_count, sizeof *edit.stimuli, stimulus_order);
        for (size_t i = 1; i < entry->stimulus_count; ++i)
            /* Hai ngữ liệu trùng vị trí không có thứ tự duy nhất. Từ chối trước khi đánh số lại. */
            if (edit.stimuli[i-1].position == edit.stimuli[i].position) { code = APP_INVALID_PAYLOAD; break; }
        if (code == APP_OK)
            for (size_t i = 0; i < entry->stimulus_count; ++i) edit.stimuli[i].position = (int64_t)i + 1;
    }
    /* Giữ ID của node và vị trí lựa chọn khi chuyển document sang view mượn. */
    if (code == APP_OK) {
        *edit.question = (BankQuestionInput){.position=question->position,.topic_id=question->topic_id,
            .jlpt_level=question->jlpt_level,.question_type=question->question_type,.difficulty=question->difficulty,
            .prompt_json=borrowed(&question->prompt.json),.target_ref_id=borrowed(&question->target_ref_id),
            .correct_option_position=question->correct_option_position,.is_active=question->is_active,
            .options=edit.options,.option_count=question->option_count};
        for (size_t j = 0; j < question->option_count; ++j) {
            const QuestionOption *option = &question->options[j];
            edit.options[j] = (BankOptionInput){option->position,option->presentation,borrowed(&option->content.json)};
        }
    }
    edit.input = (BankEntryInput){.instructions_json=borrowed(&entry->instructions.json),.transcript=borrowed(&entry->transcript),
        .difficulty=entry->difficulty,.is_active=entry->is_active,.stimuli=edit.stimuli,.stimulus_count=entry->stimulus_count,
        .question=edit.question};
    /* Bước 4: chỉ bàn giao mảng hoàn chỉnh; mọi nhánh lỗi giữ output rỗng và không động vào nguồn. */
    /* Bản chỉnh sửa chưa hoàn chỉnh vẫn có thể sở hữu nhiều mảng đã cấp phát, phải giải phóng cùng lúc. */
    if (code == APP_OK) *out = edit;
    else bank_entry_edit_free(&edit);
    return bank_error(error, code);
}

/**
 * @brief Mở giao dịch đọc hoặc ghi và xác minh admin trước nghiệp vụ câu hỏi; giữ giao dịch mở khi thành
 *   công, rollback giao dịch vừa mở nếu xác thực lỗi.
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
    /* Bước 1: Kiểm tra services, DB, registry, context và thời gian. */
    if (!services || !services->db || !services->sessions || !context) return bank_error(error, APP_INVALID_STATE);
    if (now < 0 || now > NQ_MAX_SAFE_INTEGER) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 2: Mở giao dịch đọc/ghi theo cờ write, xác minh admin trong snapshot đó rồi dọn User tạm. */
    AppErrorCode code = write ? database_begin_immediate(services->db) : database_begin_read(services->db);
    /* BEGIN lỗi thì chưa sở hữu giao dịch, không được rollback công việc của bên gọi. */
    if (code != APP_OK) return bank_error(error, code);
    User user = {0};
    code = require_admin_tx(services, context, now, &user, error);
    user_free(&user);
    /* Nếu kiểm tra admin thất bại, kết thúc ngay giao dịch vừa mở để không giữ khóa DB. */
    /* Bước 3: Rollback khi xác thực lỗi; thành công giữ giao dịch mở cho nghiệp vụ tiếp theo. */
    if (code != APP_OK) database_rollback(services->db);
    return bank_error(error, code);
}

/**
 * @brief Kết thúc giao dịch câu hỏi: commit nếu nghiệp vụ thành công, rollback khi có lỗi hoặc commit thất
 *   bại và trả kết quả cuối cùng.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode finish(sqlite3 *db, AppErrorCode code, AppError *error)
{
    /* Bước 1: Commit khi nghiệp vụ trả APP_OK. */
    if (code == APP_OK) code = database_commit(db);
    /* COMMIT cũng có thể lỗi sau truy vấn thành công. Không chuyển kết quả ra ngoài khi đó. */
    /* Bước 2: Rollback khi còn lỗi hoặc commit thất bại, rồi cập nhật AppError và trả mã cuối. */
    if (code != APP_OK) database_rollback(db);
    return bank_error(error, code);
}

/**
 * @brief Xác minh admin và đọc trang chủ đề trong giao dịch riêng, kiểm tra kích thước phần dữ liệu rồi trả
 *   kết quả sau commit.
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
    /* Bước 1: Kiểm tra out, mở giao dịch đọc và xác minh admin. */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    /* Bước 2: Đọc trang chủ đề, kiểm tra kích thước payload rồi kết thúc giao dịch. */
    TopicPage result = {0};
    code = repo_bank_list_topics_tx(services->db, page, &result, error);
    if (code == APP_OK) code = bank_topics_payload_fits(&result);
    code = finish(services->db, code, error);
    /* Hủy trang đã đọc nếu bước kiểm tra kích thước hoặc kết thúc giao dịch không thành công. */
    /* Bước 3: Chỉ chuyển result sang out khi thành công; lỗi thì dọn TopicPage tạm. */
    if (code == APP_OK) *out = result;
    else topic_page_free(&result);
    return code;
}

/**
 * @brief Xác minh admin và đọc toàn bộ danh mục dạng câu cùng trình độ JLPT được phép trong giao dịch đọc
 *   riêng.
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
    /* Bước 1: Kiểm tra out, mở giao dịch đọc có quyền admin. */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    /* Bước 2: Đọc catalog rồi kết thúc giao dịch; thành công bàn giao dữ liệu, lỗi thì dọn catalog tạm. */
    BankTypeCatalog result = {0};
    code = repo_bank_get_type_catalog_tx(services->db, &result, error);
    code = finish(services->db, code, error);
    /* Không trả danh mục đọc từ giao dịch đã lỗi. Dọn các mảng cấp phát trong kết quả. */
    if (code == APP_OK) *out = result;
    else bank_type_catalog_free(&result);
    return code;
}

/**
 * @brief Xác minh admin rồi đọc trang câu hỏi theo bộ lọc trong một giao dịch đọc, chỉ chuyển kết quả cho
 *   handler sau commit thành công.
 *
 * @par Luồng Client → Server — listBankQuestions() → sendBankRequest() → BANK_LIST_QUESTIONS → handle_bank_list_questions() → service_bank_list_questions() → repo_bank_list_questions_tx() → repo_bank_get_question_readiness_tx()
 *
 * @param[in,out] services DB/registry mượn, không có transaction đang mở. @param context Key
 *   phiên hiện hành.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] filter Filter C đã chuẩn hóa pagination. @param now Unix giây kiểm tra phiên.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Trang thuộc bên gọi sau COMMIT; dùng bank_question_page_free. @param error Lỗi
 *   tĩnh.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK hoặc lỗi quyền/nhập/DB; lỗi không rollback transaction có sẵn của bên gọi.
 */
AppErrorCode service_bank_list_questions(ServiceContext *services, const RequestContext *context, const BankFilter *filter,
                             int64_t now, BankQuestionPage *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: xác minh phiên/role trong snapshot; repository không tự mở transaction. */
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankQuestionPage result = {0};
    code = repo_bank_list_questions_tx(services->db, filter, &result, error);
    code = finish(services->db, code, error);
    /* Bước 2: chỉ bàn giao kết quả sau COMMIT, lỗi luôn dọn DTO đọc dở. */
    /* Không để giao diện hiển thị một phần danh sách nếu truy vấn hay commit thất bại. */
    if (code == APP_OK) *out = result;
    else bank_question_page_free(&result);
    return code;
}

/**
 * @brief Xác minh admin rồi đọc đầy đủ chi tiết câu hỏi trong một giao dịch, cho phép trả cả transcript và
 *   đáp án đúng để biên tập.
 *
 * @par Luồng Client → Server — getBankQuestion() → sendBankRequest() → BANK_GET_QUESTION → handle_bank_get_question() → service_bank_get_question() → repo_bank_get_question_tx() → repo_bank_question_is_referenced_tx() → repo_bank_get_question_readiness_tx()
 *
 * @param[in,out] services DB/registry mượn, tự quản lý transaction. @param context Key phiên
 *   admin.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Câu hỏi thuộc bên gọi sau COMMIT; dùng bank_entry_detail_free. @param error Lỗi
 *   tĩnh.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK, QUESTION_NOT_FOUND, PAYLOAD_TOO_LARGE hoặc lỗi quyền/nhập/DB.
 */
AppErrorCode service_bank_get_question(ServiceContext *services, const RequestContext *context, int64_t id,
                           int64_t now, BankEntryDetail *out, AppError *error)
{
    /* Bước 1: Kiểm tra out và mở giao dịch đọc đã xác minh admin. */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    /* Bước 2: Load chi tiết câu hỏi theo ID, kết thúc giao dịch rồi bàn giao kết quả hoặc dọn dữ liệu tạm khi lỗi. */
    BankEntryDetail result = {0};
    code = repo_bank_get_question_tx(services->db, id, &result, error);
    code = finish(services->db, code, error);
    /* Khi lỗi, giải phóng cả câu hỏi, lựa chọn và media đã đọc vào câu hỏi tạm. */
    if (code == APP_OK) *out = result;
    else bank_entry_detail_free(&result);
    return code;
}

/**
 * @brief Điều phối tạo/sửa câu trong giao dịch ghi có quyền admin; tạo phiên bản và tắt bản cũ khi đã tham
 *   chiếu, kiểm tra readiness khi bật và kích thước đọc lại trước commit.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] update Chọn sửa câu hỏi; câu hỏi có tham chiếu được sao thành phiên bản mới.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK sau COMMIT; mọi lỗi rollback cả bản mới và cờ hoạt động bản cũ.
 */
static AppErrorCode write_question(ServiceContext *services, const RequestContext *context, bool update,
    int64_t id, const BankEntryInput *input, int64_t now, BankWriteResult *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: khóa ghi rồi kiểm tra quyền hiện tại; không đụng transaction caller nếu BEGIN lỗi. */
    AppErrorCode code = begin(services, context, now, true, error);
    if (code != APP_OK) return code;
    bool referenced = false;
    BankWriteResult result = {0};
    if (update) code = repo_bank_question_is_referenced_tx(services->db, id, &referenced, error);
    /* Bước 2: sửa tại chỗ hoặc tạo bản mới; không sửa nội dung câu hỏi đã được tham chiếu. */
    if (code == APP_OK && update && !referenced) {
        result.question_id = id;
        code = repo_bank_update_question_tx(services->db, id, input, error);
    } else if (code == APP_OK) {
        code = repo_bank_create_question_tx(services->db, input, &result.question_id, error);
        if (code == APP_OK && referenced) {
            code = repo_bank_set_question_active_tx(services->db, id, false, error);
            result.previous_question_id = (NullableInt){true,id}; result.created_version = true;
        }
    }
    /* Bước 3: bản bật phải đủ điều kiện kho; bản tắt vẫn phải thỏa CHECK/FK và đọc lại được. */
    BankEntryDetail detail = {0};
    if (code == APP_OK) code = repo_bank_get_question_tx(services->db, result.question_id, &detail, error);
    /* Bản đang bật phải dùng được ngay. Nếu không đạt, hoàn tác thay vì lưu một câu hỏi lỗi vào kho thi. */
    if (code == APP_OK && input->is_active && !detail.readiness.eligible_now) code = APP_INVALID_PAYLOAD;
    if (code == APP_OK) code = bank_entry_readback_fits(&detail);
    bank_entry_detail_free(&detail);
    /* Bước 4: FK hoãn được kiểm tra tại COMMIT. Chỉ lỗi FK là lỗi nhập, không giấu lỗi DB khác. */
    if (code == APP_OK) {
        code = database_commit(services->db);
        /* Khóa ngoại có thể chỉ được kiểm tra lúc commit. Phân biệt liên kết không hợp lệ với lỗi DB khác. */
        if (code != APP_OK && sqlite3_extended_errcode(services->db) == SQLITE_CONSTRAINT_FOREIGNKEY) code = APP_INVALID_PAYLOAD;
    }
    /* Một bước lỗi phải hủy cả thay đổi câu hỏi cũ và phiên bản mới, không trả ID chưa commit. */
    if (code != APP_OK) database_rollback(services->db);
    else *out = result;
    return bank_error(error, code);
}

/**
 * @brief Tạo mục câu hỏi mới bằng quyền admin qua luồng ghi nguyên tử, trả ID của mục mới sau khi toàn bộ dữ
 *   liệu được commit.
 *
 * @par Luồng Client → Server — createBankQuestion() → sendBankRequest() → BANK_CREATE_QUESTION → handle_bank_create_question() → service_bank_create_question() → repo_bank_create_question_tx() → repo_bank_get_question_tx()
 *
 * Hai hàm write_question() trong bank_handler.c và bank_service.c lần lượt đọc và ghi câu hỏi.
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
AppErrorCode service_bank_create_question(ServiceContext *services, const RequestContext *context, const BankEntryInput *input,
    int64_t now, BankWriteResult *out, AppError *error)
{
    /* Bước 1: Chọn chế độ tạo mới cho write_question bằng cờ false và ID=0. Chuyển input/context/thời gian cho helper điều phối giao dịch và trả BankWriteResult hoặc lỗi. */
    return write_question(services, context, false, 0, input, now, out, error);
}

/**
 * @brief Sửa mục câu hỏi bằng quyền admin; cập nhật mục chưa được tham chiếu hoặc tạo mục mới và tắt mục cũ
 *   trong cùng giao dịch khi đã được dùng.
 *
 * @par Luồng Client → Server — updateBankQuestion() → sendBankRequest() → BANK_UPDATE_QUESTION → handle_bank_update_question() → service_bank_update_question() → repo_bank_question_is_referenced_tx()
 *
 * Hai hàm write_question() trong bank_handler.c và bank_service.c lần lượt đọc và ghi câu hỏi.
 * Sửa tại chỗ → repo_bank_update_question_tx().
 * Đã được tham chiếu → repo_bank_create_question_tx() tạo phiên bản mới và service tắt bản cũ.
 * Cả hai nhánh đều đọc lại bằng repo_bank_get_question_tx().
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
AppErrorCode service_bank_update_question(ServiceContext *services, const RequestContext *context, int64_t id,
    const BankEntryInput *input, int64_t now, BankWriteResult *out, AppError *error)
{
    /* Bước 1: Chọn chế độ cập nhật cho write_question bằng cờ true và ID câu hỏi cần sửa. Chuyển input/context/thời gian cho helper xử lý phiên bản/giao dịch và trả kết quả hoặc lỗi. */
    return write_question(services, context, true, id, input, now, out, error);
}

/**
 * @brief Bật/tắt câu hỏi trong giao dịch ghi có quyền admin; khi bật phải đủ điều kiện ra đề và vừa phản hồi
 *   công khai, sau đó trả summary đã commit.
 *
 * @par Luồng Client → Server — setBankQuestionActive() → sendBankRequest() → BANK_SET_QUESTION_ACTIVE → handle_bank_set_question_active() → service_bank_set_question_active() → repo_bank_set_question_active_tx() → repo_bank_get_question_summary_tx() → repo_bank_get_question_readiness_tx()
 *
 * Khi bật câu hỏi, service còn gọi repo_bank_question_public_fits_tx() để kiểm tra kích thước.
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
AppErrorCode service_bank_set_question_active(ServiceContext *services, const RequestContext *context, int64_t id,
    bool active, int64_t now, BankQuestionSummary *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: khóa ghi và xác minh lại phiên/role admin trong transaction này. */
    AppErrorCode code = begin(services, context, now, true, error);
    if (code != APP_OK) return code;
    BankQuestionSummary result = {0};
    code = repo_bank_set_question_active_tx(services->db, id, active, error);
    /* Bước 2: đọc view sau khi đặt cờ, vì view loại câu hỏi tắt khỏi tập sẵn sàng. */
    if (code == APP_OK) code = repo_bank_get_question_summary_tx(services->db, id, &result, error);
    /* Nếu câu hỏi chưa đủ điều kiện hoặc không vừa frame đề, giao dịch phải khôi phục cờ kích hoạt cũ. */
    if (code == APP_OK && active && !result.readiness.eligible_now) code = APP_INVALID_PAYLOAD;
    /* Bước 3: câu hỏi bật phải vừa frame công khai; transcript lớn không bị tính vào payload thí sinh. */
    if (code == APP_OK && active) code = repo_bank_question_public_fits_tx(services->db, id, error);
    /* Bước 4: lỗi readiness/frame/DB/COMMIT rollback cả cờ; chỉ bàn giao summary đã commit. */
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    return code;
}
