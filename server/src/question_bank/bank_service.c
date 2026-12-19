/* T09.2.2–T09.2.5 - Đinh Văn Phạm Việt: quyền admin và transaction danh mục/đọc/ghi/trạng thái ngân hàng. */
#include "bank_internal.h"
#include <stdlib.h>

/** Mượn chuỗi đã được DTO đọc sở hữu, không sao chép hoặc thay nội dung. */
static StringView borrowed(const OwnedString *text)
{ return (StringView){text->data,text->length}; }

/** So sánh vị trí không dùng phép trừ để tránh tràn số. */
static int stimulus_order(const void *first, const void *second)
{
    int64_t a = ((const BankStimulusInput *)first)->position, b = ((const BankStimulusInput *)second)->position;
    return (a > b) - (a < b);
}

/** Chỉ dọn mảng đã cấp; chuỗi và document vẫn thuộc DTO nguồn. */
void bank_group_edit_free(BankGroupEdit *edit)
{
    if (!edit) return;
    free(edit->stimuli); free(edit->questions); free(edit->options);
    *edit = (BankGroupEdit){0};
}

/** Chuẩn bị input biên tập từ DTO đọc, xem ownership đầy đủ tại question_bank.h. */
AppErrorCode bank_group_prepare_edit(const BankGroupDetail *group, BankGroupEdit *out, AppError *error)
{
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
    if (code == APP_OK) *out = edit;
    else bank_group_edit_free(&edit);
    return bank_error(error, code);
}

/** Chỉ rollback transaction do dịch vụ này đã mở; không phá transaction caller. */
static AppErrorCode begin(ServiceContext *services, const RequestContext *context, int64_t now, bool write, AppError *error)
{
    if (!services || !services->db || !services->sessions || !context) return bank_error(error, APP_INVALID_STATE);
    if (now < 0 || now > NQ_MAX_SAFE_INTEGER) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = write ? database_begin_immediate(services->db) : database_begin_read(services->db);
    if (code != APP_OK) return bank_error(error, code);
    User user = {0};
    code = require_admin_tx(services, context, now, &user, error);
    user_free(&user);
    if (code != APP_OK) database_rollback(services->db);
    return bank_error(error, code);
}

/** COMMIT chỉ khi nghiệp vụ thành công; COMMIT lỗi vẫn phải dọn transaction. */
static AppErrorCode finish(sqlite3 *db, AppErrorCode code, AppError *error)
{
    if (code == APP_OK) code = database_commit(db);
    if (code != APP_OK) database_rollback(db);
    return bank_error(error, code);
}

AppErrorCode bank_list_topics(ServiceContext *services, const RequestContext *context, const Pagination *page,
                             int64_t now, TopicPage *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    TopicPage result = {0};
    code = bank_topics_page_tx(services->db, page, &result, error);
    if (code == APP_OK) code = bank_topics_payload_fits(&result);
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    else topic_page_free(&result);
    return code;
}

/**
 * Điều phối tạo/đổi tên; không giữ JSON hoặc thao tác socket trong service.
 * @param update Chọn UPDATE thay cho INSERT; ID không được tự thay đổi.
 * @return APP_OK sau COMMIT, lỗi trả kết quả rỗng và rollback.
 */
static AppErrorCode write_topic(ServiceContext *services, const RequestContext *context, bool update,
                               int64_t id, StringView name, int64_t now, Topic *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: mở transaction ghi và kiểm tra phiên/role hiện tại trong cùng transaction. */
    AppErrorCode code = begin(services, context, now, true, error);
    if (code != APP_OK) return code;
    Topic result = {0};
    /* Bước 2: repository bind tên/ID, giữ nguyên khóa và các tham chiếu khi đổi tên. */
    code = update ? bank_topic_update_tx(services->db, id, name, &result, error)
                  : bank_topic_insert_tx(services->db, name, &result, error);
    /* Bước 3: dự trù toàn bộ response trước COMMIT, gồm JSON escape và envelope tối đa. */
    if (code == APP_OK) code = bank_topic_fits(&result);
    code = finish(services->db, code, error);
    /* Bước 4: chỉ chuyển quyền sở hữu DTO khi commit thành công. */
    if (code == APP_OK) *out = result;
    else topic_free(&result);
    return code;
}

AppErrorCode bank_create_topic(ServiceContext *services, const RequestContext *context, StringView name,
                              int64_t now, Topic *out, AppError *error)
{ return write_topic(services, context, false, 0, name, now, out, error); }

AppErrorCode bank_update_topic(ServiceContext *services, const RequestContext *context, int64_t id,
                              StringView name, int64_t now, Topic *out, AppError *error)
{ return write_topic(services, context, true, id, name, now, out, error); }

AppErrorCode bank_get_type_catalog(ServiceContext *services, const RequestContext *context, int64_t now,
                                 BankTypeCatalog *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankTypeCatalog result = {0};
    code = bank_type_catalog_tx(services->db, &result, error);
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    else bank_type_catalog_free(&result);
    return code;
}

AppErrorCode bank_list_groups(ServiceContext *services, const RequestContext *context, const BankFilter *filter,
                             int64_t now, BankGroupPage *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: xác minh phiên/role trong snapshot; repository không tự mở transaction. */
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankGroupPage result = {0};
    code = bank_groups_page_tx(services->db, filter, &result, error);
    code = finish(services->db, code, error);
    /* Bước 2: chỉ bàn giao kết quả sau COMMIT, lỗi luôn dọn DTO đọc dở. */
    if (code == APP_OK) *out = result;
    else bank_group_page_free(&result);
    return code;
}

AppErrorCode bank_get_group(ServiceContext *services, const RequestContext *context, int64_t id,
                           int64_t now, BankGroupDetail *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = begin(services, context, now, false, error);
    if (code != APP_OK) return code;
    BankGroupDetail result = {0};
    code = bank_group_load_tx(services->db, id, &result, error);
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    else bank_group_detail_free(&result);
    return code;
}

/**
 * Ghi aggregate với một transaction; không sửa bài làm, snapshot hoặc phát event.
 * @param update Chọn sửa nhóm; nhóm có tham chiếu được sao thành phiên bản mới.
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
    if (update) code = bank_group_is_referenced_tx(services->db, id, &referenced, error);
    if (code == APP_OK) code = bank_group_validate_links_tx(services->db, input, &issues, error);
    bank_validation_free(&issues);
    /* Bước 2: sửa tại chỗ hoặc tạo bản mới; không sửa nội dung nhóm đã được tham chiếu. */
    if (code == APP_OK && update && !referenced) {
        result.group_id = id;
        code = bank_group_update_metadata_tx(services->db, id, input, error);
        if (code == APP_OK) code = bank_group_replace_children_tx(services->db, id, input, error);
    } else if (code == APP_OK) {
        code = bank_group_insert_tx(services->db, input, &result.group_id, error);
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
    if (code == APP_OK) code = bank_group_load_tx(services->db, result.group_id, &detail, error);
    if (code == APP_OK && input->is_active && !detail.readiness.eligible_now) code = APP_INVALID_PAYLOAD;
    if (code == APP_OK) code = bank_group_readback_fits(&detail);
    bank_group_detail_free(&detail);
    /* Bước 4: FK hoãn được kiểm tra tại COMMIT. Chỉ lỗi FK là lỗi nhập, không giấu lỗi DB khác. */
    if (code == APP_OK) {
        code = database_commit(services->db);
        if (code != APP_OK && sqlite3_extended_errcode(services->db) == SQLITE_CONSTRAINT_FOREIGNKEY) code = APP_INVALID_PAYLOAD;
    }
    if (code != APP_OK) database_rollback(services->db);
    else *out = result;
    return bank_error(error, code);
}

/** Tạo nhóm admin nguyên tử, trả BankWriteResult sau COMMIT; contract đầy đủ ở question_bank.h. */
AppErrorCode bank_create_group(ServiceContext *services, const RequestContext *context, const BankGroupInput *input,
    int64_t now, BankWriteResult *out, AppError *error)
{ return write_group(services, context, false, 0, input, now, out, error); }

/** Sửa hoặc tạo phiên bản mới trong cùng transaction, bảo toàn mọi snapshot/bài làm hiện có. */
AppErrorCode bank_update_group(ServiceContext *services, const RequestContext *context, int64_t id,
    const BankGroupInput *input, int64_t now, BankWriteResult *out, AppError *error)
{ return write_group(services, context, true, id, input, now, out, error); }

/** Bật/tắt nhóm nguyên tử và trả summary sau COMMIT; contract đầy đủ tại question_bank.h. */
AppErrorCode bank_set_group_active(ServiceContext *services, const RequestContext *context, int64_t id,
    bool active, int64_t now, BankGroupSummary *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: khóa ghi và xác minh lại phiên/role admin trong transaction này. */
    AppErrorCode code = begin(services, context, now, true, error);
    if (code != APP_OK) return code;
    BankGroupSummary result = {0};
    code = bank_group_set_active_tx(services->db, id, active, error);
    /* Bước 2: đọc view sau khi đặt cờ, vì view loại nhóm tắt khỏi tập sẵn sàng. */
    if (code == APP_OK) code = bank_group_summary_tx(services->db, id, &result, error);
    if (code == APP_OK && active && !result.readiness.eligible_now) code = APP_INVALID_PAYLOAD;
    /* Bước 3: nhóm bật phải vừa frame công khai; transcript lớn không bị tính vào payload thí sinh. */
    if (code == APP_OK && active) code = bank_group_public_fits_tx(services->db, id, error);
    /* Bước 4: lỗi readiness/frame/DB/COMMIT rollback cả cờ; chỉ bàn giao summary đã commit. */
    code = finish(services->db, code, error);
    if (code == APP_OK) *out = result;
    return code;
}
