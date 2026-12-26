/* T09.2.4 - Đinh Văn Phạm Việt: kiểm tra aggregate ngân hàng, không xử lý socket. */
#include "bank_internal.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Giữ nguyên lỗi nhập đã biết; NULL từ thao tác JSON hợp lệ là lỗi cấp phát.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in,out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *allocated(json_t *value, AppErrorCode *code)
{
    /*
     * Bước 1: Kiểm tra con trỏ kết quả cấp phát và mã lỗi hiện có.
     * Bước 2: Nếu con trỏ NULL mà chưa có lỗi, đặt APP_INTERNAL_ERROR; luôn trả lại con trỏ ban đầu.
     */
    /* Giữ lỗi đầu tiên để một lần cấp phát thất bại sau đó không che nguyên nhân làm hỏng tài liệu. */
    if (!value && *code == APP_OK) *code = APP_INTERNAL_ERROR;
    return value;
}

/**
 * @brief Xác minh UTF-8/NUL trước cấp phát để không gộp chuỗi sai với lỗi bộ nhớ.
 * @param[in] value Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in,out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *text_view(StringView value, AppErrorCode *code)
{
    /*
     * Bước 1: Dừng nếu bước trước đã lỗi; kiểm tra StringView là văn bản hợp lệ.
     * Bước 2: Tạo JSON string hoặc null tùy con trỏ data, dùng allocated để ghi nhận lỗi cấp phát.
     */
    if (*code != APP_OK) return NULL;
    /* Dừng trước khi chuyển văn bản không hợp lệ thành nút JSON. */
    if (!bank_text_valid(value)) { *code = APP_INVALID_PAYLOAD; return NULL; }
    return allocated(value.data ? json_stringn(value.data, value.length) : json_null(), code);
}

/**
 * @brief Parse document độc lập; codec T03 kiểm tra tiếp nodes, Unicode và miền số.
 * @param[in] value Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in,out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *document_view(StringView value, AppErrorCode *code)
{
    /*
     * Bước 1: Dừng khi đã lỗi; từ chối dữ liệu thiếu hoặc chứa NUL ẩn.
     * Bước 2: Lưu errno, parse đúng số byte JSON với cấm khóa trùng rồi phục hồi errno của caller.
     * Bước 3: Nếu parse lỗi, phân biệt lỗi bộ nhớ/nội bộ với dữ liệu sai qua errno và json_error_code.
     */
    if (*code != APP_OK) return NULL;
    if (!value.data || memchr(value.data, 0, value.length)) { *code = APP_INVALID_PAYLOAD; return NULL; }
    json_error_t error = {0};
    /* Jansson có nhánh lex báo syntax khi malloc lỗi; ENOMEM của allocator POSIX giữ nguyên nguyên nhân. */
    int saved_errno = errno; errno = 0;
    /* Đưa số byte nội dung cho Jansson; dữ liệu JSON đọc từ mạng có thể không có ký tự kết thúc
     * chuỗi.
     */
    json_t *document = json_loadb(value.data, value.length, JSON_REJECT_DUPLICATES, &error);
    int parse_errno = errno; errno = saved_errno;
    /* Phân biệt lỗi thiếu bộ nhớ của bộ phân tích với tài liệu sai do client gửi. */
    if (!document) {
        enum json_error_code reason = json_error_code(&error);
        *code = parse_errno == ENOMEM || reason == json_error_out_of_memory || reason == json_error_unknown
            ? APP_INTERNAL_ERROR : APP_INVALID_PAYLOAD;
    }
    return document;
}

/**
 * @brief Dựng options từ input C; không sửa hoặc giữ con trỏ của bên gọi.
 * @param[in] question Giá trị câu hỏi do bên gọi truyền vào.
 * @param[in,out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp; hàm cập nhật
 *   phần trạng thái liên quan.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *input_options(const BankQuestionInput *question, AppErrorCode *code)
{
    /*
     * Bước 1: Kiểm tra trạng thái lỗi, mảng options và số phần tử trước khi tạo mảng JSON.
     * Bước 2: Duyệt lựa chọn, kiểm tra presentation và quy tắc number_only không mang content, rồi
     * dựng JSON.
     * Bước 3: Thêm từng item; nếu lỗi, dọn mảng đang tạo và giữ mã lỗi cho caller.
     */
    if (*code != APP_OK) return NULL;
    if ((question->option_count && !question->options) || question->option_count > NQ_MAX_FRAME_BYTES) {
        *code = APP_INVALID_PAYLOAD; return NULL;
    }
    json_t *items = allocated(json_array(), code);
    if (!items) return NULL;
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
        if (!item) goto fail;
        if (json_array_append_new(items, item)) { *code = APP_INTERNAL_ERROR; goto fail; }
    }
    return items;
fail:
    json_decref(items); return NULL;
}

/**
 * @brief Dựng aggregate wire để dùng lại kiểm tra kiểu/nodes của T03.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return Nút JSON trả về khi tạo được; NULL nếu không dựng được kết quả. Bên gọi chuyển
 *   quyền sở hữu hoặc giảm tham chiếu theo nơi sử dụng.
 */
static json_t *input_json(const BankGroupInput *input, AppErrorCode *code)
{
    if (!input || (input->stimulus_count && !input->stimuli) || (input->question_count && !input->questions)
        || input->stimulus_count > NQ_MAX_FRAME_BYTES || input->question_count > NQ_MAX_FRAME_BYTES) {
        *code = APP_INVALID_PAYLOAD; return NULL;
    }
    json_t *stimuli = allocated(json_array(), code), *questions = allocated(json_array(), code), *group = NULL;
    /* Đi tới done để dọn được cả trường hợp chỉ một trong hai mảng được cấp phát. */
    if (!stimuli || !questions) goto done;
    /* Bước 1: sao chép document/view vào cây JSON tạm, giữ null khác chuỗi rỗng. */
    for (size_t i = 0; i < input->stimulus_count; ++i) {
        const BankStimulusInput *s = &input->stimuli[i];
        json_t *item = allocated(json_pack("{s:I,s:o,s:o}", "position", (json_int_t)s->position,
            "label", text_view(s->label, code), "content", document_view(s->content_json, code)), code);
        if (!item) goto done;
        if (json_array_append_new(stimuli, item)) { *code = APP_INTERNAL_ERROR; goto done; }
    }
    for (size_t i = 0; i < input->question_count; ++i) {
        const BankQuestionInput *q = &input->questions[i];
        if ((unsigned)q->jlpt_level > LEVEL_N5 || (unsigned)q->question_type > QUESTION_LISTENING_INTEGRATED) {
            *code = APP_INVALID_PAYLOAD; goto done;
        }
        json_t *item = allocated(json_pack("{s:I,s:I,s:o,s:o,s:I,s:o,s:o,s:I,s:b,s:o}",
            "position", (json_int_t)q->position, "topic_id", (json_int_t)q->topic_id,
            "jlpt_level", q->jlpt_level == LEVEL_NONE ? json_null() : json_string(bank_levels[q->jlpt_level]),
            "question_type", q->question_type == QUESTION_TYPE_NONE ? json_null() : json_string(question_type_string(q->question_type)),
            "difficulty", (json_int_t)q->difficulty, "prompt", document_view(q->prompt_json, code),
            "target_ref_id", text_view(q->target_ref_id, code), "correct_option_position", (json_int_t)q->correct_option_position,
            "is_active", (int)q->is_active, "options", input_options(q, code)), code);
        if (!item) goto done;
        if (json_array_append_new(questions, item)) { *code = APP_INTERNAL_ERROR; goto done; }
    }
    /* Bước 2: ghép metadata và mảng; nhánh lỗi giải phóng mọi tham chiếu tạm. */
    group = allocated(json_pack("{s:o,s:o,s:o,s:b,s:O,s:O}", "instructions", document_view(input->instructions_json, code),
        "transcript", text_view(input->transcript, code), "difficulty", input->difficulty.has_value ? json_integer(input->difficulty.value) : json_null(),
        "is_active", (int)input->is_active, "stimuli", stimuli, "questions", questions), code);
done:
    json_decref(stimuli); json_decref(questions); return group;
}

/**
 * @brief Vị trí là hoán vị 1..count; chấp nhận mảng gửi không theo thứ tự, không cho
 *   trùng/lỗ.
 * @param[in] items Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode positions(const json_t *items)
{
    /*
     * Bước 1: Cấp phát mảng seen theo số phần tử để theo dõi position.
     * Bước 2: Yêu cầu mọi position thuộc 1..count và không trùng; ghi nhận từng vị trí đã gặp.
     * Bước 3: Free seen rồi trả lỗi đầu vào hoặc APP_OK.
     */
    size_t count = json_array_size(items);
    bool *seen = calloc(count ? count : 1, sizeof *seen);
    if (!seen) return APP_INTERNAL_ERROR;
    size_t i; json_t *item; AppErrorCode code = APP_OK;
    json_array_foreach(items, i, item) {
        json_int_t position = json_integer_value(json_object_get(item, "position"));
        /* Kiểm tra biên trước khi dùng vị trí làm chỉ số, rồi từ chối vị trí trùng. */
        if (position < 1 || (uint64_t)position > count || seen[position - 1]) { code = APP_INVALID_PAYLOAD; break; }
        seen[position - 1] = true;
    }
    free(seen); return code;
}

/**
 * @brief Thu ID target từ cây đã qua parser dùng chung với luồng đọc, không áp trần lồng
 *   riêng.
 * @param[in] nodes Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in] refs Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in] source Giá trị <code>source</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
static AppErrorCode collect_refs(const json_t *nodes, json_t *refs, int64_t source)
{
    /*
     * Bước 1: Duyệt các node, lấy ID của marked_text/blank/star và từ chối ID rỗng sau chuẩn hóa hoặc
     * bị trùng.
     * Bước 2: Ghi source/type vào bảng refs theo ID; lỗi cấp phát trả lỗi nội bộ.
     * Bước 3: Với node chứa children, gọi đệ quy và dừng ngay nếu nhánh con báo lỗi.
     */
    size_t i; json_t *node;
    json_array_foreach(nodes, i, node) {
        const char *type = json_string_value(json_object_get(node, "type"));
        if (!strcmp(type, "marked_text") || !strcmp(type, "blank") || !strcmp(type, "star")) {
            const char *id = json_string_value(json_object_get(node, "id"));
            StringView trimmed = {0};
            /* Từ chối ID rỗng hoặc trùng để một tham chiếu không thể trỏ tới hai vị trí. */
            if (bank_name_normalize((StringView){id, strlen(id)}, &trimmed) != APP_OK || json_object_get(refs, id))
                return APP_INVALID_PAYLOAD;
            json_t *ref = json_pack("{s:I,s:s}", "source", (json_int_t)source, "type", type);
            if (!ref || json_object_set_new(refs, id, ref)) return APP_INTERNAL_ERROR;
        }
        const json_t *children = json_object_get(node, "children");
        if (!strcmp(type, "paragraph") || !strcmp(type, "table") || !strcmp(type, "table_row") || !strcmp(type, "table_cell")) {
            AppErrorCode code = collect_refs(children, refs, source);
            if (code != APP_OK) return code;
        }
    }
    return APP_OK;
}

/**
 * @brief Kiểm tra thứ tự, options không rỗng và target liên kết đúng stimulus/prompt của câu.
 * @param[in] group Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode structure(const json_t *group)
{
    const json_t *stimuli = json_object_get(group, "stimuli"), *questions = json_object_get(group, "questions");
    AppErrorCode code = positions(stimuli);
    if (code == APP_OK) code = positions(questions);
    if (code != APP_OK) return code;
    json_t *refs = json_object();
    if (!refs) return APP_INTERNAL_ERROR;
    /* Bước 1: thu ID trên mọi document, phát hiện trùng cả giữa các câu/lựa chọn. */
    code = collect_refs(json_object_get(json_object_get(group, "instructions"), "blocks"), refs, -2);
    size_t i; json_t *item;
    json_array_foreach(stimuli, i, item) {
        if (code != APP_OK) break;
        if (!json_array_size(json_object_get(json_object_get(item, "content"), "blocks"))) { code = APP_INVALID_PAYLOAD; break; }
        code = collect_refs(json_object_get(json_object_get(item, "content"), "blocks"), refs, -1);
    }
    /* Bước 2: xác minh options và lưu nguồn prompt theo chỉ số câu của input. */
    json_array_foreach(questions, i, item) {
        if (code != APP_OK) break;
        const json_t *options = json_object_get(item, "options");
        json_int_t correct = json_integer_value(json_object_get(item, "correct_option_position"));
        code = positions(options);
        if (code != APP_OK) break;
        /* Vị trí đáp án đúng phải trỏ tới một lựa chọn có thật trong chính câu này. */
        if (correct < 1 || (uint64_t)correct > json_array_size(options)) { code = APP_INVALID_PAYLOAD; break; }
        code = collect_refs(json_object_get(json_object_get(item, "prompt"), "blocks"), refs, (int64_t)i);
        size_t j; json_t *option;
        json_array_foreach(options, j, option) {
            if (code != APP_OK) break;
            const json_t *content = json_object_get(option, "content");
            if (!json_is_null(content)) {
                const json_t *blocks = json_object_get(content, "blocks");
                if (!json_array_size(blocks)) { code = APP_INVALID_PAYLOAD; break; }
                code = collect_refs(blocks, refs, -2);
            }
        }
    }
    /* Bước 3: target không được trỏ instructions/options hoặc prompt của câu khác. */
    json_array_foreach(questions, i, item) {
        if (code != APP_OK) break;
        const char *target = json_string_value(json_object_get(item, "target_ref_id"));
        if (!target) continue;
        const json_t *ref = json_object_get(refs, target);
        int64_t source = json_integer_value(json_object_get(ref, "source"));
        const char *type = json_string_value(json_object_get(item, "question_type"));
        const char *node = json_string_value(json_object_get(ref, "type"));
        /* Từ chối tham chiếu thiếu hoặc trỏ sang câu khác trước khi kiểm tra loại nội dung đích. */
        if (!ref || (source != -1 && source != (int64_t)i)
            || (type && !strcmp(type, "sentence_composition") && (source != (int64_t)i || strcmp(node, "star")))
            || (type && !strcmp(type, "text_grammar") && (source != -1 || strcmp(node, "blank")))) code = APP_INVALID_PAYLOAD;
    }
    json_decref(refs); return code;
}

/**
 * @brief Kiểm tra NUL trong cây Jansson đã xác minh UTF-8 khi tạo/parse; không cấp phát.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool no_nul(const json_t *value)
{
    /*
     * Bước 1: Nếu là chuỗi, kiểm tra không có byte NUL trong độ dài JSON.
     * Bước 2: Nếu là mảng hoặc object, kiểm tra đệ quy từng giá trị; trả false ngay khi gặp chuỗi chứa
     * NUL.
     */
    if (json_is_string(value)) return !memchr(json_string_value(value), 0, json_string_length(value));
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
 * @brief Dùng validator payload T03 trên cây đã parse, giữ nguyên nguyên nhân lỗi cấp phát.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận nút dữ liệu JSON gồm object, mảng hoặc một giá trị khi
 *   thao tác có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn; APP_INVALID_PAYLOAD khi tham số
 *   hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_group_input_prepare(const BankGroupInput *input, json_t **out)
{
    /* Bước 1: tạo cây JSON và giữ riêng lỗi dữ liệu/lỗi bộ nhớ ở từng bước. */
    AppErrorCode code = APP_OK;
    json_t *group = input_json(input, &code);
    if (!group) return code;
    json_t *root = json_pack("{s:i,s:s,s:s,s:s,s:{s:O}}", "version", 1, "type", "request",
        "request_id", "bank_write", "action", "BANK_CREATE_GROUP", "payload", "group", group);
    if (!root) { json_decref(group); return APP_INTERNAL_ERROR; }
    /* Bước 2: đo frame và dùng lại validator payload, không parse lại để tránh mất lỗi OOM. */
    size_t size = json_dumpb(root, NULL, 0, JSON_COMPACT);
    /* Tách lỗi tạo JSON khỏi lỗi vượt giới hạn frame để client biết khi nào cần giảm nội dung. */
    code = !size ? APP_INTERNAL_ERROR : size > NQ_MAX_FRAME_BYTES ? APP_PAYLOAD_TOO_LARGE : APP_OK;
    if (code == APP_OK && !no_nul(group)) code = APP_INVALID_PAYLOAD;
    if (code == APP_OK) code = protocol_validate_request_payload(ACTION_BANK_CREATE_GROUP, json_object_get(root, "payload"));
    json_decref(root);
    /* Bước 3: kiểm tra quan hệ nội bộ mà validator kiểu không quyết định. */
    if (code == APP_OK) code = structure(group);
    if (code == APP_OK) *out = group;
    else json_decref(group);
    return code;
}

/**
 * @brief Ghi một lỗi kiểm tra sở hữu chuỗi; bên gọi giải phóng kể cả khi validator trả lỗi.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @param[in] field Chuỗi hoặc dãy byte <code>field</code> do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode issue(BankValidation *out, AppErrorCode code, const char *field)
{
    /*
     * Bước 1: Giữ nguyên APP_OK, lỗi nội bộ hoặc server bận; các lỗi nhập liệu khác được gắn thông báo
     * theo mã.
     * Bước 2: Cấp phát một BankIssue cùng bản sao field/message, gắn vào out.
     * Bước 3: Nếu cấp phát thiếu, dọn BankValidation và trả lỗi nội bộ; nếu đủ, giữ nguyên mã lỗi nhập
     * liệu.
     */
    /* Lỗi nội bộ hoặc DB bận không phải lỗi nhập liệu, không chuyển chúng thành cảnh báo trên biểu mẫu. */
    if (code == APP_OK || code == APP_INTERNAL_ERROR || code == APP_SERVER_BUSY) return code;
    const char *message = code == APP_ASSET_NOT_FOUND ? "Media version does not exist" : "Invalid question bank input";
    BankIssue *item = calloc(1, sizeof *item);
    if (!item) return APP_INTERNAL_ERROR;
    item->field.length = strlen(field); item->message.length = strlen(message);
    item->field.data = malloc(item->field.length + 1); item->message.data = malloc(item->message.length + 1);
    out->items = item; out->count = 1;
    /* Nếu thiếu một trong hai chuỗi, hủy cả mục báo lỗi để không trả danh sách lỗi dở dang. */
    if (!item->field.data || !item->message.data) { bank_validation_free(out); return APP_INTERNAL_ERROR; }
    memcpy(item->field.data, field, item->field.length + 1); memcpy(item->message.data, message, item->message.length + 1);
    return code;
}

/**
 * @brief Kiểm tra thuần; issues thuộc bên gọi kể cả khi lỗi, xem contract question_bank.h.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_group_validate_input(const BankGroupInput *input, BankValidation *out, AppError *error)
{
    /*
     * Bước 1: Yêu cầu đầu ra BankValidation rỗng, rồi chuẩn bị/kiểm tra group từ input.
     * Bước 2: Giảm tham chiếu JSON tạm, chuyển lỗi thành issue ở trường group và cập nhật AppError.
     */
    if (!out || out->items || out->count) return bank_error(error, APP_INVALID_PAYLOAD);
    json_t *group = NULL;
    AppErrorCode code = bank_group_input_prepare(input, &group);
    json_decref(group);
    return bank_error(error, issue(out, code, "group"));
}

/**
 * @brief Kiểm tra tồn tại trong snapshot hiện hành, bind tham số thay vì ghép SQL.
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
    /*
     * Bước 1: Prepare truy vấn, bind tham số đầu dạng chuỗi hoặc ID và bind chuỗi thứ hai nếu có.
     * Bước 2: Step và phân biệt có dòng, không có dòng với mã missing, hoặc lỗi SQLite; luôn finalize.
     */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, query, -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = first ? sqlite3_bind_text(stmt, 1, first, -1, SQLITE_TRANSIENT) : sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK && second) rc = sqlite3_bind_text(stmt, 2, second, -1, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? missing : database_sqlite_error_code(rc);
    sqlite3_finalize(stmt); return code;
}

/**
 * @brief Duyệt riêng các node media đã biết, kiểm tra cả asset tồn tại và kind.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] nodes Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_ASSET_NOT_FOUND khi không tìm thấy tệp trong
 *   phạm vi truy cập; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi
 *   nếu lỗi phát sinh ở đó.
 */
static AppErrorCode media_links(sqlite3 *db, const json_t *nodes)
{
    /*
     * Bước 1: Duyệt node image/audio, kiểm tra asset_version_id tồn tại rồi đối chiếu kind với type.
     * Bước 2: Với node chứa children, kiểm tra đệ quy; dừng ngay khi tham chiếu media sai hoặc truy
     * vấn lỗi.
     */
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
            code = media_links(db, json_object_get(node, "children"));
        if (code != APP_OK) return code;
    }
    return APP_OK;
}

/**
 * @brief Kiểm tra links trên snapshot bên gọi sau khi xác minh cấu trúc, không tự đổi
 *   transaction.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode bank_group_validate_links_tx(sqlite3 *db, const BankGroupInput *input, BankValidation *out, AppError *error)
{
    /* Kiểm tra các liên kết trong cùng giao dịch với thao tác ghi để không dùng kết quả đã cũ. */
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || out->items || out->count) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: kiểm tra thuần trước khi truy vấn; mọi con trỏ JSON sau đó đều đúng kiểu. */
    json_t *group = NULL;
    AppErrorCode code = bank_group_input_prepare(input, &group);
    if (code == APP_OK) code = media_links(db, json_object_get(json_object_get(group, "instructions"), "blocks"));
    for (size_t i = 0; code == APP_OK && i < input->stimulus_count; ++i)
        code = media_links(db, json_object_get(json_object_get(json_array_get(json_object_get(group, "stimuli"), i), "content"), "blocks"));
    /* Bước 2: kiểm tra chủ đề, cặp cấp/dạng và media của từng câu/lựa chọn trong cùng snapshot. */
    for (size_t i = 0; code == APP_OK && i < input->question_count; ++i) {
        const BankQuestionInput *q = &input->questions[i];
        code = exists(db, "SELECT 1 FROM topics WHERE id=?1", q->topic_id, NULL, NULL, APP_INVALID_PAYLOAD);
        if (code == APP_OK && q->jlpt_level != LEVEL_NONE)
            code = exists(db, "SELECT 1 FROM jlpt_level_question_types WHERE jlpt_level=?1 AND question_type=?2",
                0, bank_levels[q->jlpt_level], question_type_string(q->question_type), APP_INVALID_PAYLOAD);
        json_t *question = json_array_get(json_object_get(group, "questions"), i);
        if (code == APP_OK) code = media_links(db, json_object_get(json_object_get(question, "prompt"), "blocks"));
        size_t j; json_t *option;
        json_array_foreach(json_object_get(question, "options"), j, option) {
            if (code != APP_OK) break;
            code = media_links(db, json_object_get(json_object_get(option, "content"), "blocks"));
        }
    }
    json_decref(group);
    return bank_error(error, issue(out, code, "group.links"));
}
