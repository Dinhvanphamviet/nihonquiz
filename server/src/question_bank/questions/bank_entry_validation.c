/* T09.2.4 - Đinh Văn Phạm Việt: kiểm tra aggregate ngân hàng, không xử lý socket. */
#include "../bank_internal.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Ghi APP_INTERNAL_ERROR khi thao tác tạo JSON trả NULL mà chưa có lỗi trước đó, đồng thời giữ nguyên
 *   lỗi đã được xác định.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in,out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *allocated(json_t *value, AppErrorCode *code)
{
    /* Giữ lỗi đầu tiên để một lần cấp phát thất bại sau đó không che nguyên nhân làm hỏng tài liệu. */
    /* Bước 1: Kiểm tra con trỏ kết quả cấp phát và mã lỗi hiện có. Nếu con trỏ NULL mà chưa có lỗi, đặt APP_INTERNAL_ERROR; luôn trả lại con trỏ ban đầu. */
    if (!value && *code == APP_OK) *code = APP_INTERNAL_ERROR;
    return value;
}

/**
 * @brief Kiểm tra UTF-8 và NUL rồi chuyển StringView thành chuỗi JSON hoặc JSON null, phân biệt dữ liệu sai
 *   với lỗi cấp phát.
 * @param[in] value Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in,out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *text_view(StringView value, AppErrorCode *code)
{
    /* Bước 1: Dừng nếu bước trước đã lỗi; kiểm tra StringView là văn bản hợp lệ. */
    if (*code != APP_OK) return NULL;
    /* Dừng trước khi chuyển văn bản không hợp lệ thành nút JSON. */
    if (!bank_text_valid(value)) { *code = APP_INVALID_PAYLOAD; return NULL; }
    /* Bước 2: Tạo JSON string hoặc null tùy con trỏ data, dùng allocated để ghi nhận lỗi cấp phát. */
    return allocated(value.data ? json_stringn(value.data, value.length) : json_null(), code);
}

/**
 * @brief Phân tích chuỗi nội dung thành cây JSON để các bước sau kiểm tra cấu trúc câu hỏi; từ chối NUL và
 *   phân biệt lỗi JSON với lỗi bộ nhớ.
 * @param[in] value Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in,out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *document_view(StringView value, AppErrorCode *code)
{
    /* Bước 1: Dừng khi đã lỗi; từ chối dữ liệu thiếu hoặc chứa NUL ẩn. */
    if (*code != APP_OK) return NULL;
    if (!value.data || memchr(value.data, 0, value.length)) { *code = APP_INVALID_PAYLOAD; return NULL; }
    /* Bước 2: Lưu errno, parse đúng số byte JSON với cấm khóa trùng rồi phục hồi errno của caller. */
    json_error_t error = {0};
    /* Jansson có nhánh lex báo syntax khi malloc lỗi; ENOMEM của allocator POSIX giữ nguyên nguyên nhân. */
    int saved_errno = errno; errno = 0;
    /* Đưa số byte nội dung cho Jansson; dữ liệu JSON đọc từ mạng có thể không có ký tự kết thúc
     * chuỗi.
     */
    json_t *document = json_loadb(value.data, value.length, JSON_REJECT_DUPLICATES, &error);
    int parse_errno = errno; errno = saved_errno;
    /* Phân biệt lỗi thiếu bộ nhớ của bộ phân tích với tài liệu sai do client gửi. */
    /* Bước 3: Nếu parse lỗi, phân biệt lỗi bộ nhớ/nội bộ với dữ liệu sai qua errno và json_error_code. */
    if (!document) {
        enum json_error_code reason = json_error_code(&error);
        *code = parse_errno == ENOMEM || reason == json_error_out_of_memory || reason == json_error_unknown
            ? APP_INTERNAL_ERROR : APP_INVALID_PAYLOAD;
    }
    return document;
}

/**
 * @brief Chuyển mảng lựa chọn từ cấu trúc C sang JSON để kiểm tra payload; kiểm tra kiểu trình bày và nội
 *   dung của lựa chọn number_only.
 * @param[in] question Giá trị câu hỏi do bên gọi truyền vào.
 * @param[in,out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *input_options(const BankQuestionInput *question, AppErrorCode *code)
{
    /* Bước 1: Kiểm tra trạng thái lỗi, mảng options và số phần tử trước khi tạo mảng JSON. */
    if (*code != APP_OK) return NULL;
    if ((question->option_count && !question->options) || question->option_count > NQ_MAX_FRAME_BYTES) {
        *code = APP_INVALID_PAYLOAD; return NULL;
    }
    json_t *items = allocated(json_array(), code);
    if (!items) return NULL;
    /* Bước 2: Duyệt lựa chọn, kiểm tra presentation và quy tắc number_only không mang content, rồi dựng JSON. */
    for (size_t i = 0; i < question->option_count; ++i) {
        const BankOptionInput *option = &question->options[i];
        if ((unsigned)option->presentation > OPTION_NUMBER_ONLY ||
            (option->presentation == OPTION_NUMBER_ONLY && (option->content_json.data || option->content_json.length))) {
            *code = APP_INVALID_PAYLOAD; goto fail;
        }
        json_t *item = allocated(json_pack("{s:I,s:s,s:o}", "position", (json_int_t)option->position,
            "presentation", option->presentation == OPTION_CONTENT ? "content" : "number_only",
            "content", option->presentation == OPTION_CONTENT ? document_view(option->content_json, code) : json_null()), code);
        /* Nếu một lựa chọn không tạo được, nhánh fail sẽ thu hồi cả mảng đã dựng. */
        /* Bước 3: Thêm từng item; nếu lỗi, dọn mảng đang tạo và giữ mã lỗi cho caller. */
        if (!item) goto fail;
        if (json_array_append_new(items, item)) { *code = APP_INTERNAL_ERROR; goto fail; }
    }
    return items;
fail:
    json_decref(items); return NULL;
}

/**
 * @brief Chuyển toàn bộ dữ liệu nhập của một mục câu hỏi từ các struct C thành JSON, gồm hướng dẫn, ngữ liệu,
 *   câu hỏi và lựa chọn.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *input_json(const BankEntryInput *input, AppErrorCode *code)
{
    if (!input || !input->question
        || (input->stimulus_count && !input->stimuli) || input->stimulus_count > NQ_MAX_FRAME_BYTES) {
        *code = APP_INVALID_PAYLOAD; return NULL;
    }
    const BankQuestionInput *q = input->question;
    if (q->position != 1 || (unsigned)q->jlpt_level > LEVEL_N5
        || (unsigned)q->question_type > QUESTION_LISTENING_INTEGRATED) {
        *code = APP_INVALID_PAYLOAD; return NULL;
    }
    json_t *stimuli = allocated(json_array(), code), *entry = NULL;
    if (!stimuli) return NULL;
    /* Bước 1: sao chép document/view vào cây JSON tạm, giữ null khác chuỗi rỗng. */
    for (size_t i = 0; i < input->stimulus_count; ++i) {
        const BankStimulusInput *s = &input->stimuli[i];
        json_t *item = allocated(json_pack("{s:I,s:o,s:o}", "position", (json_int_t)s->position,
            "label", text_view(s->label, code), "content", document_view(s->content_json, code)), code);
        if (!item) goto done;
        if (json_array_append_new(stimuli, item)) { *code = APP_INTERNAL_ERROR; goto done; }
    }
    json_t *item = allocated(json_pack("{s:I,s:I,s:o,s:o,s:I,s:o,s:o,s:I,s:b,s:o}",
        "position", (json_int_t)q->position, "topic_id", (json_int_t)q->topic_id,
        "jlpt_level", q->jlpt_level == LEVEL_NONE ? json_null() : json_string(bank_levels[q->jlpt_level]),
        "question_type", q->question_type == QUESTION_TYPE_NONE ? json_null() : json_string(question_type_string(q->question_type)),
        "difficulty", (json_int_t)q->difficulty, "prompt", document_view(q->prompt_json, code),
        "target_ref_id", text_view(q->target_ref_id, code), "correct_option_position", (json_int_t)q->correct_option_position,
        "is_active", (int)q->is_active, "options", input_options(q, code)), code);
    if (!item) goto done;
    /* Bước 2: ghép metadata và mảng; nhánh lỗi giải phóng mọi tham chiếu tạm. */
    entry = allocated(json_pack("{s:o,s:o,s:o,s:b,s:O,s:o}", "instructions", document_view(input->instructions_json, code),
        "transcript", text_view(input->transcript, code), "difficulty", input->difficulty.has_value ? json_integer(input->difficulty.value) : json_null(),
        "is_active", (int)input->is_active, "stimuli", stimuli, "question", item), code);
done:
    json_decref(stimuli); return entry;
}

/**
 * @brief Kiểm tra các vị trí trong danh sách tạo thành dãy 1..n không trùng và không thiếu, dù thứ tự phần tử
 *   gửi lên có thể khác nhau.
 * @param[in] items Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode positions(const json_t *items)
{
    /* Bước 1: Cấp phát mảng seen theo số phần tử để theo dõi position. */
    size_t count = json_array_size(items);
    bool *seen = calloc(count ? count : 1, sizeof *seen);
    if (!seen) return APP_INTERNAL_ERROR;
    /* Bước 2: Yêu cầu mọi position thuộc 1..count và không trùng; ghi nhận từng vị trí đã gặp. */
    size_t i; json_t *item; AppErrorCode code = APP_OK;
    json_array_foreach(items, i, item) {
        json_int_t position = json_integer_value(json_object_get(item, "position"));
        /* Kiểm tra biên trước khi dùng vị trí làm chỉ số, rồi từ chối vị trí trùng. */
        if (position < 1 || (uint64_t)position > count || seen[position - 1]) { code = APP_INVALID_PAYLOAD; break; }
        seen[position - 1] = true;
    }
    /* Bước 3: Free seen rồi trả lỗi đầu vào hoặc APP_OK. */
    free(seen); return code;
}

/**
 * @brief Duyệt cây nội dung để thu ID của marked_text, blank và star cùng nguồn chứa; từ chối ID rỗng hoặc bị
 *   trùng trong mục câu hỏi.
 * @param[in] nodes Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in] refs Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in] source Giá trị <code>source</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
static AppErrorCode collect_refs(const json_t *nodes, json_t *refs, int64_t source)
{
    /* Bước 1: Duyệt các node, lấy ID của marked_text/blank/star và từ chối ID rỗng sau chuẩn hóa hoặc bị trùng. */
    size_t i; json_t *node;
    json_array_foreach(nodes, i, node) {
        const char *type = json_string_value(json_object_get(node, "type"));
        if (!strcmp(type, "marked_text") || !strcmp(type, "blank") || !strcmp(type, "star")) {
            const char *id = json_string_value(json_object_get(node, "id"));
            StringView trimmed = {0};
            /* Từ chối ID rỗng hoặc trùng để một tham chiếu không thể trỏ tới hai vị trí. */
            if (bank_name_normalize((StringView){id, strlen(id)}, &trimmed) != APP_OK || json_object_get(refs, id))
                return APP_INVALID_PAYLOAD;
            /* Bước 2: Ghi source/type vào bảng refs theo ID; lỗi cấp phát trả lỗi nội bộ. */
            json_t *ref = json_pack("{s:I,s:s}", "source", (json_int_t)source, "type", type);
            if (!ref || json_object_set_new(refs, id, ref)) return APP_INTERNAL_ERROR;
        }
        /* Bước 3: Với node chứa children, gọi đệ quy và dừng ngay nếu nhánh con báo lỗi. */
        const json_t *children = json_object_get(node, "children");
        if (!strcmp(type, "paragraph") || !strcmp(type, "table") || !strcmp(type, "table_row") || !strcmp(type, "table_cell")) {
            AppErrorCode code = collect_refs(children, refs, source);
            if (code != APP_OK) return code;
        }
    }
    return APP_OK;
}

/**
 * @brief Kiểm tra vị trí ngữ liệu/lựa chọn, đáp án đúng và các ID tham chiếu để bảo đảm target của câu trỏ
 *   đúng nội dung trong prompt hoặc ngữ liệu.
 * @param[in] entry Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode structure(const json_t *entry)
{
    const json_t *stimuli = json_object_get(entry, "stimuli");
    const json_t *question = json_object_get(entry, "question");
    const json_t *options = json_object_get(question, "options");
    AppErrorCode code = positions(stimuli);
    if (code == APP_OK) code = positions(options);
    if (code != APP_OK) return code;
    json_int_t correct = json_integer_value(json_object_get(question, "correct_option_position"));
    if (correct < 1 || (uint64_t)correct > json_array_size(options)) return APP_INVALID_PAYLOAD;

    json_t *refs = json_object();
    if (!refs) return APP_INTERNAL_ERROR;
    /* Nguồn -2, -1 và 0 lần lượt là hướng dẫn/lựa chọn, ngữ liệu và đề bài. */
    code = collect_refs(json_object_get(json_object_get(entry, "instructions"), "blocks"), refs, -2);
    size_t i; json_t *item;
    json_array_foreach(stimuli, i, item) {
        if (code != APP_OK) break;
        const json_t *blocks = json_object_get(json_object_get(item, "content"), "blocks");
        code = json_array_size(blocks) ? collect_refs(blocks, refs, -1) : APP_INVALID_PAYLOAD;
    }
    if (code == APP_OK)
        code = collect_refs(json_object_get(json_object_get(question, "prompt"), "blocks"), refs, 0);
    json_array_foreach(options, i, item) {
        if (code != APP_OK) break;
        const json_t *content = json_object_get(item, "content");
        if (json_is_null(content)) continue;
        const json_t *blocks = json_object_get(content, "blocks");
        code = json_array_size(blocks) ? collect_refs(blocks, refs, -2) : APP_INVALID_PAYLOAD;
    }
    const char *target = json_string_value(json_object_get(question, "target_ref_id"));
    if (code == APP_OK && target) {
        const json_t *ref = json_object_get(refs, target);
        int64_t source = json_integer_value(json_object_get(ref, "source"));
        const char *type = json_string_value(json_object_get(question, "question_type"));
        const char *node = json_string_value(json_object_get(ref, "type"));
        /* Chỉ đề bài và ngữ liệu có thể chứa đích của câu hỏi. */
        if (!ref || (source != -1 && source != 0)
            || (type && !strcmp(type, "sentence_composition") && (source != 0 || strcmp(node, "star")))
            || (type && !strcmp(type, "text_grammar") && (source != -1 || strcmp(node, "blank")))) code = APP_INVALID_PAYLOAD;
    }
    json_decref(refs); return code;
}

/**
 * @brief Duyệt đệ quy các giá trị trong cây JSON để phát hiện ký tự NUL trong chuỗi trước khi dữ liệu được xử
 *   lý hoặc lưu bằng C.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool no_nul(const json_t *value)
{
    /* Bước 1: Nếu là chuỗi, kiểm tra không có byte NUL trong độ dài JSON. */
    if (json_is_string(value)) return !memchr(json_string_value(value), 0, json_string_length(value));
    /* Bước 2: Nếu là mảng hoặc object, kiểm tra đệ quy từng giá trị; trả false ngay khi gặp chuỗi chứa NUL. */
    if (json_is_array(value)) {
        size_t i; json_t *item;
        json_array_foreach(value, i, item) if (!no_nul(item)) return false;
    } else if (json_is_object(value)) {
        const char *key; json_t *item;
        json_object_foreach((json_t *)value, key, item) { (void)key; if (!no_nul(item)) return false; }
    }
    return true;
}

/**
 * @brief Chuyển dữ liệu câu hỏi C sang JSON và kiểm tra kích thước, kiểu dữ liệu, nội dung cùng liên kết
 *   target; trả cây JSON hợp lệ cho bước kiểm tra tiếp theo.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận nút dữ liệu JSON gồm object, mảng hoặc một giá trị khi
 *   thao tác có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn; APP_INVALID_PAYLOAD khi tham số
 *   hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_entry_input_prepare(const BankEntryInput *input, json_t **out)
{
    /* Bước 1: tạo cây JSON và giữ riêng lỗi dữ liệu/lỗi bộ nhớ ở từng bước. */
    AppErrorCode code = APP_OK;
    json_t *entry = input_json(input, &code);
    if (!entry) return code;
    json_t *root = json_pack("{s:i,s:s,s:s,s:s,s:{s:O}}", "version", 1, "type", "request",
        "request_id", "bank_write", "action", "BANK_CREATE_QUESTION", "payload", "entry", entry);
    if (!root) { json_decref(entry); return APP_INTERNAL_ERROR; }
    /* Bước 2: đo frame và dùng lại validator payload, không parse lại để tránh mất lỗi OOM. */
    size_t size = json_dumpb(root, NULL, 0, JSON_COMPACT);
    /* Tách lỗi tạo JSON khỏi lỗi vượt giới hạn frame để client biết khi nào cần giảm nội dung. */
    code = !size ? APP_INTERNAL_ERROR : size > NQ_MAX_FRAME_BYTES ? APP_PAYLOAD_TOO_LARGE : APP_OK;
    if (code == APP_OK && !no_nul(entry)) code = APP_INVALID_PAYLOAD;
    if (code == APP_OK) code = protocol_validate_request_payload(ACTION_BANK_CREATE_QUESTION, json_object_get(root, "payload"));
    json_decref(root);
    /* Bước 3: kiểm tra quan hệ nội bộ mà validator kiểu không quyết định. */
    if (code == APP_OK) code = structure(entry);
    if (code == APP_OK) *out = entry;
    else json_decref(entry);
    return code;
}

/**
 * @brief Tạo một mô tả lỗi kiểm tra gồm trường và thông báo cho bên gọi; giữ nguyên mã kết quả và không tạo
 *   issue cho lỗi nội bộ hoặc database bận.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[in] field Chuỗi hoặc dãy byte <code>field</code> do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode issue(BankValidation *out, AppErrorCode code, const char *field)
{
    /* Lỗi nội bộ hoặc DB bận không phải lỗi nhập liệu, không chuyển chúng thành cảnh báo trên biểu mẫu. */
    /* Bước 1: Giữ nguyên APP_OK, lỗi nội bộ hoặc server bận; các lỗi nhập liệu khác được gắn thông báo theo mã. */
    if (code == APP_OK || code == APP_INTERNAL_ERROR || code == APP_SERVER_BUSY) return code;
    const char *message = code == APP_ASSET_NOT_FOUND ? "Media version does not exist" : "Invalid question bank input";
    /* Bước 2: Cấp phát một BankIssue cùng bản sao field/message, gắn vào out. */
    BankIssue *item = calloc(1, sizeof *item);
    if (!item) return APP_INTERNAL_ERROR;
    item->field.length = strlen(field); item->message.length = strlen(message);
    item->field.data = malloc(item->field.length + 1); item->message.data = malloc(item->message.length + 1);
    out->items = item; out->count = 1;
    /* Nếu thiếu một trong hai chuỗi, hủy cả mục báo lỗi để không trả danh sách lỗi dở dang. */
    /* Bước 3: Nếu cấp phát thiếu, dọn BankValidation và trả lỗi nội bộ; nếu đủ, giữ nguyên mã lỗi nhập liệu. */
    if (!item->field.data || !item->message.data) { bank_validation_free(out); return APP_INTERNAL_ERROR; }
    memcpy(item->field.data, field, item->field.length + 1); memcpy(item->message.data, message, item->message.length + 1);
    return code;
}

/**
 * @brief Kiểm tra dữ liệu câu hỏi trong bộ nhớ và trả mô tả lỗi nếu không hợp lệ; không truy vấn database để
 *   kiểm tra các ID liên quan.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_entry_validate_input(const BankEntryInput *input, BankValidation *out, AppError *error)
{
    /* Bước 1: Yêu cầu đầu ra BankValidation rỗng, rồi chuẩn bị/kiểm tra entry từ input. */
    if (!out || out->items || out->count) return bank_error(error, APP_INVALID_PAYLOAD);
    json_t *entry = NULL;
    AppErrorCode code = bank_entry_input_prepare(input, &entry);
    /* Bước 2: Giảm tham chiếu JSON tạm, chuyển lỗi thành issue ở trường entry và cập nhật AppError. */
    json_decref(entry);
    return bank_error(error, issue(out, code, "entry"));
}

/**
 * @brief Chạy truy vấn có bind tham số để kiểm tra một bản ghi liên quan có tồn tại trong giao dịch hiện tại
 *   hay không và trả mã thiếu do bên gọi chọn.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] first Chuỗi hoặc dãy byte <code>first</code> do bên gọi cung cấp.
 * @param[in] second Chuỗi hoặc dãy byte <code>second</code> do bên gọi cung cấp.
 * @param[in] missing Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode exists(sqlite3 *db, const char *query, int64_t id, const char *first, const char *second, AppErrorCode missing)
{
    /* Bước 1: Prepare truy vấn, bind tham số đầu dạng chuỗi hoặc ID và bind chuỗi thứ hai nếu có. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, query, -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = first ? sqlite3_bind_text(stmt, 1, first, -1, SQLITE_TRANSIENT) : sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK && second) rc = sqlite3_bind_text(stmt, 2, second, -1, SQLITE_TRANSIENT);
    /* Bước 2: Step và phân biệt có dòng, không có dòng với mã missing, hoặc lỗi SQLite; luôn finalize. */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? missing : database_sqlite_error_code(rc);
    sqlite3_finalize(stmt); return code;
}

/**
 * @brief Duyệt nội dung câu hỏi để kiểm tra mỗi asset_version_id của node ảnh/audio tồn tại và có loại asset
 *   khớp loại node.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] nodes Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_ASSET_NOT_FOUND khi không tìm thấy tệp trong
 *   phạm vi truy cập; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi
 *   nếu lỗi phát sinh ở đó.
 */
static AppErrorCode media_links(sqlite3 *db, const json_t *nodes)
{
    /* Bước 1: Duyệt node image/audio, kiểm tra asset_version_id tồn tại rồi đối chiếu kind với type. */
    size_t i; json_t *node;
    json_array_foreach(nodes, i, node) {
        const char *type = json_string_value(json_object_get(node, "type"));
        AppErrorCode code = APP_OK;
        if (!strcmp(type, "image") || !strcmp(type, "audio")) {
            const char *id = json_string_value(json_object_get(node, "asset_version_id"));
            code = exists(db, "SELECT 1 FROM assets WHERE id=?1", 0, id, NULL, APP_ASSET_NOT_FOUND);
            /* Kiểm tra loại media cùng ID để một ảnh không tham chiếu nhầm phiên bản âm thanh. */
            if (code == APP_OK) code = exists(db, "SELECT 1 FROM assets WHERE id=?1 AND kind=?2", 0, id, type, APP_INVALID_PAYLOAD);
        } else if (!strcmp(type, "paragraph") || !strcmp(type, "table") || !strcmp(type, "table_row") || !strcmp(type, "table_cell"))
            /* Bước 2: Với node chứa children, kiểm tra đệ quy; dừng ngay khi tham chiếu media sai hoặc truy vấn lỗi. */
            code = media_links(db, json_object_get(node, "children"));
        if (code != APP_OK) return code;
    }
    return APP_OK;
}

/**
 * @brief Kiểm tra cấu trúc câu hỏi và các liên kết database tới chủ đề, cặp trình độ/dạng câu và media trong
 *   giao dịch do bên gọi quản lý.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode bank_entry_validate_links_tx(sqlite3 *db, const BankEntryInput *input, BankValidation *out, AppError *error)
{
    /* Kiểm tra các liên kết trong cùng giao dịch với thao tác ghi để không dùng kết quả đã cũ. */
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || out->items || out->count) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: kiểm tra thuần trước khi truy vấn; mọi con trỏ JSON sau đó đều đúng kiểu. */
    json_t *entry = NULL;
    AppErrorCode code = bank_entry_input_prepare(input, &entry);
    if (code == APP_OK) code = media_links(db, json_object_get(json_object_get(entry, "instructions"), "blocks"));
    for (size_t i = 0; code == APP_OK && i < input->stimulus_count; ++i)
        code = media_links(db, json_object_get(json_object_get(json_array_get(json_object_get(entry, "stimuli"), i), "content"), "blocks"));
    /* Kiểm tra chủ đề, cấp, dạng và tài nguyên của câu trong cùng snapshot. */
    if (code == APP_OK) {
        const BankQuestionInput *q = input->question;
        code = exists(db, "SELECT 1 FROM topics WHERE id=?1", q->topic_id, NULL, NULL, APP_INVALID_PAYLOAD);
        if (code == APP_OK && q->jlpt_level != LEVEL_NONE)
            code = exists(db, "SELECT 1 FROM jlpt_level_question_types WHERE jlpt_level=?1 AND question_type=?2",
                0, bank_levels[q->jlpt_level], question_type_string(q->question_type), APP_INVALID_PAYLOAD);
        json_t *question = json_object_get(entry, "question");
        if (code == APP_OK) code = media_links(db, json_object_get(json_object_get(question, "prompt"), "blocks"));
        size_t j; json_t *option;
        json_array_foreach(json_object_get(question, "options"), j, option) {
            if (code != APP_OK) break;
            code = media_links(db, json_object_get(json_object_get(option, "content"), "blocks"));
        }
    }
    json_decref(entry);
    return bank_error(error, issue(out, code, "entry.links"));
}
