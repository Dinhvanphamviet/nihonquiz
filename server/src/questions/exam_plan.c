/**
 * @file exam_plan.c
 * @author Nguyễn Minh Quân
 * @brief Điều phối kiểm cấu hình, ghép snapshot, kiểm giới hạn frame và tạo phiên bản đề.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Danh mục cấu hình, chọn câu đơn và ghép snapshot đề theo quota.
 */

#include "questions_internal.h"

#include <stdlib.h>
#include <string.h>

/**
 * @brief Kiểm tra caller đang giữ transaction SQLite.
 * @par Luồng gọi
 * service_exam_config_validate_tx() / service_exam_plan_build_tx() / repo_exam_plan_store_tx() → transaction_open().
 *
 * @param[in] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server
 *   do bên gọi cung cấp.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool transaction_open(const ServiceContext *services)
{
    /*
     * Bước 1: Kiểm tra services và DB tồn tại trước khi gọi SQLite.
     * Bước 2: Trả true khi autocommit bị tắt, nghĩa là caller đang giữ một giao dịch.
     */
    return services && services->db && !sqlite3_get_autocommit(services->db);
}

/**
 * @brief Kiểm tra danh mục <code>entry</code>.
 * @par Luồng gọi
 * service_exam_config_validate_tx() → check_catalog_entry().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] sql Chuỗi SQL do bên gọi chọn cho truy vấn này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] level Chuỗi hoặc dãy byte cấp JLPT do bên gọi cung cấp.
 * @param[in] type Chuỗi hoặc dãy byte kiểu do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode check_catalog_entry(sqlite3 *db, const char *sql, int64_t id,
                                       const char *level, const char *type)
{
    /*
     * Bước 1: Prepare truy vấn, bind level hoặc ID vào tham số 1 và type vào tham số 2 nếu có.
     * Bước 2: Step rồi finalize; có dòng trả APP_OK, không dòng trả lỗi payload, lỗi DB được ánh xạ
     * riêng.
     */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc == SQLITE_OK) {
        rc = level ? sqlite3_bind_text(stmt, 1, level, -1, SQLITE_STATIC)
                   : sqlite3_bind_int64(stmt, 1, id);
    }
    if (rc == SQLITE_OK && type) rc = sqlite3_bind_text(stmt, 2, type, -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) return APP_INVALID_PAYLOAD;
    return rc == SQLITE_ROW ? APP_OK : questions_db_result(rc);
}

/**
 * @brief Chuẩn hóa cấu hình và kiểm tra catalog trong transaction của bên gọi. out sở hữu bản
 *   sao quota; dùng exam_config_free. Số lượng trong kho được kiểm tra khi ghép đề.
 * @par Luồng gọi
 * service_exam_plan_build_tx() → service_exam_config_validate_tx() → service_exam_sections_build_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] input Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi cung
 *   cấp.
 * @param[out] out Ô của bên gọi nhận cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn
 *   câu khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_config_validate_tx(ServiceContext *services, const ExamConfig *input,
                                    ExamConfig *out, AppError *error)
{
    /* Bước 1: Kiểm tra ngữ cảnh giao dịch, dạng đề và chế độ chọn. Đề JLPT cần cấp N cụ thể và
     * dùng số lượng theo độ khó.
     */
    if (!transaction_open(services)) return questions_result(error, APP_INVALID_STATE);
    if (!input || !out || (input->exam_format != FORMAT_CUSTOM && input->exam_format != FORMAT_JLPT) ||
        (input->selection_mode != SELECT_TOTAL && input->selection_mode != SELECT_BY_TYPE) ||
        (input->jlpt_level != LEVEL_NONE && !jlpt_level_name(input->jlpt_level)))
        return questions_result(error, APP_INVALID_PAYLOAD);
    const char *level = jlpt_level_name(input->jlpt_level);
    if ((input->exam_format == FORMAT_JLPT && (!level || input->selection_mode != SELECT_TOTAL)) ||
        (input->selection_mode == SELECT_BY_TYPE && (!level || !input->type_quotas || !input->type_quota_count)) ||
        (input->selection_mode == SELECT_TOTAL && (input->type_quota_count || input->type_quotas)))
        return questions_result(error, APP_INVALID_PAYLOAD);

    /* Bước 2: Cộng số câu trong năm ô độ khó. Kiểm tra thêm chủ đề nếu cấu hình có lọc theo chủ
     * đề.
     */
    int64_t total = 0;
    for (int i = 0; i < 5; ++i) {
        const int64_t quantity = input->difficulty_quotas[i];
        if (quantity < 0 || quantity > NQ_MAX_SAFE_INTEGER - total)
            return questions_result(error, APP_INVALID_PAYLOAD);
        total += quantity;
    }
    if ((input->selection_mode == SELECT_TOTAL) != (total > 0))
        return questions_result(error, APP_INVALID_PAYLOAD);
    if (input->topic_id.has_value) {
        if (input->topic_id.value <= 0 || input->topic_id.value > NQ_MAX_SAFE_INTEGER)
            return questions_result(error, APP_INVALID_PAYLOAD);
        AppErrorCode code = check_catalog_entry(services->db, "SELECT 1 FROM topics WHERE id=?1",
                                                input->topic_id.value, NULL, NULL);
        if (code != APP_OK) return questions_result(error, code);
    }

    /* Mỗi dạng có tối đa sáu quota khác nhau: wildcard và năm độ khó. */
    /* Bước 3: Với cấu hình theo dạng câu, kiểm tra cặp dạng câu và độ khó. Chỉ số 0 đại diện cho
     * trường hợp để trống độ khó.
     */
    bool seen[QUESTION_LISTENING_INTEGRATED + 1][6] = {{false}};
    for (size_t i = 0; i < input->type_quota_count; ++i) {
        const TypeQuota *quota = &input->type_quotas[i];
        const char *type = question_type_string(quota->question_type);
        if (!type || quota->quantity <= 0 || quota->quantity > NQ_MAX_SAFE_INTEGER - total ||
            (quota->difficulty.has_value && (quota->difficulty.value < 1 || quota->difficulty.value > 5)))
            return questions_result(error, APP_INVALID_PAYLOAD);
        const size_t difficulty = quota->difficulty.has_value ? (size_t)quota->difficulty.value : 0;
        if (seen[quota->question_type][difficulty]) return questions_result(error, APP_INVALID_PAYLOAD);
        seen[quota->question_type][difficulty] = true;
        total += quota->quantity;
        AppErrorCode code = check_catalog_entry(services->db,
            "SELECT 1 FROM jlpt_level_question_types WHERE jlpt_level=?1 AND question_type=?2",
            0, level, type);
        if (code != APP_OK) return questions_result(error, code);
    }

    /* Bước 4: Dựng các phần để xác định thời lượng chuẩn. Sao chép mảng quota để cấu hình kết quả
     * có vùng nhớ riêng.
     */
    SectionList sections = {0};
    AppErrorCode code = service_exam_sections_build_tx(services, input, &sections, error);
    if (code != APP_OK) return code;
    const Section *last = &sections.items[sections.count - 1];
    ExamConfig result = *input;
    result.duration_seconds = (NullableInt){ true, last->start_offset_seconds + last->duration_seconds };
    section_list_free(&sections);
    if (result.type_quota_count) {
        size_t bytes = result.type_quota_count * sizeof *result.type_quotas;
        result.type_quotas = malloc(bytes);
        if (!result.type_quotas) return questions_result(error, APP_INTERNAL_ERROR);
        memcpy(result.type_quotas, input->type_quotas, bytes);
    }
    *out = result;
    return questions_result(error, APP_OK);
}

/**
 * @brief Sao chép bản dữ liệu cố định.
 * @par Luồng gọi
 * service_exam_plan_build_tx() / store_room_version() → copy_snapshot().
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] entry_id Giá trị ID câu do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INSUFFICIENT_QUESTIONS khi kho không đủ câu
 *   phù hợp; APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu
 *   lỗi phát sinh ở đó.
 */
static AppErrorCode copy_snapshot(sqlite3_stmt *stmt, int64_t entry_id, OwnedString *out)
{
    int rc = sqlite3_reset(stmt);
    /* Bước 1: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, entry_id);
    /* Bước 2: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) return APP_INSUFFICIENT_QUESTIONS;
    if (rc != SQLITE_ROW) return questions_db_result(rc);
    const char *json = (const char *)sqlite3_column_text(stmt, 0);
    const size_t length = (size_t)sqlite3_column_bytes(stmt, 0);
    if (!json) return APP_INTERNAL_ERROR;
    char *copy = malloc(length + 1);
    if (!copy) return APP_INTERNAL_ERROR;
    memcpy(copy, json, length + 1);
    *out = (OwnedString){ copy, length };
    return APP_OK;
}

/**
 * @brief Tính tổng câu hỏi.
 * @par Luồng gọi
 * service_exam_plan_build_tx() / draw_room_version() → tally_question().
 *
 * @param[in] candidates Các câu đủ điều kiện từ kho do bên gọi cung cấp.
 * @param[in] entry_id Giá trị ID câu do bên gọi truyền vào.
 * @param[in,out] plan Kế hoạch ghép gồm phần thi và payload cố định của từng câu do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode tally_question(const CandidateList *candidates, int64_t entry_id, ExamPlan *plan)
{
    /*
     * Bước 1: Tìm nhị phân entry_id trên danh sách ứng viên đã sắp theo ID.
     * Bước 2: Từ chối câu không có hoặc tổng số câu bị tràn miền an toàn.
     * Bước 3: Cộng question_count và số câu từng độ khó của câu vào plan.
     */
    /* Repository trả ứng viên theo entry_id. */
    size_t low = 0, high = candidates->count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (candidates->items[middle].entry_id < entry_id) low = middle + 1;
        else high = middle;
    }
    if (low == candidates->count || candidates->items[low].entry_id != entry_id)
        return APP_INTERNAL_ERROR;
    const QuestionCandidate *candidate = &candidates->items[low];
    if (candidate->difficulty < 1 || candidate->difficulty > 5) return APP_INVALID_PAYLOAD;
    ++plan->question_count;
    ++plan->difficulty_counts[candidate->difficulty - 1];
    return APP_OK;
}

/**
 * @brief Đọc kho hiện tại, ghép đề và tạo snapshot. Caller giữ transaction và sở hữu out khi
 *   thành công.
 * @par Luồng gọi
 * service_start_practice() / service_room_create() / service_room_start() → service_exam_plan_build_tx() → service_exam_config_validate_tx() → service_exam_sections_build_tx() → repo_question_candidates_load_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] input Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi cung
 *   cấp.
 * @param[out] out Ô của bên gọi nhận kế hoạch ghép gồm phần thi và payload cố định của từng
 *   câu khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_plan_build_tx(ServiceContext *services, const ExamConfig *input, ExamPlan *out, AppError *error)
{
    if (!transaction_open(services)) return questions_result(error, APP_INVALID_STATE);
    if (!out) return questions_result(error, APP_INVALID_PAYLOAD);
    ExamConfig config = {0};
    SectionList sections = {0};
    CandidateList candidates = {0};
    QuestionSelection selected = {0};
    ExamPlan plan = {0};
    /* Bước 1: Chuẩn hóa cấu hình rồi dựng danh sách phần thi, gồm thứ tự và thời lượng từng phần. */
    AppErrorCode code = service_exam_config_validate_tx(services, input, &config, NULL);
    if (code == APP_OK) code = service_exam_sections_build_tx(services, &config, &sections, NULL);
    /* Tải ứng viên thỏa cấu hình, kèm số câu ở từng độ khó của câu. */
    if (code == APP_OK) code = repo_question_candidates_load_tx(services, &config, &sections, &candidates, NULL);
    /* Bước 2: Chọn nguyên câu theo số lượng yêu cầu. Một câu đọc hiểu có thể chứa đoạn văn và
     * nhiều câu, nên không tách từng câu ra để bốc.
     */
    if (code == APP_OK) {
        code = config.selection_mode == SELECT_TOTAL
            ? select_questions_total(&candidates, config.difficulty_quotas, sections.count, &selected, NULL)
            : select_questions_by_type(&candidates, config.type_quotas, config.type_quota_count, &selected, NULL);
    }
    if (code == APP_OK) {
        plan.sections = sections.items;
        plan.section_count = sections.count;
        sections = (SectionList){0};
        plan.snapshots = calloc(selected.count, sizeof *plan.snapshots);
        if (!plan.snapshots) code = APP_INTERNAL_ERROR;
    }
    sqlite3_stmt *stmt = NULL;
    if (code == APP_OK)
        code = questions_db_result(sqlite3_prepare_v2(services->db,
            "SELECT payload_json FROM exam_snapshot_source WHERE entry_id=?1", -1, &stmt, NULL));
    /* Bước 3: Chép nội dung từng câu đã chọn thành snapshot. Bài thi sẽ đọc từ bản chụp này thay
     * vì đọc lại câu hỏi có thể đã được sửa trong kho.
     */
    for (size_t i = 0; code == APP_OK && i < selected.count; ++i) {
        PlannedQuestion *candidate = &plan.snapshots[plan.snapshot_count++];
        candidate->placement = selected.items[i];
        code = copy_snapshot(stmt, candidate->placement.entry_id, &candidate->snapshot_json);
        if (code == APP_OK) code = tally_question(&candidates, candidate->placement.entry_id, &plan);
    }
    sqlite3_finalize(stmt);
    /* Bước 4: Kiểm tra các câu có thể đóng gói trong giới hạn giao thức rồi bàn giao plan. Nếu
     * thất bại thì giải phóng phần đã dựng.
     */
    if (code == APP_OK) code = exam_plan_validate_payload_sizes(&plan, NULL);
    question_selection_free(&selected);
    candidate_list_free(&candidates);
    section_list_free(&sections);
    exam_config_free(&config);
    if (code == APP_OK) *out = plan;
    else exam_plan_free(&plan);
    return questions_result(error, code);
}

/* Tính giới hạn frame theo phản hồi xem lại, bao gồm các trường chỉ mở sau khi nộp. */
/**
 * @brief Dựng dữ liệu xem lại cho một câu, gồm lựa chọn đúng và giải thích nếu có.
 * @par Luồng gọi
 * exam_plan_question_fits() → public_question().
 *
 * @param[in] question Câu trong snapshot của câu, cung cấp đề bài, lựa chọn và đáp án.
 * @return JSON mới do bên gọi quản lý tham chiếu. NULL nếu dựng dữ liệu thất bại.
 */
static json_t *public_question(json_t *question)
{
    /*
     * Bước 1: Lấy prompt.blocks và dựng bản chiếu câu hỏi dùng để ước lượng kích thước, dự phòng
     * position lớn nhất.
     * Bước 2: Ghép lựa chọn và cả đáp án đúng để tính trường lúc xem lại; thêm explanation nếu có nội
     * dung.
     * Bước 3: Nếu thêm explanation lỗi thì dọn visible; trả JSON đã dựng hoặc NULL.
     */
    json_t *prompt = json_object_get(question, "prompt");
    json_t *explanation = json_object_get(prompt, "explanation");
    json_t *visible_prompt = json_pack("{s:O}", "blocks", json_object_get(prompt, "blocks"));
    json_t *visible = json_pack("{s:I,s:O,s:O,s:o,s:O,s:O,s:O}",
        "position", (json_int_t)NQ_MAX_SAFE_INTEGER,
        "jlpt_level", json_object_get(question, "jlpt_level"),
        "question_type", json_object_get(question, "question_type"),
        "prompt", visible_prompt,
        "target_ref_id", json_object_get(question, "target_ref_id"),
        "options", json_object_get(question, "options"),
        "correct_option_position", json_object_get(question, "correct_option_position"));
    if (visible && json_string_length(explanation) && json_object_set(visible, "explanation", explanation)) {
        json_decref(visible);
        return NULL;
    }
    return visible;
}

/**
 * @brief Lấy metadata cần trả cho client, gồm ID, loại, định dạng, mã kiểm tra và kích thước.
 * @par Luồng gọi
 * public_asset().
 *
 * @param[in] asset Metadata gốc của tệp trong snapshot câu hỏi.
 * @return JSON mới do bên gọi quản lý tham chiếu. NULL nếu không tạo được object.
 */
static json_t *public_asset(json_t *asset)
{
    /*
     * Bước 1: Lấy các trường ID, kind, media_type, sha256 và byte_size từ asset snapshot.
     * Bước 2: Dựng đối tượng JSON chỉ gồm các trường đó, tăng tham chiếu các giá trị được mượn qua
     * json_pack.
     */
    return json_pack("{s:O,s:O,s:O,s:O,s:O}",
        "id", json_object_get(asset, "id"), "kind", json_object_get(asset, "kind"),
        "media_type", json_object_get(asset, "media_type"), "sha256", json_object_get(asset, "sha256"),
        "byte_size", json_object_get(asset, "byte_size"));
}

/**
 * @brief Tạo mảng mới bằng cách gọi hàm chuyển đổi cho từng phần tử nguồn.
 * @par Luồng gọi
 * exam_plan_question_fits() → project_array().
 *
 * @param[in] source Mảng chứa các object từ snapshot câu, được mượn trong lượt này.
 * @param[in] project Hàm trả một tham chiếu JSON mới cho mỗi phần tử. Mảng đích tiếp nhận tham
 *   chiếu khi thêm phần tử.
 * @return Mảng mới do bên gọi quản lý tham chiếu. NULL nếu nguồn không phải mảng hoặc có bước
 *   tạo hay thêm phần tử thất bại.
 */
static json_t *project_array(json_t *source, json_t *(*project)(json_t *))
{
    /*
     * Bước 1: Yêu cầu source là mảng và tạo mảng JSON đầu ra.
     * Bước 2: Áp dụng hàm project cho từng item rồi append_new; nếu lỗi thì dọn mảng đang tạo và trả
     * NULL.
     */
    if (!json_is_array(source)) return NULL;
    json_t *out = json_array();
    if (!out) return NULL;
    size_t i;
    json_t *item;
    json_array_foreach(source, i, item) {
        if (json_array_append_new(out, project(item)) != 0) {
            json_decref(out);
            return NULL;
        }
    }
    return out;
}

/**
 * @brief Kiểm câu đã lưu theo cùng giới hạn kích thước khung phản hồi như câu mới ghép.
 * @par Luồng gọi
 * exam_plan_validate_payload_sizes() / store_room_version() → exam_plan_question_fits().
 *
 * @param[in] source Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] position Vị trí của mục cần xử lý trong dữ liệu đang xét.
 * @param[in] section Vị trí, mã và thời lượng của một phần thi do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; APP_PAYLOAD_TOO_LARGE khi dữ liệu
 *   vượt giới hạn; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode exam_plan_question_fits(StringView source, int64_t position, const Section *section)
{
    /*
     * Bước 1: Kiểm tra source/section, parse snapshot theo đúng số byte và cấm khóa trùng.
     * Bước 2: Chiếu questions/assets, ghép instructions/stimuli để tính cả dữ liệu lúc xem lại.
     * Bước 3: Dựng envelope GET_EXAM_SECTION với ID, thời gian và cursor dự phòng lớn nhất.
     * Bước 4: Đo JSON compact, dọn các đối tượng tạm và trả lỗi khi vượt giới hạn frame.
     */
    /* Kiểm kích thước từ JSON snapshot đã lưu. Phải tính cả trường chỉ xuất hiện lúc xem lại để
     * không tạo đề có câu gửi được lúc thi nhưng quá lớn lúc xem lại.
     */
    if (position < 1 || !source.data || !section || (unsigned)section->section_code > SECTION_LISTENING)
        return APP_INVALID_PAYLOAD;
    /* Đưa số byte nội dung cho Jansson; dữ liệu JSON đọc từ mạng có thể không có ký tự kết thúc
     * chuỗi.
     */
    json_t *snapshot = json_loadb(source.data, source.length, JSON_REJECT_DUPLICATES, NULL);
    if (!json_is_object(snapshot)) { json_decref(snapshot); return APP_INVALID_PAYLOAD; }
    json_t *visible = public_question(snapshot);
    json_t *assets = project_array(json_object_get(snapshot, "assets"), public_asset);
    if (!visible || !assets || json_object_set(visible, "instructions", json_object_get(snapshot, "instructions")) ||
        json_object_set(visible, "stimuli", json_object_get(snapshot, "stimuli")) ||
        json_object_set(visible, "assets", assets)) {
        json_decref(visible);
        visible = NULL;
    }
    json_decref(assets);
    json_decref(snapshot);
    if (!visible) return APP_INTERNAL_ERROR;

    /* Dự phòng độ dài lớn nhất của request_id, timestamps, ID và cursor. */
    char request_id[NQ_MAX_REQUEST_ID_BYTES + 1];
    memset(request_id, 'x', sizeof request_id - 1);
    request_id[sizeof request_id - 1] = '\0';
    const json_int_t max = NQ_MAX_SAFE_INTEGER;
    json_t *envelope = json_pack("{s:i,s:s,s:s,s:s,s:b,s:I,s:{s:I,s:{s:I,s:s,s:I,s:I},s:[O],s:I}}",
        "version", NQ_PROTOCOL_VERSION, "type", "response", "request_id", request_id,
        "action", "GET_EXAM_SECTION", "ok", 1, "server_time", max, "payload", "exam_id", max,
        "section", "position", (json_int_t)section->position, "section_code", section_codes[section->section_code],
        "duration_seconds", (json_int_t)section->duration_seconds, "start_offset_seconds", (json_int_t)section->start_offset_seconds,
        "items", visible, "next_after_position", max);
    json_decref(visible);
    if (!envelope) return APP_INTERNAL_ERROR;
    size_t bytes = json_dumpb(envelope, NULL, 0, JSON_COMPACT);
    json_decref(envelope);
    return !bytes ? APP_INTERNAL_ERROR : bytes > NQ_MAX_FRAME_BYTES ? APP_PAYLOAD_TOO_LARGE : APP_OK;
}

/**
 * @brief Kiểm tra mỗi câu vừa một frame GET_EXAM_SECTION của người thi.
 * @par Luồng gọi
 * service_exam_plan_build_tx() / repo_exam_plan_store_tx() → exam_plan_validate_payload_sizes().
 *
 * @param[in] plan Kế hoạch ghép gồm phần thi và payload cố định của từng câu do bên gọi
 *   cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode exam_plan_validate_payload_sizes(const ExamPlan *plan, AppError *error)
{
    /*
     * Bước 1: Kiểm tra plan có section/candidate, tối đa ba section và thứ tự/mã section hợp lệ.
     * Bước 2: Duyệt candidate, kiểm tra ID và vị trí liên tiếp trong từng section, rồi gọi
     * exam_plan_question_fits.
     * Bước 3: Từ chối section không có câu; trả APP_OK chỉ khi mọi câu vừa frame.
     */
    if (!plan || !plan->sections || !plan->snapshots || !plan->section_count || !plan->snapshot_count ||
        plan->section_count > 3) return questions_result(error, APP_INVALID_PAYLOAD);
    int64_t positions[3] = {0};
    for (size_t i = 0; i < plan->section_count; ++i) {
        if (plan->sections[i].position != (int64_t)i + 1 ||
            (unsigned)plan->sections[i].section_code > SECTION_LISTENING)
            return questions_result(error, APP_INVALID_PAYLOAD);
    }
    for (size_t i = 0; i < plan->snapshot_count; ++i) {
        const PlannedQuestion *candidate = &plan->snapshots[i];
        const int64_t section = candidate->placement.section_position;
        if (section < 1 || section > (int64_t)plan->section_count || candidate->placement.entry_id < 1 ||
            candidate->placement.position != ++positions[section - 1])
            return questions_result(error, APP_INVALID_PAYLOAD);
        AppErrorCode code = exam_plan_question_fits((StringView){candidate->snapshot_json.data, candidate->snapshot_json.length},
                                                candidate->placement.position, &plan->sections[section - 1]);
        if (code != APP_OK) return questions_result(error, code);
    }
    for (size_t i = 0; i < plan->section_count; ++i)
        if (!positions[i]) return questions_result(error, APP_INVALID_PAYLOAD);
    return questions_result(error, APP_OK);
}

/**
 * @brief Lưu <code>try</code>.
 * @par Luồng gọi
 * repo_exam_plan_store_tx() → try_store().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] exam_id ID bài thi hoặc phòng được yêu cầu.
 * @param[in] plan Kế hoạch ghép gồm phần thi và payload cố định của từng câu do bên gọi
 *   cung cấp.
 * @return Mã SQLite từ thao tác cuối; bên gọi dùng mã đó để quyết định tiếp tục, thử lại hoặc
 *   báo lỗi.
 */
static int try_store(sqlite3 *db, int64_t exam_id, const ExamPlan *plan)
{
    /*
     * Bước 1: Chuẩn bị chuỗi thao tác xóa câu/phần thi cũ, rồi thêm section và snapshot câu mới.
     * Bước 2: Với mỗi statement, bind exam_id cùng dữ liệu từng section/candidate, chạy và reset sau mỗi
     * dòng.
     * Bước 3: INSERT câu chỉ thành công khi snapshot còn khớp kho và đổi đúng một dòng; finalize rồi
     * dừng ở lỗi đầu tiên.
     */
    const char *const statements[] = {
        "DELETE FROM exam_snapshots WHERE exam_id=?1",
        "DELETE FROM exam_sections WHERE exam_id=?1",
        "INSERT INTO exam_sections(exam_id,position,section_code,duration_seconds) VALUES(?1,?2,?3,?4)",
        "INSERT INTO exam_snapshots(exam_id,section_position,position,entry_id,payload_json) "
        "SELECT ?1,?2,?3,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id=?4 AND payload_json=?5"
    };
    for (size_t step = 0; step < sizeof statements / sizeof statements[0]; ++step) {
        sqlite3_stmt *stmt = NULL;
        int rc = sqlite3_prepare_v2(db, statements[step], -1, &stmt, NULL);
        const size_t count = step < 2 ? 1 : step == 2 ? plan->section_count : plan->snapshot_count;
        for (size_t i = 0; rc == SQLITE_OK && i < count; ++i) {
            rc = sqlite3_bind_int64(stmt, 1, exam_id);
            if (rc == SQLITE_OK && step == 2) {
                const Section *section = &plan->sections[i];
                rc = sqlite3_bind_int64(stmt, 2, section->position);
                if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 3, section_codes[section->section_code], -1, SQLITE_STATIC);
                if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, section->duration_seconds);
            }
            if (rc == SQLITE_OK && step == 3) {
                const PlannedQuestion *candidate = &plan->snapshots[i];
                rc = sqlite3_bind_int64(stmt, 2, candidate->placement.section_position);
                if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, candidate->placement.position);
                if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, candidate->placement.entry_id);
                if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 5, candidate->snapshot_json.data,
                    candidate->snapshot_json.length, SQLITE_STATIC, SQLITE_UTF8);
            }
            if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
            if (rc == SQLITE_DONE) rc = step == 3 && sqlite3_changes(db) != 1 ? SQLITE_NOTFOUND : sqlite3_reset(stmt);
        }
        sqlite3_finalize(stmt);
        if (rc != SQLITE_OK) return rc;
    }
    return SQLITE_OK;
}

/**
 * @brief Thay snapshot của đề chưa bắt đầu trong transaction ghi của bên gọi. Giữ nguyên
 *   snapshot cũ nếu lỗi. Caller có thể bắt đầu kỳ thi rồi commit trong cùng transaction.
 * @par Luồng gọi
 * service_start_practice() / service_room_start() → repo_exam_plan_store_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] exam_id ID bài thi hoặc phòng được yêu cầu.
 * @param[in] plan Kế hoạch ghép gồm phần thi và payload cố định của từng câu do bên gọi
 *   cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_EXAM_NOT_FOUND khi không
 *   tìm thấy bài; APP_INSUFFICIENT_QUESTIONS khi kho không đủ câu phù hợp; mã từ bước được
 *   gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_exam_plan_store_tx(ServiceContext *services, int64_t exam_id, const ExamPlan *plan, AppError *error)
{
    if (!transaction_open(services)) return questions_result(error, APP_INVALID_STATE);
    if (exam_id < 1 || exam_id > NQ_MAX_SAFE_INTEGER) return questions_result(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = exam_plan_validate_payload_sizes(plan, NULL);
    if (code != APP_OK) return questions_result(error, code);
    sqlite3 *db = services->db;
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT started_at,closed_at FROM exams WHERE id=?1", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, exam_id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) code = APP_EXAM_NOT_FOUND;
    else if (rc != SQLITE_ROW) code = questions_db_result(rc);
    else if (sqlite3_column_type(stmt, 0) != SQLITE_NULL || sqlite3_column_type(stmt, 1) != SQLITE_NULL)
        code = APP_INVALID_STATE;
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code != APP_OK) return questions_result(error, code);

    /* Savepoint bảo toàn draft cũ và không kết thúc transaction của bên gọi. */
    /* Savepoint nằm trong giao dịch của bên gọi. Nếu ghi bố cục hoặc bản chụp đề lỗi, ROLLBACK TO
     * gỡ riêng đợt ghi này.
     */
    rc = sqlite3_exec(db, "SAVEPOINT nq_store_plan", NULL, NULL, NULL);
    if (rc != SQLITE_OK) return questions_result(error, questions_db_result(rc));
    rc = try_store(db, exam_id, plan);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "RELEASE nq_store_plan", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        const int rolled_back = sqlite3_exec(db, "ROLLBACK TO nq_store_plan", NULL, NULL, NULL);
        const int released = sqlite3_exec(db, "RELEASE nq_store_plan", NULL, NULL, NULL);
        if (rolled_back != SQLITE_OK || released != SQLITE_OK) rc = SQLITE_ERROR;
    }
    return questions_result(error, rc == SQLITE_NOTFOUND ? APP_INSUFFICIENT_QUESTIONS : questions_db_result(rc));
}

typedef struct { int64_t *ids; size_t count; } RoomVersion;

/**
 * @brief So sánh ID câu.
 * @par Luồng gọi
 * compare_entry_id().
 *
 * @param[in] a Địa chỉ phần tử thứ nhất do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @param[in] b Địa chỉ phần tử thứ hai do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int compare_entry_id(const void *a, const void *b)
{
    /*
     * Bước 1: Đọc hai ID int64 từ phần tử cần so sánh.
     * Bước 2: Trả -1, 0 hoặc 1 bằng so sánh trực tiếp để tránh tràn khi trừ hai ID.
     */
    const int64_t left = *(const int64_t *)a, right = *(const int64_t *)b;
    return (left > right) - (left < right);
}

/**
 * @brief Chọn một bộ đề cùng tổng số câu và so bộ ID câu với các bộ đã phát.
 * @par Luồng gọi
 * service_exam_room_versions_store_tx() → draw_room_version().
 *
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[in] candidates Các câu đủ điều kiện từ kho do bên gọi cung cấp.
 * @param[in] base Kế hoạch ghép gồm phần thi và payload cố định của từng câu do bên gọi
 *   cung cấp.
 * @param[in] used Giá trị <code>used</code> do bên gọi truyền vào.
 * @param[in] used_count Giá trị <code>used</code> số mục do bên gọi truyền vào.
 * @param[in] selection Các vị trí và ID câu đã chọn do bên gọi cung cấp.
 * @param[out] version Ô nhận phiên bản do hàm tính từ dữ liệu đầu vào.
 * @return APP_OK khi có bộ mới, APP_INSUFFICIENT_QUESTIONS khi thiếu, trùng bộ hoặc tổng câu
 *   khác; các lỗi bộ nhớ và bộ chọn được truyền lên.
 */
static AppErrorCode draw_room_version(const ExamConfig *config, const CandidateList *candidates,
                                      const ExamPlan *base, const RoomVersion *used, size_t used_count,
                                      QuestionSelection *selection, RoomVersion *version)
{
    /* Bước 1: Bốc theo chính cấu hình chung của phòng. Các bản đề dùng cùng tiêu chí chọn, thời
     * lượng và tổng số câu.
     */
    AppErrorCode code = config->selection_mode == SELECT_TOTAL
        ? select_questions_total(candidates, config->difficulty_quotas, base->section_count, selection, NULL)
        : select_questions_by_type(candidates, config->type_quotas, config->type_quota_count, selection, NULL);
    if (code != APP_OK) return code;

    ExamPlan tally = {0};
    int64_t *ids = malloc(selection->count * sizeof *ids);
    if (!ids) return APP_INTERNAL_ERROR;
    for (size_t i = 0; code == APP_OK && i < selection->count; ++i) {
        ids[i] = selection->items[i].entry_id;
        code = tally_question(candidates, ids[i], &tally);
    }
    if (code == APP_OK && tally.question_count != base->question_count) code = APP_INSUFFICIENT_QUESTIONS;
    if (code == APP_OK) {
        /* Bước 2: Sắp ID câu rồi đối chiếu các bộ đã phát. Ví dụ [21, 8] và [8, 21] vẫn là cùng
         * nội dung, nên đổi thứ tự không tạo ra đề mới.
         */
        qsort(ids, selection->count, sizeof *ids, compare_entry_id);
        for (size_t i = 0; i < used_count; ++i)
            if (used[i].count == selection->count && !memcmp(used[i].ids, ids, selection->count * sizeof *ids)) {
                code = APP_INSUFFICIENT_QUESTIONS;
                break;
            }
    }
    if (code == APP_OK) *version = (RoomVersion){ids, selection->count};
    else free(ids);
    return code;
}

/**
 * @brief Lưu nội dung các câu đã chốt vào bản đề của một tài khoản trong phòng.
 * @par Luồng gọi
 * service_exam_room_versions_store_tx() → store_room_version().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] exam_id ID bài thi hoặc phòng được yêu cầu.
 * @param[in] user_id ID tài khoản mà thao tác đang áp dụng.
 * @param[in] base Kế hoạch ghép gồm phần thi và payload cố định của từng câu do bên gọi
 *   cung cấp.
 * @param[in] selection Các vị trí và ID câu đã chọn do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode store_room_version(sqlite3 *db, int64_t exam_id, int64_t user_id,
                                       const ExamPlan *base, const QuestionSelection *selection)
{
    sqlite3_stmt *read = NULL, *write = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT payload_json FROM exam_snapshot_source WHERE entry_id=?1", -1, &read, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_prepare_v2(db,
        "INSERT INTO room_attempt_snapshots(exam_id,user_id,section_position,position,entry_id,payload_json)"
        " VALUES(?1,?2,?3,?4,?5,?6)", -1, &write, NULL);
    AppErrorCode code = questions_db_result(rc);
    for (size_t i = 0; code == APP_OK && i < selection->count; ++i) {
        const SelectedQuestion *g = &selection->items[i];
        OwnedString snapshot = {0};
        /* Đọc nội dung đã chọn và kiểm tra có vừa gói giao thức trước khi ghi snapshot theo cặp
         * exam_id và user_id.
         */
        code = copy_snapshot(read, g->entry_id, &snapshot);
        if (code == APP_OK)
            code = exam_plan_question_fits((StringView){snapshot.data, snapshot.length}, g->position,
                                        &base->sections[g->section_position - 1]);
        if (code == APP_OK) {
            rc = sqlite3_reset(write);
            if (rc == SQLITE_OK) rc = sqlite3_bind_int64(write, 1, exam_id);
            if (rc == SQLITE_OK) rc = sqlite3_bind_int64(write, 2, user_id);
            if (rc == SQLITE_OK) rc = sqlite3_bind_int64(write, 3, g->section_position);
            if (rc == SQLITE_OK) rc = sqlite3_bind_int64(write, 4, g->position);
            if (rc == SQLITE_OK) rc = sqlite3_bind_int64(write, 5, g->entry_id);
            if (rc == SQLITE_OK) rc = sqlite3_bind_text64(write, 6, snapshot.data, snapshot.length,
                                                        SQLITE_TRANSIENT, SQLITE_UTF8);
            if (rc == SQLITE_OK) rc = sqlite3_step(write);
            code = rc == SQLITE_DONE ? APP_OK : questions_db_result(rc);
        }
        owned_string_free(&snapshot);
    }
    /* Bước 2: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(write);
    sqlite3_finalize(read);
    return code;
}

/**
 * @brief Bốc thêm bộ câu khác cho từng thành viên và lưu dưới đúng ID người làm.
 * @par Luồng gọi
 * service_room_start() → service_exam_room_versions_store_tx() → repo_question_candidates_load_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] exam_id ID bài thi hoặc phòng được yêu cầu.
 * @param[in] owner ID chủ phòng đã được kiểm quyền; chủ phòng dùng bản đề gốc.
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[in] base Kế hoạch đề gốc đã lưu cho phòng, cung cấp câu đã dùng, thời lượng từng
 *   phần và tổng số câu chung.
 * @return APP_OK nếu lưu được hoặc kho chỉ cho phép dùng lại đề gốc; trả lỗi thực sự của bộ
 *   chọn, cấp phát hoặc SQLite nếu không hoàn tất.
 */
AppErrorCode service_exam_room_versions_store_tx(ServiceContext *services, int64_t exam_id, int64_t owner,
                                         const ExamConfig *config, const ExamPlan *base)
{
    if (!transaction_open(services)) return APP_INVALID_STATE;
    sqlite3 *db = services->db;
    sqlite3_stmt *members = NULL;
    /* Bước 1: Lấy thành viên theo ID nhưng bỏ qua chủ phòng. Chủ phòng dùng bản đề gốc đã lưu
     * trước đó.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT user_id FROM attempts WHERE exam_id=?1 AND user_id<>?2 ORDER BY user_id",
                               -1, &members, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(members, 1, exam_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(members, 2, owner);
    if (rc == SQLITE_OK) rc = sqlite3_step(members);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(members);
        return rc == SQLITE_DONE ? APP_OK : questions_db_result(rc);
    }

    /* Bước 2: Tải các câu có thể bốc theo cấu hình. Chỉ dựng danh sách theo dõi đề đã dùng khi
     * kho có nhiều câu hơn đề gốc.
     */
    const SectionList sections = {base->sections, base->section_count};
    CandidateList candidates = {0};
    RoomVersion *used = NULL;
    size_t used_count = 0, capacity = 0;
    AppErrorCode code = repo_question_candidates_load_tx(services, config, &sections, &candidates, NULL);
    if (code == APP_OK && candidates.count > base->snapshot_count) {
        capacity = 4;
        used = calloc(capacity, sizeof *used);
        if (!used) code = APP_INTERNAL_ERROR;
        if (code == APP_OK) {
            used[0].ids = malloc(base->snapshot_count * sizeof *used[0].ids);
            if (!used[0].ids) code = APP_INTERNAL_ERROR;
            else {
                used_count = 1;
                used[0].count = base->snapshot_count;
                for (size_t i = 0; i < base->snapshot_count; ++i) used[0].ids[i] = base->snapshots[i].placement.entry_id;
                qsort(used[0].ids, used[0].count, sizeof *used[0].ids, compare_entry_id);
            }
        }
    }

    /* Bước 3: Lần lượt tìm một bộ mới cho mỗi thành viên. Mỗi lượt thử bốc tối đa 16 lần trước
     * khi dùng nhánh dò bổ sung.
     */
    while (code == APP_OK && rc == SQLITE_ROW && used_count) {
        const int64_t user_id = sqlite3_column_int64(members, 0);
        RoomVersion version = {0};
        QuestionSelection selection = {0};
        AppErrorCode draw = APP_INSUFFICIENT_QUESTIONS;
        for (size_t attempt = 0; attempt < 16 && draw == APP_INSUFFICIENT_QUESTIONS; ++attempt) {
            draw = draw_room_version(config, &candidates, base, used, used_count, &selection, &version);
            if (draw != APP_OK) question_selection_free(&selection);
        }
        /* Với đề chỉ có một câu, thử hết ứng viên trước khi quay về đề gốc. */
        if (draw == APP_INSUFFICIENT_QUESTIONS && base->snapshot_count == 1) {
            for (size_t i = 0; i < candidates.count && draw == APP_INSUFFICIENT_QUESTIONS; ++i) {
                CandidateList single = {&candidates.items[i], 1};
                draw = draw_room_version(config, &single, base, used, used_count, &selection, &version);
                if (draw != APP_OK) question_selection_free(&selection);
            }
        }
        /* Bốc ngẫu nhiên có thể bỏ sót bộ khác. Thử lần lượt bỏ từng câu của đề gốc,
         * vì bất kỳ bộ khác nào cũng phải thiếu ít nhất một câu trong bộ gốc. */
        if (draw == APP_INSUFFICIENT_QUESTIONS && used_count == 1 && base->snapshot_count > 1) {
            CandidateList filtered = {malloc(candidates.count * sizeof *filtered.items), 0};
            if (!filtered.items) draw = APP_INTERNAL_ERROR;
            for (size_t omitted = 0; omitted < base->snapshot_count && draw == APP_INSUFFICIENT_QUESTIONS; ++omitted) {
                const int64_t entry_id = base->snapshots[omitted].placement.entry_id;
                filtered.count = 0;
                for (size_t i = 0; i < candidates.count; ++i)
                    if (candidates.items[i].entry_id != entry_id)
                        filtered.items[filtered.count++] = candidates.items[i];
                draw = draw_room_version(config, &filtered, base, used, used_count, &selection, &version);
                if (draw != APP_OK) question_selection_free(&selection);
            }
            free(filtered.items);
        }
        /* Bước 4: Lưu snapshot mới theo user_id và ghi nhận bộ ID vừa phát để thành viên sau
         * không nhận lại bộ đó.
         */
        if (draw == APP_OK) {
            if (used_count == capacity) {
                if (capacity > SIZE_MAX / 2 / sizeof *used) code = APP_INTERNAL_ERROR;
                else {
                    RoomVersion *grown = realloc(used, capacity * 2 * sizeof *used);
                    if (!grown) code = APP_INTERNAL_ERROR;
                    else { used = grown; capacity *= 2; }
                }
            }
            if (code == APP_OK) code = store_room_version(db, exam_id, user_id, base, &selection);
            if (code == APP_OK) used[used_count++] = version;
            else free(version.ids);
        } else if (draw != APP_INSUFFICIENT_QUESTIONS) code = draw;
        /* Thành viên không có bản chụp riêng sẽ dùng đề gốc đã chốt. */
        /* Nếu không tìm được bộ khác, thành viên không có snapshot riêng và sẽ dùng bản gốc. Lỗi
         * thật như hết bộ nhớ thì truyền lên để hủy giao dịch.
         */
        question_selection_free(&selection);
        if (code == APP_OK) rc = sqlite3_step(members);
    }
    if (code == APP_OK && rc != SQLITE_ROW && rc != SQLITE_DONE) code = questions_db_result(rc);
    sqlite3_finalize(members);
    for (size_t i = 0; i < used_count; ++i) free(used[i].ids);
    free(used);
    candidate_list_free(&candidates);
    return code;
}
