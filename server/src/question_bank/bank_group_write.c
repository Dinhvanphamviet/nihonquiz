/* T09.2.4 - Đinh Văn Phạm Việt: ghi aggregate nhóm trên schema v6, transaction thuộc caller. */
#include "bank_internal.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief Ánh xạ ràng buộc dữ liệu; lỗi DB khác giữ nguyên, không lộ SQL.
 * @param[in] rc Mã trạng thái do SQLite hoặc thao tác ngay trước đó trả về.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode write_result(int rc)
{
    /*
     * Bước 1: Coi SQLITE_DONE và SQLITE_OK là thao tác thành công.
     * Bước 2: Đổi lỗi constraint thành APP_INVALID_PAYLOAD; lỗi SQLite khác dùng bộ ánh xạ DB chung.
     */
    if (rc == SQLITE_DONE || rc == SQLITE_OK) return APP_OK;
    /* Vi phạm ràng buộc khi ghi là lỗi dữ liệu. Những lỗi SQLite khác cần được phân loại riêng. */
    return (rc & 0xff) == SQLITE_CONSTRAINT ? APP_INVALID_PAYLOAD : database_sqlite_error_code(rc);
}

/**
 * @brief Bind view nullable, giữ khác biệt NULL/chuỗi rỗng và giới hạn độ dài bằng API
 *   text64.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] index Giá trị <code>index</code> do bên gọi truyền vào.
 * @param[in] text Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @return Mã SQLite từ thao tác cuối; bên gọi dùng mã đó để quyết định tiếp tục, thử lại hoặc
 *   báo lỗi.
 */
static int bind_view(sqlite3_stmt *stmt, int index, StringView text)
{
    /*
     * Bước 1: Nếu data NULL, bind SQL NULL khi length=0, còn length khác 0 thì báo SQLITE_MISMATCH.
     * Bước 2: Nếu có data, bind đúng số byte UTF-8 với SQLITE_TRANSIENT để SQLite sao chép dữ liệu.
     */
    /* Con trỏ rỗng chỉ biểu diễn NULL khi độ dài cũng bằng 0, tránh bỏ mất nội dung được khai báo. */
    if (!text.data) return text.length ? SQLITE_MISMATCH : sqlite3_bind_null(stmt, index);
    return sqlite3_bind_text64(stmt, index, text.data, text.length, SQLITE_TRANSIENT, SQLITE_UTF8);
}

/**
 * @brief Chỉ lưu trường node V1 đã biết, tránh để json_tree coi object mở rộng là node nội
 *   dung.
 * @param[in] nodes Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *storage_nodes(const json_t *nodes)
{
    json_t *items = json_array();
    if (!items) return NULL;
    size_t i; json_t *node;
    json_array_foreach(nodes, i, node) {
        /* Bước 1: chọn các thuộc tính V1 theo type, giữ nguyên dữ liệu trình bày đã biết. */
        const char *type = json_string_value(json_object_get(node, "type"));
        const char *keys[] = {"type", NULL, NULL, NULL, NULL};
        if (!strcmp(type, "text")) keys[1] = "text";
        else if (!strcmp(type, "marked_text")) { keys[1] = "id"; keys[2] = "text"; keys[3] = "label"; keys[4] = "underline"; }
        else if (!strcmp(type, "blank") || !strcmp(type, "star")) { keys[1] = "id"; keys[2] = "label"; }
        else if (!strcmp(type, "ruby")) { keys[1] = "base"; keys[2] = "reading"; }
        else if (!strcmp(type, "image") || !strcmp(type, "audio")) {
            keys[1] = "asset_version_id"; if (!strcmp(type, "image")) keys[2] = "alt";
        }
        json_t *copy = json_object();
        if (!copy) { json_decref(items); return NULL; }
        bool failed = false;
        for (size_t key = 0; key < sizeof keys / sizeof *keys; ++key) {
            const json_t *value = keys[key] ? json_object_get(node, keys[key]) : NULL;
            if (value && json_object_set(copy, keys[key], (json_t *)value)) failed = true;
        }
        /* Bước 2: chuẩn hóa children đệ quy, giữ thứ tự mảng; dọn cả nhánh nếu cấp phát lỗi. */
        if (!strcmp(type, "paragraph") || !strcmp(type, "table") || !strcmp(type, "table_row") || !strcmp(type, "table_cell"))
            if (json_object_set_new(copy, "children", storage_nodes(json_object_get(node, "children")))) failed = true;
        /* Dọn cả nút đang sao chép và các nút trước nếu dựng cây con lỗi. */
        if (failed) { json_decref(copy); json_decref(items); return NULL; }
        if (json_array_append_new(items, copy)) { json_decref(items); return NULL; }
    }
    return items;
}

/**
 * @brief Chuẩn hóa document JSON trước ghi; statement sao chép byte và không giữ cây JSON.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] index Giá trị <code>index</code> do bên gọi truyền vào.
 * @param[in] text Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] keep_explanation Giá trị <code>keep</code> <code>explanation</code> do bên gọi
 *   truyền vào.
 * @return Mã SQLite từ thao tác cuối; bên gọi dùng mã đó để quyết định tiếp tục, thử lại hoặc
 *   báo lỗi.
 */
static int bind_document(sqlite3_stmt *stmt, int index, StringView text, bool keep_explanation)
{
    /* Bước 1: Đọc và kiểm tra nội dung đầu vào trước khi dùng các trường của bản tin. Đưa số byte
     * nội dung cho Jansson; dữ liệu JSON đọc từ mạng có thể không có ký tự kết thúc chuỗi.
     */
    json_t *root = text.data ? json_loadb(text.data, text.length, JSON_REJECT_DUPLICATES, NULL) : NULL;
    json_t *stored = root ? json_pack("{s:o}", "blocks", storage_nodes(json_object_get(root, "blocks"))) : NULL;
    json_t *explanation = json_object_get(root, "explanation");
    if (stored && keep_explanation && json_is_string(explanation) &&
        json_object_set(stored, "explanation", explanation)) {
        json_decref(stored);
        stored = NULL;
    }
    char *bytes = stored ? json_dumps(stored, JSON_COMPACT) : NULL;
    json_decref(stored); json_decref(root);
    /* Không bind tài liệu chưa mã hóa được để tránh lưu một giá trị rỗng thay cho JSON. */
    if (!bytes) return SQLITE_MISMATCH;
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    int rc = sqlite3_bind_text(stmt, index, bytes, -1, SQLITE_TRANSIENT);
    free(bytes); return rc;
}

/**
 * @brief Ghi metadata nhóm mới hoặc cũ; không mở/đóng transaction bên gọi.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] new_id Ô nhận <code>new</code> ID do hàm tính từ dữ liệu đầu vào.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode metadata(sqlite3 *db, int64_t id, const BankGroupInput *input, int64_t *new_id)
{
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, new_id
        ? "INSERT INTO question_groups(instructions_json,transcript,difficulty,is_active) VALUES(?1,?2,?3,?4)"
        : "UPDATE question_groups SET instructions_json=?1,transcript=?2,difficulty=?3,is_active=?4 WHERE id=?5", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = bind_document(stmt, 1, input->instructions_json, false);
    if (rc == SQLITE_OK) rc = bind_view(stmt, 2, input->transcript);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = input->difficulty.has_value ? sqlite3_bind_int64(stmt, 3, input->difficulty.value) : sqlite3_bind_null(stmt, 3);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 4, input->is_active);
    if (rc == SQLITE_OK && !new_id) rc = sqlite3_bind_int64(stmt, 5, id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = write_result(rc);
    if (code == APP_OK && new_id) {
        int64_t inserted = sqlite3_last_insert_rowid(db);
        /* Không dùng ID vừa tạo làm khóa ngoại khi nó nằm ngoài miền ID của giao thức. */
        if (!bank_id(inserted)) code = APP_INVALID_PAYLOAD;
        else *new_id = inserted;
    }
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt); return code;
}

/**
 * @brief Chèn ngữ liệu; sử dụng position từ input thay vì thứ tự mảng gửi lên.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode insert_stimuli(sqlite3 *db, int64_t id, const BankGroupInput *input)
{
    /*
     * Bước 1: Prepare INSERT stimulus dùng lại cho mọi phần tử của input.
     * Bước 2: Bind group_id, position, label, document rồi step; reset statement sau mỗi dòng thành
     * công.
     * Bước 3: Dừng ở lỗi đầu tiên, finalize statement và ánh xạ mã ghi DB qua write_result.
     */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "INSERT INTO stimuli(group_id,position,label,content_json) VALUES(?1,?2,?3,?4)", -1, &stmt, NULL);
    for (size_t i = 0; rc == SQLITE_OK && i < input->stimulus_count; ++i) {
        const BankStimulusInput *s = &input->stimuli[i];
        rc = sqlite3_bind_int64(stmt, 1, id);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, s->position);
        if (rc == SQLITE_OK) rc = bind_view(stmt, 3, s->label);
        if (rc == SQLITE_OK) rc = bind_document(stmt, 4, s->content_json, false);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) rc = sqlite3_reset(stmt);
    }
    sqlite3_finalize(stmt); return write_result(rc);
}

/**
 * @brief Chèn một câu trước options; FK đáp án đúng được hoãn đến COMMIT của bên gọi.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] q Giá trị <code>q</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode insert_question(sqlite3 *db, int64_t id, const BankQuestionInput *q)
{
    /* Bước 1: chèn câu để DB cấp ID, dù lựa chọn đúng chưa được thêm ở thời điểm này. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "INSERT INTO questions(group_id,position,topic_id,jlpt_level,question_type,difficulty,"
        "prompt_json,target_ref_id,correct_option_position,is_active) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, q->position);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, q->topic_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 4, bank_levels[q->jlpt_level], -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 5, question_type_string(q->question_type), -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 6, q->difficulty);
    if (rc == SQLITE_OK) rc = bind_document(stmt, 7, q->prompt_json, true);
    if (rc == SQLITE_OK) rc = bind_view(stmt, 8, q->target_ref_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 9, q->correct_option_position);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 10, q->is_active);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    int64_t question_id = sqlite3_last_insert_rowid(db);
    sqlite3_finalize(stmt); stmt = NULL;
    /* Không chèn lựa chọn nếu INSERT câu hỏi lỗi hoặc ID mới không hợp lệ. */
    if (rc != SQLITE_DONE) return write_result(rc);
    if (!bank_id(question_id)) return APP_INVALID_PAYLOAD;
    /* Bước 2: bind options vào ID vừa cấp; chỉ trả thành công khi mọi lựa chọn đã ghi xong. */
    rc = sqlite3_prepare_v2(db, "INSERT INTO question_options(question_id,position,presentation,content_json) VALUES(?1,?2,?3,?4)", -1, &stmt, NULL);
    for (size_t i = 0; rc == SQLITE_OK && i < q->option_count; ++i) {
        const BankOptionInput *o = &q->options[i];
        rc = sqlite3_bind_int64(stmt, 1, question_id);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, o->position);
        if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 3, o->presentation == OPTION_CONTENT ? "content" : "number_only", -1, SQLITE_STATIC);
        if (rc == SQLITE_OK) rc = o->presentation == OPTION_CONTENT ? bind_document(stmt, 4, o->content_json, false) : sqlite3_bind_null(stmt, 4);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) rc = sqlite3_reset(stmt);
    }
    sqlite3_finalize(stmt); return write_result(rc);
}

/**
 * @brief Ghi mọi thành phần con; lỗi không tự rollback để bên gọi quyết định toàn bộ
 *   aggregate.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode insert_children(sqlite3 *db, int64_t id, const BankGroupInput *input)
{
    /*
     * Bước 1: Ghi toàn bộ stimuli của nhóm trước.
     * Bước 2: Nếu chưa lỗi, lần lượt insert_question cho từng câu; trả mã lỗi đầu tiên hoặc APP_OK.
     */
    AppErrorCode code = insert_stimuli(db, id, input);
    for (size_t i = 0; code == APP_OK && i < input->question_count; ++i) code = insert_question(db, id, &input->questions[i]);
    return code;
}

/**
 * @brief Chèn aggregate và bàn giao ID chưa commit; lỗi để bên gọi rollback toàn bộ, xem
 *   question_bank.h.
 *
 * @par Luồng Client → Server — createBankGroup() → sendBankRequest() → BANK_CREATE_GROUP → handle_bank_create_group() → service_bank_create_group() → repo_bank_create_group_tx() → repo_bank_get_group_tx()
 *
 * BANK_UPDATE_GROUP cũng gọi hàm này nếu nhóm cũ đã được tham chiếu.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode repo_bank_create_group_tx(sqlite3 *db, const BankGroupInput *input, int64_t *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra giao dịch và out, validate input rồi dọn danh sách issues tạm.
     * Bước 2: Tạo metadata để nhận ID nhóm, sau đó ghi stimuli/câu hỏi qua insert_children.
     * Bước 3: Chỉ ghi ID ra out khi mọi thao tác thành công; caller quyết định commit hoặc rollback.
     */
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    BankValidation issues = {0};
    AppErrorCode code = bank_group_validate_input(input, &issues, NULL);
    bank_validation_free(&issues);
    int64_t id = 0;
    if (code == APP_OK) code = metadata(db, 0, input, &id);
    if (code == APP_OK) code = insert_children(db, id, input);
    if (code == APP_OK) *out = id;
    return bank_error(error, code);
}

/**
 * @brief Từ chối ghi tại chỗ nếu nhóm thiếu hoặc đã được bất kỳ đề nào tham chiếu.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode editable(sqlite3 *db, int64_t id, const BankGroupInput *input)
{
    /*
     * Bước 1: Kiểm tra nhóm đã được tham chiếu hay chưa; nhóm có tham chiếu trả APP_INVALID_STATE.
     * Bước 2: Nếu có thể sửa, validate input và luôn dọn issues tạm trước khi trả.
     */
    bool referenced = false;
    AppErrorCode code = repo_bank_group_is_referenced_tx(db, id, &referenced, NULL);
    /* Cấm sửa trực tiếp nhóm đã được dùng trong đề. Service phải tạo phiên bản mới để giữ nguyên đề cũ. */
    if (code == APP_OK && referenced) return APP_INVALID_STATE;
    BankValidation issues = {0};
    if (code == APP_OK) code = bank_group_validate_input(input, &issues, NULL);
    bank_validation_free(&issues); return code;
}

/**
 * @brief Chỉ sửa metadata của nhóm tồn tại chưa được đề tham chiếu, dùng transaction bên gọi.
 *
 * @par Luồng Client → Server — updateBankGroup() → sendBankRequest() → BANK_UPDATE_GROUP → handle_bank_update_group() → service_bank_update_group() → repo_bank_group_is_referenced_tx()
 *
 * Hai hàm write_group() trong bank_handler.c và bank_service.c lần lượt đọc và ghi nhóm.
 * Sửa tại chỗ → repo_bank_update_group_metadata_tx() → repo_bank_update_group_replace_children_tx().
 * Đã được tham chiếu → repo_bank_create_group_tx() tạo phiên bản mới và service tắt bản cũ.
 * Cả hai nhánh đều đọc lại bằng repo_bank_get_group_tx().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_bank_update_group_metadata_tx(sqlite3 *db, int64_t id, const BankGroupInput *input, AppError *error)
{
    /*
     * Bước 1: Yêu cầu giao dịch đang mở và kiểm tra editable cho nhóm/input.
     * Bước 2: Chỉ cập nhật metadata khi hợp lệ, sau đó cập nhật AppError và trả mã xử lý.
     */
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    AppErrorCode code = editable(db, id, input);
    if (code == APP_OK) code = metadata(db, id, input, NULL);
    return bank_error(error, code);
}

/**
 * @brief Thay thành phần con và cấp ID câu qua DB; bên gọi phải rollback nếu có lỗi giữa
 *   chừng.
 *
 * @par Luồng Client → Server — updateBankGroup() → sendBankRequest() → BANK_UPDATE_GROUP → handle_bank_update_group() → service_bank_update_group() → repo_bank_group_is_referenced_tx()
 *
 * Hai hàm write_group() trong bank_handler.c và bank_service.c lần lượt đọc và ghi nhóm.
 * Sửa tại chỗ → repo_bank_update_group_metadata_tx() → repo_bank_update_group_replace_children_tx().
 * Đã được tham chiếu → repo_bank_create_group_tx() tạo phiên bản mới và service tắt bản cũ.
 * Cả hai nhánh đều đọc lại bằng repo_bank_get_group_tx().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_bank_update_group_replace_children_tx(sqlite3 *db, int64_t id, const BankGroupInput *input, AppError *error)
{
    /* Thay các bản ghi con cần một giao dịch để có thể khôi phục dữ liệu cũ nếu bước chèn thất bại. */
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    AppErrorCode code = editable(db, id, input);
    /* Bước 1: xóa options trước câu; FK đáp án ngược được hoãn đến cuối transaction. */
    const char *queries[] = {
        "DELETE FROM question_options WHERE question_id IN (SELECT id FROM questions WHERE group_id=?1)",
        "DELETE FROM questions WHERE group_id=?1", "DELETE FROM stimuli WHERE group_id=?1"
    };
    for (size_t i = 0; code == APP_OK && i < sizeof queries / sizeof *queries; ++i) {
        sqlite3_stmt *stmt = NULL;
        int rc = sqlite3_prepare_v2(db, queries[i], -1, &stmt, NULL);
        if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
        if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
        code = write_result(rc); sqlite3_finalize(stmt);
    }
    /* Bước 2: lấy ID câu từ DB khi chèn lại, không nhận ID câu từ client. */
    if (code == APP_OK) code = insert_children(db, id, input);
    return bank_error(error, code);
}
