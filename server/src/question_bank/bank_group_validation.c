/* T09.2.4 - Đinh Văn Phạm Việt: kiểm tra aggregate ngân hàng, không xử lý socket. */
#include "bank_internal.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/** Giữ nguyên lỗi nhập đã biết; NULL từ thao tác JSON hợp lệ là lỗi cấp phát. */
static json_t *allocated(json_t *value, AppErrorCode *code)
{
    if (!value && *code == APP_OK) *code = APP_INTERNAL_ERROR;
    return value;
}

/** Xác minh UTF-8/NUL trước cấp phát để không gộp chuỗi sai với lỗi bộ nhớ. */
static json_t *text_view(StringView value, AppErrorCode *code)
{
    if (*code != APP_OK) return NULL;
    if (!bank_text_valid(value)) { *code = APP_INVALID_PAYLOAD; return NULL; }
    return allocated(value.data ? json_stringn(value.data, value.length) : json_null(), code);
}

/** Parse document độc lập; codec T03 kiểm tra tiếp nodes, Unicode và miền số. */
static json_t *document_view(StringView value, AppErrorCode *code)
{
    if (*code != APP_OK) return NULL;
    if (!value.data || memchr(value.data, 0, value.length)) { *code = APP_INVALID_PAYLOAD; return NULL; }
    json_error_t error = {0};
    /* Jansson có nhánh lex báo syntax khi malloc lỗi; ENOMEM của allocator POSIX giữ nguyên nguyên nhân. */
    int saved_errno = errno; errno = 0;
    json_t *document = json_loadb(value.data, value.length, JSON_REJECT_DUPLICATES, &error);
    int parse_errno = errno; errno = saved_errno;
    if (!document) {
        enum json_error_code reason = json_error_code(&error);
        *code = parse_errno == ENOMEM || reason == json_error_out_of_memory || reason == json_error_unknown
            ? APP_INTERNAL_ERROR : APP_INVALID_PAYLOAD;
    }
    return document;
}

/** Dựng options từ input C; không sửa hoặc giữ con trỏ của caller. */
static json_t *input_options(const BankQuestionInput *question, AppErrorCode *code)
{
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
        if (!item) goto fail;
        if (json_array_append_new(items, item)) { *code = APP_INTERNAL_ERROR; goto fail; }
    }
    return items;
fail:
    json_decref(items); return NULL;
}

/** Dựng aggregate wire để dùng lại kiểm tra kiểu/nodes của T03. */
static json_t *input_json(const BankGroupInput *input, AppErrorCode *code)
{
    if (!input || (input->stimulus_count && !input->stimuli) || (input->question_count && !input->questions)
        || input->stimulus_count > NQ_MAX_FRAME_BYTES || input->question_count > NQ_MAX_FRAME_BYTES) {
        *code = APP_INVALID_PAYLOAD; return NULL;
    }
    json_t *stimuli = allocated(json_array(), code), *questions = allocated(json_array(), code), *group = NULL;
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

/** Vị trí là hoán vị 1..count; chấp nhận mảng gửi không theo thứ tự, không cho trùng/lỗ. */
static AppErrorCode positions(const json_t *items)
{
    size_t count = json_array_size(items);
    bool *seen = calloc(count ? count : 1, sizeof *seen);
    if (!seen) return APP_INTERNAL_ERROR;
    size_t i; json_t *item; AppErrorCode code = APP_OK;
    json_array_foreach(items, i, item) {
        json_int_t position = json_integer_value(json_object_get(item, "position"));
        if (position < 1 || (uint64_t)position > count || seen[position - 1]) { code = APP_INVALID_PAYLOAD; break; }
        seen[position - 1] = true;
    }
    free(seen); return code;
}

/** Thu ID target theo nguồn tài liệu; không duyệt trường mở rộng chưa biết của V1. */
static AppErrorCode collect_refs(const json_t *nodes, json_t *refs, int64_t source, unsigned depth)
{
    if (depth > 128) return APP_INVALID_PAYLOAD;
    size_t i; json_t *node;
    json_array_foreach(nodes, i, node) {
        const char *type = json_string_value(json_object_get(node, "type"));
        if (!strcmp(type, "marked_text") || !strcmp(type, "blank") || !strcmp(type, "star")) {
            const char *id = json_string_value(json_object_get(node, "id"));
            StringView trimmed = {0};
            if (bank_name_normalize((StringView){id, strlen(id)}, &trimmed) != APP_OK || json_object_get(refs, id))
                return APP_INVALID_PAYLOAD;
            json_t *ref = json_pack("{s:I,s:s}", "source", (json_int_t)source, "type", type);
            if (!ref || json_object_set_new(refs, id, ref)) return APP_INTERNAL_ERROR;
        }
        const json_t *children = json_object_get(node, "children");
        if (!strcmp(type, "paragraph") || !strcmp(type, "table") || !strcmp(type, "table_row") || !strcmp(type, "table_cell")) {
            AppErrorCode code = collect_refs(children, refs, source, depth + 1);
            if (code != APP_OK) return code;
        }
    }
    return APP_OK;
}

/** Kiểm tra thứ tự, options không rỗng và target liên kết đúng stimulus/prompt của câu. */
static AppErrorCode structure(const json_t *group)
{
    const json_t *stimuli = json_object_get(group, "stimuli"), *questions = json_object_get(group, "questions");
    AppErrorCode code = positions(stimuli);
    if (code == APP_OK) code = positions(questions);
    if (code != APP_OK) return code;
    json_t *refs = json_object();
    if (!refs) return APP_INTERNAL_ERROR;
    /* Bước 1: thu ID trên mọi document, phát hiện trùng cả giữa các câu/lựa chọn. */
    code = collect_refs(json_object_get(json_object_get(group, "instructions"), "blocks"), refs, -2, 0);
    size_t i; json_t *item;
    json_array_foreach(stimuli, i, item) {
        if (code != APP_OK) break;
        if (!json_array_size(json_object_get(json_object_get(item, "content"), "blocks"))) { code = APP_INVALID_PAYLOAD; break; }
        code = collect_refs(json_object_get(json_object_get(item, "content"), "blocks"), refs, -1, 0);
    }
    /* Bước 2: xác minh options và lưu nguồn prompt theo chỉ số câu của input. */
    json_array_foreach(questions, i, item) {
        if (code != APP_OK) break;
        const json_t *options = json_object_get(item, "options");
        json_int_t correct = json_integer_value(json_object_get(item, "correct_option_position"));
        code = positions(options);
        if (code != APP_OK) break;
        if (correct < 1 || (uint64_t)correct > json_array_size(options)) { code = APP_INVALID_PAYLOAD; break; }
        code = collect_refs(json_object_get(json_object_get(item, "prompt"), "blocks"), refs, (int64_t)i, 0);
        size_t j; json_t *option;
        json_array_foreach(options, j, option) {
            if (code != APP_OK) break;
            const json_t *content = json_object_get(option, "content");
            if (!json_is_null(content)) {
                const json_t *blocks = json_object_get(content, "blocks");
                if (!json_array_size(blocks)) { code = APP_INVALID_PAYLOAD; break; }
                code = collect_refs(blocks, refs, -2, 0);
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
        if (!ref || (source != -1 && source != (int64_t)i)
            || (type && !strcmp(type, "sentence_composition") && (source != (int64_t)i || strcmp(node, "star")))
            || (type && !strcmp(type, "text_grammar") && (source != -1 || strcmp(node, "blank")))) code = APP_INVALID_PAYLOAD;
    }
    json_decref(refs); return code;
}

/** Kiểm tra NUL trong cây Jansson đã xác minh UTF-8 khi tạo/parse; không cấp phát. */
static bool no_nul(const json_t *value)
{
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

/** Dùng validator payload T03 trên cây đã parse, giữ nguyên nguyên nhân lỗi cấp phát. */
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

/** Ghi một lỗi kiểm tra sở hữu chuỗi; caller giải phóng kể cả khi validator trả lỗi. */
static AppErrorCode issue(BankValidation *out, AppErrorCode code, const char *field)
{
    if (code == APP_OK || code == APP_INTERNAL_ERROR || code == APP_SERVER_BUSY) return code;
    const char *message = code == APP_ASSET_NOT_FOUND ? "Media version does not exist" : "Invalid question bank input";
    BankIssue *item = calloc(1, sizeof *item);
    if (!item) return APP_INTERNAL_ERROR;
    item->field.length = strlen(field); item->message.length = strlen(message);
    item->field.data = malloc(item->field.length + 1); item->message.data = malloc(item->message.length + 1);
    out->items = item; out->count = 1;
    if (!item->field.data || !item->message.data) { bank_validation_free(out); return APP_INTERNAL_ERROR; }
    memcpy(item->field.data, field, item->field.length + 1); memcpy(item->message.data, message, item->message.length + 1);
    return code;
}

/** Kiểm tra thuần; issues thuộc caller kể cả khi lỗi, xem contract question_bank.h. */
AppErrorCode bank_group_validate_input(const BankGroupInput *input, BankValidation *out, AppError *error)
{
    if (!out || out->items || out->count) return bank_error(error, APP_INVALID_PAYLOAD);
    json_t *group = NULL;
    AppErrorCode code = bank_group_input_prepare(input, &group);
    json_decref(group);
    return bank_error(error, issue(out, code, "group"));
}

/** Kiểm tra tồn tại trong snapshot hiện hành, bind tham số thay vì ghép SQL. */
static AppErrorCode exists(sqlite3 *db, const char *query, int64_t id, const char *first, const char *second, AppErrorCode missing)
{
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, query, -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = first ? sqlite3_bind_text(stmt, 1, first, -1, SQLITE_TRANSIENT) : sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK && second) rc = sqlite3_bind_text(stmt, 2, second, -1, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? missing : database_sqlite_error_code(rc);
    sqlite3_finalize(stmt); return code;
}

/** Duyệt riêng các node media đã biết, kiểm tra cả asset tồn tại và kind. */
static AppErrorCode media_links(sqlite3 *db, const json_t *nodes)
{
    size_t i; json_t *node;
    json_array_foreach(nodes, i, node) {
        const char *type = json_string_value(json_object_get(node, "type"));
        AppErrorCode code = APP_OK;
        if (!strcmp(type, "image") || !strcmp(type, "audio")) {
            const char *id = json_string_value(json_object_get(node, "asset_version_id"));
            code = exists(db, "SELECT 1 FROM assets WHERE id=?1", 0, id, NULL, APP_ASSET_NOT_FOUND);
            if (code == APP_OK) code = exists(db, "SELECT 1 FROM assets WHERE id=?1 AND kind=?2", 0, id, type, APP_INVALID_PAYLOAD);
        } else if (!strcmp(type, "paragraph") || !strcmp(type, "table") || !strcmp(type, "table_row") || !strcmp(type, "table_cell"))
            code = media_links(db, json_object_get(node, "children"));
        if (code != APP_OK) return code;
    }
    return APP_OK;
}

/** Kiểm tra links trên snapshot caller sau khi xác minh cấu trúc, không tự đổi transaction. */
AppErrorCode bank_group_validate_links_tx(sqlite3 *db, const BankGroupInput *input, BankValidation *out, AppError *error)
{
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
