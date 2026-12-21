/* T09.2.4 - Đinh Văn Phạm Việt: ghi aggregate nhóm trên schema v6, transaction thuộc caller. */
#include "bank_internal.h"
#include <stdlib.h>
#include <string.h>

/** Ánh xạ ràng buộc dữ liệu; lỗi DB khác giữ nguyên, không lộ SQL. */
static AppErrorCode write_result(int rc)
{
    if (rc == SQLITE_DONE || rc == SQLITE_OK) return APP_OK;
    return (rc & 0xff) == SQLITE_CONSTRAINT ? APP_INVALID_PAYLOAD : database_sqlite_error_code(rc);
}

/** Bind view nullable, giữ khác biệt NULL/chuỗi rỗng và giới hạn độ dài bằng API text64. */
static int bind_view(sqlite3_stmt *stmt, int index, StringView text)
{
    if (!text.data) return text.length ? SQLITE_MISMATCH : sqlite3_bind_null(stmt, index);
    return sqlite3_bind_text64(stmt, index, text.data, text.length, SQLITE_TRANSIENT, SQLITE_UTF8);
}

/** Chỉ lưu trường node V1 đã biết, tránh để json_tree coi object mở rộng là node nội dung. */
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
        if (failed) { json_decref(copy); json_decref(items); return NULL; }
        if (json_array_append_new(items, copy)) { json_decref(items); return NULL; }
    }
    return items;
}

/** Chuẩn hóa document JSON trước ghi; statement sao chép byte và không giữ cây JSON. */
static int bind_document(sqlite3_stmt *stmt, int index, StringView text, bool keep_explanation)
{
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
    if (!bytes) return SQLITE_MISMATCH;
    int rc = sqlite3_bind_text(stmt, index, bytes, -1, SQLITE_TRANSIENT);
    free(bytes); return rc;
}

/** Ghi metadata nhóm mới hoặc cũ; không mở/đóng transaction caller. */
static AppErrorCode metadata(sqlite3 *db, int64_t id, const BankGroupInput *input, int64_t *new_id)
{
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, new_id
        ? "INSERT INTO question_groups(instructions_json,transcript,difficulty,is_active) VALUES(?1,?2,?3,?4)"
        : "UPDATE question_groups SET instructions_json=?1,transcript=?2,difficulty=?3,is_active=?4 WHERE id=?5", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = bind_document(stmt, 1, input->instructions_json, false);
    if (rc == SQLITE_OK) rc = bind_view(stmt, 2, input->transcript);
    if (rc == SQLITE_OK) rc = input->difficulty.has_value ? sqlite3_bind_int64(stmt, 3, input->difficulty.value) : sqlite3_bind_null(stmt, 3);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 4, input->is_active);
    if (rc == SQLITE_OK && !new_id) rc = sqlite3_bind_int64(stmt, 5, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = write_result(rc);
    if (code == APP_OK && new_id) {
        int64_t inserted = sqlite3_last_insert_rowid(db);
        if (!bank_id(inserted)) code = APP_INVALID_PAYLOAD;
        else *new_id = inserted;
    }
    sqlite3_finalize(stmt); return code;
}

/** Chèn ngữ liệu; sử dụng position từ input thay vì thứ tự mảng gửi lên. */
static AppErrorCode insert_stimuli(sqlite3 *db, int64_t id, const BankGroupInput *input)
{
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

/** Chèn một câu trước options; FK đáp án đúng được hoãn đến COMMIT của caller. */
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

/** Ghi mọi thành phần con; lỗi không tự rollback để caller quyết định toàn bộ aggregate. */
static AppErrorCode insert_children(sqlite3 *db, int64_t id, const BankGroupInput *input)
{
    AppErrorCode code = insert_stimuli(db, id, input);
    for (size_t i = 0; code == APP_OK && i < input->question_count; ++i) code = insert_question(db, id, &input->questions[i]);
    return code;
}

/** Chèn aggregate và bàn giao ID chưa commit; lỗi để caller rollback toàn bộ, xem question_bank.h. */
AppErrorCode bank_group_insert_tx(sqlite3 *db, const BankGroupInput *input, int64_t *out, AppError *error)
{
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

/** Từ chối ghi tại chỗ nếu nhóm thiếu hoặc đã được bất kỳ đề nào tham chiếu. */
static AppErrorCode editable(sqlite3 *db, int64_t id, const BankGroupInput *input)
{
    bool referenced = false;
    AppErrorCode code = bank_group_is_referenced_tx(db, id, &referenced, NULL);
    if (code == APP_OK && referenced) return APP_INVALID_STATE;
    BankValidation issues = {0};
    if (code == APP_OK) code = bank_group_validate_input(input, &issues, NULL);
    bank_validation_free(&issues); return code;
}

/** Chỉ sửa metadata của nhóm tồn tại chưa được đề tham chiếu, dùng transaction caller. */
AppErrorCode bank_group_update_metadata_tx(sqlite3 *db, int64_t id, const BankGroupInput *input, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    AppErrorCode code = editable(db, id, input);
    if (code == APP_OK) code = metadata(db, id, input, NULL);
    return bank_error(error, code);
}

/** Thay thành phần con và cấp ID câu qua DB; caller phải rollback nếu có lỗi giữa chừng. */
AppErrorCode bank_group_replace_children_tx(sqlite3 *db, int64_t id, const BankGroupInput *input, AppError *error)
{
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
