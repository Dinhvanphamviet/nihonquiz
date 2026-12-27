/**
 * @file exam_questions.c
 * @author Nguyễn Minh Quân
 * @brief Đọc trang câu của đúng lượt thi từ snapshot, lọc đáp án đúng theo quyền xem lại.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Đọc snapshot, quản lý đáp án, nộp bài, chấm điểm và xử lý thời hạn.
 */

#include "exam_internal.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief Kiểm tra nội dung có cấu trúc.
 * @par Luồng gọi
 * read_options() / read_question() / read_stimuli() → document().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra kiểu object (json_is_object).
 * Bước 2: Kiểm tra kiểu mảng (json_is_array).
 * Bước 3: Đọc trường dữ liệu JSON (json_object_get).
 * Bước 4: Mã hóa tài liệu JSON vào chuỗi riêng (json_dumps).
 *
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool document(json_t *value, ContentDocument *out)
{
    if (!json_is_object(value) || !json_is_array(json_object_get(value, "blocks"))) return false;
    char *text = json_dumps(value, JSON_COMPACT);
    if (!text) return false;
    out->json = (OwnedString){text, strlen(text)};
    return true;
}

/**
 * @brief Kiểm tra chuỗi.
 * @par Luồng gọi
 * read_question() / read_assets() / read_stimuli() → string().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra giá trị null (json_is_null).
 * Bước 2: Kiểm tra kiểu chuỗi (json_is_string).
 * Bước 3: Sao chép dữ liệu vào OwnedString của kết quả (exam_copy).
 *
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @param[in] nullable Giá trị có thể không có do bên gọi truyền vào.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool string(json_t *value, OwnedString *out, bool nullable)
{
    if (nullable && json_is_null(value)) return true;
    return json_is_string(value) && exam_copy(out, json_string_value(value), json_string_length(value));
}

/**
 * @brief Kiểm tra dương.
 * @par Luồng gọi
 * read_options() / read_question() / read_assets() → positive().
 *
 * @par Các bước xử lý
 * Bước 1: Đọc trường dữ liệu JSON (json_object_get).
 * Bước 2: Lấy giá trị số nguyên đã kiểm tra (json_integer_value).
 * Bước 3: Kiểm tra kiểu số nguyên (json_is_integer).
 *
 * @param[in] object Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in] key Chuỗi hoặc dãy byte khóa do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool positive(json_t *object, const char *key, int64_t *out)
{
    json_t *value = json_object_get(object, key);
    *out = json_integer_value(value);
    return json_is_integer(value) && *out > 0 && *out <= NQ_MAX_SAFE_INTEGER;
}

/**
 * @brief Đọc các phương án.
 * @par Luồng gọi
 * read_question() → read_options().
 *
 * @par Các bước xử lý
 * Bước 1: Lấy số phần tử của mảng (json_array_size).
 * Bước 2: Cấp phát DTO và khởi tạo các trường bằng 0 (calloc).
 * Bước 3: Đọc phần tử theo vị trí (json_array_get).
 * Bước 4: Đọc trường dữ liệu JSON (json_object_get).
 * Bước 5: Kiểm tra giá trị null (json_is_null).
 *
 * @param[in] values Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in,out] question Giá trị câu hỏi của bên gọi, được cập nhật trong lượt này.
 * @return true khi hoàn thành việc đọc hoặc ghi được yêu cầu; false khi không thể hoàn thành.
 */
static bool read_options(json_t *values, ExamQuestion *question)
{
    size_t count = json_array_size(values);
    if (!count) return false;
    question->options = calloc(count, sizeof *question->options);
    if (!question->options) return false;
    for (size_t i = 0; i < count; ++i) {
        json_t *value = json_array_get(values, i);
        json_t *content = json_object_get(value, "content");
        QuestionOption *item = &question->options[question->option_count++];
        const char *kind = json_string_value(json_object_get(value, "presentation"));
        if (!positive(value, "position", &item->position) || !kind) return false;
        if (!strcmp(kind, "number_only") && json_is_null(content)) item->presentation = OPTION_NUMBER_ONLY;
        else if (strcmp(kind, "content") || !document(content, &item->content)) return false;
    }
    return true;
}

/**
 * @brief Đọc một câu từ snapshot, lọc lời giải theo quyền xem lại.
 * @par Luồng gọi
 * read_item() → read_question().
 *
 * @param[in] value Bản JSON riêng vừa giải mã từ SQLite.
 * @param[in] review Quyền xem lại đã được service xác nhận.
 * @param[out] question Câu đã gán vị trí toàn đề, thuộc trang đang dựng.
 * @return false nếu bản chụp không đầy đủ hoặc không thể cấp phát.
 */
static bool read_question(json_t *value, bool review, ExamQuestion *question)
{
    /* Bước 1: Xác định cấp độ và dạng câu từ bản chụp. */
    const int level = exam_enum(json_string_value(json_object_get(value, "jlpt_level")), exam_levels, 6);
    question->jlpt_level = level < 0 ? LEVEL_NONE : (JlptLevel)level;
    question->question_type = exam_type(json_string_value(json_object_get(value, "question_type")));
    json_t *prompt = json_object_get(value, "prompt");
    if (!json_is_object(prompt)) return false;
    json_t *explanation = json_object_get(prompt, "explanation");
    /* Chỉ đưa đáp án đúng và giải thích vào dữ liệu lúc được phép xem lại. Trường giải thích
     * được bỏ khỏi prompt để đường làm bài không gửi nhầm.
     */
    if (review && (!positive(value, "correct_option_position", &question->correct_option_position) ||
        (json_is_string(explanation) && !string(explanation, &question->explanation, false)))) return false;
    json_object_del(prompt, "explanation");
    if (!document(prompt, &question->prompt) ||
        !string(json_object_get(value, "target_ref_id"), &question->target_ref_id, true) ||
        !read_options(json_object_get(value, "options"), question)) return false;
    return true;
}

/**
 * @brief Đọc <code>assets</code>.
 * @par Luồng gọi
 * read_item() → read_assets().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra kiểu mảng (json_is_array).
 * Bước 2: Lấy số phần tử của mảng (json_array_size).
 * Bước 3: Cấp phát DTO và khởi tạo các trường bằng 0 (calloc).
 * Bước 4: Đọc phần tử theo vị trí (json_array_get).
 * Bước 5: Đọc trường dữ liệu JSON (json_object_get).
 *
 * @param[in] values Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in,out] entry Giá trị câu hỏi của bên gọi, được cập nhật trong lượt này.
 * @return true khi hoàn thành việc đọc hoặc ghi được yêu cầu; false khi không thể hoàn thành.
 */
static bool read_assets(json_t *values, ExamItem *entry)
{
    if (!json_is_array(values)) return false;
    size_t count = json_array_size(values);
    if (!count) return true;
    entry->assets = calloc(count, sizeof *entry->assets);
    if (!entry->assets) return false;
    for (size_t i = 0; i < count; ++i) {
        json_t *value = json_array_get(values, i);
        AssetMetadata *asset = &entry->assets[entry->asset_count++];
        json_t *hash = json_object_get(value, "sha256");
        const char *kind = json_string_value(json_object_get(value, "kind"));
        if (!kind || (strcmp(kind, "audio") && strcmp(kind, "image")) ||
            json_string_length(hash) != 64 ||
            !positive(value, "byte_size", &asset->byte_size) ||
            !string(json_object_get(value, "id"), &asset->id, false) ||
            !string(json_object_get(value, "media_type"), &asset->media_type, false)) return false;
        asset->kind = !strcmp(kind, "audio") ? ASSET_AUDIO : ASSET_IMAGE;
        memcpy(asset->sha256, json_string_value(hash), 64);
    }
    return true;
}

/**
 * @brief Đọc ngữ liệu.
 * @par Luồng gọi
 * read_item() → read_stimuli().
 *
 * @par Các bước xử lý
 * Bước 1: Kiểm tra kiểu mảng (json_is_array).
 * Bước 2: Lấy số phần tử của mảng (json_array_size).
 * Bước 3: Cấp phát DTO và khởi tạo các trường bằng 0 (calloc).
 * Bước 4: Đọc phần tử theo vị trí (json_array_get).
 * Bước 5: Đọc trường dữ liệu JSON (json_object_get).
 *
 * @param[in] values Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @param[in,out] entry Giá trị câu hỏi của bên gọi, được cập nhật trong lượt này.
 * @return true khi hoàn thành việc đọc hoặc ghi được yêu cầu; false khi không thể hoàn thành.
 */
static bool read_stimuli(json_t *values, ExamItem *entry)
{
    if (!json_is_array(values)) return false;
    size_t count = json_array_size(values);
    if (!count) return true;
    entry->stimuli = calloc(count, sizeof *entry->stimuli);
    if (!entry->stimuli) return false;
    for (size_t i = 0; i < count; ++i) {
        json_t *value = json_array_get(values, i);
        Stimulus *item = &entry->stimuli[entry->stimulus_count++];
        if (!positive(value, "position", &item->position) ||
            !string(json_object_get(value, "label"), &item->label, true) ||
            !document(json_object_get(value, "content"), &item->content)) return false;
    }
    return true;
}

/**
 * @brief Đọc câu hỏi.
 * @par Luồng gọi
 * repo_exam_questions_page_tx() → read_item().
 *
 * @par Các bước xử lý
 * Bước 1: Đọc trường dữ liệu JSON (json_object_get).
 * Bước 2: Giảm tham chiếu JSON tạm (json_decref).
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] review Giá trị <code>review</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return true khi hoàn thành việc đọc hoặc ghi được yêu cầu; false khi không thể hoàn thành.
 */
static bool read_item(sqlite3_stmt *stmt, bool review, ExamItem *out)
{
    out->question.position = sqlite3_column_int64(stmt, 0);
    const char *text = (const char *)sqlite3_column_text(stmt, 1);
    /* Dùng đúng số byte SQLite trả về. json_loadb tạo cây JSON để đọc bài, câu và media, rồi giảm
     * tham chiếu khi đã dựng phần kết quả.
     */
    json_t *value = text ? json_loadb(text, (size_t)sqlite3_column_bytes(stmt, 1), JSON_REJECT_DUPLICATES, NULL) : NULL;
    bool ok = value && document(json_object_get(value, "instructions"), &out->instructions) &&
        read_stimuli(json_object_get(value, "stimuli"), out) &&
        read_question(value, review, &out->question) &&
        read_assets(json_object_get(value, "assets"), out);
    json_decref(value);
    return ok;
}

/**
 * @brief Đọc trang câu theo vị trí toàn đề của đúng lượt làm trong giao dịch hiện tại.
 * @par Luồng gọi
 * service_exam_get_section() → repo_exam_questions_page_tx() → repo_exam_sections_load_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] user_id ID tài khoản mà thao tác đang áp dụng.
 * @param[in] in ID bài, vị trí phần và mốc trang câu do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận các câu thuộc một trang của phần thi khi thao tác
 *   có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_SECTION_NOT_ACTIVE khi
 *   phần thi không mở; APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước
 *   được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_exam_questions_page_tx(ServiceContext *services, int64_t user_id, const QuestionPageInput *in, QuestionPage *out, AppError *error)
{
    if (!exam_has_tx(services)) return exam_error(error, APP_INVALID_STATE);
    if (!in || !out || in->exam_id <= 0 || in->section_position <= 0 ||
        in->after_position < 0 || in->limit < 1 || in->limit > 100)
        return exam_error(error, APP_INVALID_PAYLOAD);
    SectionList sections = {0};
    AppErrorCode code = repo_exam_sections_load_tx(services, in->exam_id, &sections, NULL);
    if (code != APP_OK) return exam_error(error, code);
    QuestionPage result = {.exam_id = in->exam_id};
    if ((uint64_t)in->section_position > sections.count) code = APP_SECTION_NOT_ACTIVE;
    else result.section = sections.items[in->section_position - 1];
    section_list_free(&sections);
    if (code != APP_OK) return exam_error(error, code);
    result.items = calloc((size_t)in->limit, sizeof *result.items);
    if (!result.items) return exam_error(error, APP_INTERNAL_ERROR);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    /* Vị trí được đánh số trước khi lọc phần và cursor, trùng khóa lưu đáp án.
     * Dùng cả mã bài và người làm để đọc bản đề đã lưu cho thành viên này. Tầng dựng dữ liệu chỉ
     * đưa đáp án đúng vào phản hồi ở chế độ xem lại.
     */
    int rc = sqlite3_prepare_v2(services->db,
        "SELECT position,payload_json FROM attempt_questions WHERE exam_id=?1 AND user_id=?5 "
        "AND section_position=?2 AND position>?3 ORDER BY position LIMIT ?4", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, in->exam_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, in->section_position);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, in->after_position);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, in->limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 5, user_id);
    if (rc == SQLITE_OK)
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            /* Đọc thêm một dòng để biết còn trang sau. Cursor lấy vị trí câu cuối đã gửi, vì
             * client cần bắt đầu sau câu đó.
             */
            if (result.count == (size_t)in->limit) {
                result.next_after_position = (NullableInt){true, result.items[result.count - 1].question.position};
                rc = SQLITE_DONE;
                break;
            }
            if (!read_item(stmt, in->review, &result.items[result.count++])) { rc = SQLITE_ERROR; break; }
        }
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    code = exam_sql(rc);
    if (code == APP_OK) *out = result;
    else question_page_free(&result);
    return exam_error(error, code);
}
