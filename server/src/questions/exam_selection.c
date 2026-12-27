/**
 * @file exam_selection.c
 * @author Nguyễn Minh Quân
 * @brief Chọn câu đơn theo độ khó hoặc dạng; phủ đủ phần thi và tránh chọn trùng ID.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Danh mục cấu hình, chọn câu đơn và ghép snapshot đề theo quota.
 */

#include "questions_internal.h"

#include <sodium.h>
#include <stdlib.h>
#include <string.h>

#define LEVEL_COUNT 5
#define MAX_SECTIONS 3
typedef struct {
    const QuestionCandidate *candidate;
    uint32_t order;
} RankedQuestion;

/**
 * @brief So ID ổn định để phát hiện một câu bị đưa vào kho ứng viên hai lần.
 * @par Luồng gọi
 * compare_ids().
 *
 * @param[in] a Ứng viên thứ nhất.
 * @param[in] b Ứng viên thứ hai.
 * @return Dấu của phép so sánh hai ID.
 */
static int compare_ids(const void *a, const void *b)
{
    /*
     * Bước 1: Lấy QuestionCandidate từ hai RankedQuestion.
     * Bước 2: So entry_id và trả -1/0/1 để các câu trùng ID nằm cạnh nhau khi sắp xếp.
     */
    const RankedQuestion *left = a, *right = b;
    return (left->candidate->entry_id > right->candidate->entry_id) -
           (left->candidate->entry_id < right->candidate->entry_id);
}

/**
 * @brief So sánh thứ tự.
 * @par Luồng gọi
 * compare_placement() → compare_order().
 *
 * @param[in] a Địa chỉ phần tử thứ nhất do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @param[in] b Địa chỉ phần tử thứ hai do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int compare_order(const void *a, const void *b)
{
    /*
     * Bước 1: Đọc giá trị order của hai RankedQuestion.
     * Bước 2: Trả dấu so sánh để sắp theo thứ tự ngẫu nhiên đã gán.
     */
    const RankedQuestion *left = a, *right = b;
    return (left->order > right->order) - (left->order < right->order);
}

/**
 * @brief Xếp theo phần JLPT, thứ tự dạng câu rồi khóa ngẫu nhiên.
 * @par Luồng gọi
 * compare_placement().
 *
 * @param[in] a Câu thứ nhất đã được xếp hạng.
 * @param[in] b Câu thứ hai đã được xếp hạng.
 * @return Số âm nếu a đứng trước b, số dương nếu đứng sau, 0 nếu bằng nhau.
 */
static int compare_placement(const void *a, const void *b)
{
    /*
     * Bước 1: So section_position rồi type_position để giữ thứ tự phần/loại câu.
     * Bước 2: Nếu cả hai bằng nhau, dùng compare_order để thay đổi thứ tự giữa các câu cùng loại.
     */
    const QuestionCandidate *left = ((const RankedQuestion *)a)->candidate;
    const QuestionCandidate *right = ((const RankedQuestion *)b)->candidate;
    if (left->section_position != right->section_position)
        return left->section_position < right->section_position ? -1 : 1;
    if (left->type_position != right->type_position)
        return left->type_position < right->type_position ? -1 : 1;
    return compare_order(a, b);
}

/**
 * @brief Xếp thứ tự <code>snapshots</code>.
 * @par Luồng gọi
 * select_questions_total() / select_questions_by_type() → rank_questions().
 *
 * @param[in] candidates Các câu đủ điều kiện từ kho do bên gọi cung cấp.
 * @param[in] sections Số phần thi trong cấu hình, dùng để giới hạn vị trí phần của mỗi câu
 *   ứng viên.
 * @param[out] out Nhận mảng RankedQuestion mới có candidates->count ô. Bên gọi phải giải phóng
 *   mảng khi dùng xong.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INSUFFICIENT_QUESTIONS khi kho không đủ câu phù hợp; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode rank_questions(const CandidateList *candidates, size_t sections, RankedQuestion **out)
{
    /*
     * Bước 1: Kiểm tra ứng viên, số section, danh sách không rỗng, giới hạn cấp phát và libsodium.
     * Bước 2: Cấp phát RankedQuestion; kiểm tra từng câu có ID, section và độ khó 1–5 hợp lệ rồi gán khóa ngẫu nhiên.
     * Bước 3: Sắp theo entry_id để phát hiện ID trùng; dọn mảng khi lỗi, chỉ bàn giao mảng đã kiểm tra
     * đầy đủ.
     */
    if (!candidates || (candidates->count && !candidates->items) || sections == 0 || sections > MAX_SECTIONS)
        return APP_INVALID_PAYLOAD;
    if (!candidates->count) return APP_INSUFFICIENT_QUESTIONS;
    if (candidates->count > SIZE_MAX / sizeof **out || sodium_init() < 0) return APP_INTERNAL_ERROR;
    RankedQuestion *ranked = malloc(candidates->count * sizeof *ranked);
    if (!ranked) return APP_INTERNAL_ERROR;
    for (size_t i = 0; i < candidates->count; ++i) {
        const QuestionCandidate *candidate = &candidates->items[i];
        if (candidate->entry_id <= 0 || candidate->section_position < 1 ||
            candidate->section_position > (int64_t)sections || candidate->difficulty < 1 || candidate->difficulty > 5) {
            free(ranked);
            return APP_INVALID_PAYLOAD;
        }
        /* Gán một giá trị ngẫu nhiên cho từng ứng viên. Các bước chọn sau dùng giá trị này để
         * thay đổi thứ tự thử giữa những câu cùng điều kiện.
         */
        ranked[i] = (RankedQuestion){ candidate, randombytes_random() };
    }
    /* Xếp theo ID để hai bản ghi trùng ID nằm cạnh nhau. Nếu phát hiện trùng, trả lỗi đầu vào
     * thay vì cho cùng câu tham gia bốc hai lần.
     */
    qsort(ranked, candidates->count, sizeof *ranked, compare_ids);
    for (size_t i = 1; i < candidates->count; ++i) {
        if (ranked[i - 1].candidate->entry_id == ranked[i].candidate->entry_id) {
            free(ranked);
            return APP_INVALID_PAYLOAD;
        }
    }
    *out = ranked;
    return APP_OK;
}

/**
 * @brief Tạo <code>selection</code>.
 * @par Luồng gọi
 * select_questions_total() / select_questions_by_type() → make_selection().
 *
 * @param[in] picked Giá trị <code>picked</code> do bên gọi truyền vào.
 * @param[in,out] count Số câu đã dành trước, được phục hồi khi quay lui.
 * @param[in] order_types Giá trị thứ tự <code>types</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận các vị trí và ID câu đã chọn khi thao tác có kết
 *   quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode make_selection(RankedQuestion *picked, size_t count, bool order_types, QuestionSelection *out)
{
    /*
     * Bước 1: Gán lại order ngẫu nhiên và sắp các câu đã chọn theo placement hoặc order theo cờ
     * order_types.
     * Bước 2: Cấp phát SelectedQuestion, đánh số position tăng riêng trong từng section.
     * Bước 3: Bàn giao QuestionSelection gồm mảng và count; lỗi cấp phát trả lỗi nội bộ.
     */
    for (size_t i = 0; i < count; ++i) picked[i].order = randombytes_random();
    qsort(picked, count, sizeof *picked, order_types ? compare_placement : compare_order);
    SelectedQuestion *items = malloc(count * sizeof *items);
    if (!items) return APP_INTERNAL_ERROR;
    int64_t positions[MAX_SECTIONS] = {0};
    /* Khi ghép theo tổng, đề JLPT có nhiều phần; custom chỉ có một phần. */
    for (size_t i = 0; i < count; ++i) {
        const QuestionCandidate *candidate = picked[i].candidate;
        items[i] = (SelectedQuestion){ candidate->entry_id, candidate->section_position,
                                   ++positions[candidate->section_position - 1] };
    }
    *out = (QuestionSelection){ items, count };
    return APP_OK;
}

/**
 * @brief Chừa chỗ cho <code>sections</code>.
 * @par Luồng gọi
 * select_questions_total() → reserve_sections().
 *
 * @param[in] first Giá trị <code>first</code> do bên gọi truyền vào.
 * @param[in] sections Các phần thi của cấu hình; nếu tham số là số, đây là số phần được phép
 *   khi ghép.
 * @param[in] section Giá trị phần thi do bên gọi truyền vào.
 * @param[in,out] need Quota còn thiếu, được phục hồi khi nhánh thử thất bại.
 * @param[out] picked Nhận các câu dành trước cho từng phần khi tìm được cách phủ.
 * @param[in,out] count Số câu đã dành trước, được phục hồi khi quay lui.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool reserve_sections(const RankedQuestion *first[MAX_SECTIONS][LEVEL_COUNT], size_t sections,
                             size_t section, int64_t need[LEVEL_COUNT],
                             RankedQuestion *picked, size_t *count)
{
    /*
     * Bước 1: Nếu đã phủ đủ số phần, trả thành công.
     * Bước 2: Với section còn trống, thử một câu ở độ khó còn quota, giảm need và thêm vào picked.
     * Bước 3: Đệ quy sang section tiếp theo; nếu nhánh không khả thi thì phục hồi need/count để thử độ
     * khó khác.
     */
    if (section == sections) return true;
    for (int level = 0; level < LEVEL_COUNT; ++level) {
        if (!need[level] || !first[section][level]) continue;
        --need[level];
        picked[(*count)++] = *first[section][level];
        if (reserve_sections(first, sections, section + 1, need, picked, count)) return true;
        ++need[level];
        --*count;
    }
    return false;
}

/**
 * @brief Chọn đủ năm mức độ khó và bảo đảm không bỏ trống phần thi.
 * @par Luồng gọi
 * service_exam_plan_build_tx() / draw_room_version() → select_questions_total().
 *
 * @param[in] candidates Kho câu đã lọc theo chủ đề, cấp độ và bố cục.
 * @param[in] quotas Số câu cần lấy ở mỗi mức từ 1 đến 5.
 * @param[in] sections Số phần của đề.
 * @param[out] out Danh sách do bên gọi giải phóng khi thành công.
 * @param[out] error Chi tiết lỗi nếu bên gọi cần.
 * @return APP_INSUFFICIENT_QUESTIONS nếu thiếu câu hoặc không phủ đủ các phần.
 */
AppErrorCode select_questions_total(const CandidateList *candidates, const int64_t quotas[5], size_t sections,
                                 QuestionSelection *out, AppError *error)
{
    if (!quotas || !out) return questions_result(error, APP_INVALID_PAYLOAD);
    /* Bước 1: Kiểm năm số lượng độ khó. Tổng bằng 0 là cấu hình rỗng. */
    int64_t total = 0;
    for (int i = 0; i < LEVEL_COUNT; ++i) {
        if (quotas[i] < 0 || quotas[i] > NQ_MAX_SAFE_INTEGER - total)
            return questions_result(error, APP_INVALID_PAYLOAD);
        total += quotas[i];
    }
    if (!total) return questions_result(error, APP_INVALID_PAYLOAD);

    RankedQuestion *ranked = NULL;
    AppErrorCode code = rank_questions(candidates, sections, &ranked);
    if (code != APP_OK) return questions_result(error, code);
    /* Bước 2: Trộn kho, ghi nhớ câu đầu ở mỗi cặp (phần, độ khó). */
    const size_t size = candidates->count;
    if ((uint64_t)total > size) { free(ranked); return questions_result(error, APP_INSUFFICIENT_QUESTIONS); }
    RankedQuestion *picked = malloc((size_t)total * sizeof *picked);
    if (!picked) { free(ranked); return questions_result(error, APP_INTERNAL_ERROR); }
    qsort(ranked, size, sizeof *ranked, compare_order);
    const RankedQuestion *first[MAX_SECTIONS][LEVEL_COUNT] = {{0}};
    for (size_t i = 0; i < size; ++i) {
        const QuestionCandidate *q = ranked[i].candidate;
        const RankedQuestion **slot = &first[q->section_position - 1][q->difficulty - 1];
        if (!*slot) *slot = &ranked[i];
    }

    /* Bước 3: Chỉ cần thử tối đa ba phần. Mỗi câu thuộc đúng một phần. */
    int64_t need[LEVEL_COUNT];
    memcpy(need, quotas, sizeof need);
    size_t count = 0;
    code = APP_INSUFFICIENT_QUESTIONS;
    if (reserve_sections(first, sections, 0, need, picked, &count)) {
        /* Bước 4: Lấy phần còn thiếu theo mức, bỏ qua các ID đã dành trước. */
        const size_t reserved = count;
        for (size_t i = 0; i < size && count < (size_t)total; ++i) {
            const int level = ranked[i].candidate->difficulty - 1;
            if (!need[level]) continue;
            size_t j = 0;
            while (j < reserved && picked[j].candidate != ranked[i].candidate) ++j;
            if (j != reserved) continue;
            picked[count++] = ranked[i];
            --need[level];
        }
        if (count == (size_t)total) code = make_selection(picked, count, sections > 1, out);
    }
    free(picked);
    free(ranked);
    return questions_result(error, code);
}

/**
 * @brief Chọn theo dạng và đơn vị kho; dùng quota độ khó trước quota wildcard.
 * @par Luồng gọi
 * service_exam_plan_build_tx() / draw_room_version() → select_questions_by_type().
 *
 * @param[in] candidates Các câu đủ điều kiện từ kho do bên gọi cung cấp.
 * @param[in] quotas Giá trị <code>quotas</code> do bên gọi truyền vào.
 * @param[in] quota_count Giá trị số chỉ tiêu do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận các vị trí và ID câu đã chọn khi thao tác có kết
 *   quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; APP_INSUFFICIENT_QUESTIONS khi
 *   kho không đủ câu phù hợp; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode select_questions_by_type(const CandidateList *candidates, const TypeQuota *quotas,
                                   size_t quota_count, QuestionSelection *out, AppError *error)
{
    if (!out || !quotas || !quota_count) return questions_result(error, APP_INVALID_PAYLOAD);
    /* Bước 1: Kiểm dạng câu và số lượng từng quota. Nếu một cấu hình lặp lại cùng dạng câu và độ
     * khó thì báo lỗi.
     */
    for (size_t i = 0; i < quota_count; ++i) {
        const TypeQuota *q = &quotas[i];
        if (!question_type_string(q->question_type) || q->quantity < 1 || q->quantity > NQ_MAX_SAFE_INTEGER ||
            (q->difficulty.has_value && (q->difficulty.value < 1 || q->difficulty.value > 5)))
            return questions_result(error, APP_INVALID_PAYLOAD);
        for (size_t j = 0; j < i; ++j) {
            const TypeQuota *previous = &quotas[j];
            if (previous->question_type == q->question_type && previous->difficulty.has_value == q->difficulty.has_value &&
                (!q->difficulty.has_value || previous->difficulty.value == q->difficulty.value))
                return questions_result(error, APP_INVALID_PAYLOAD);
        }
    }

    RankedQuestion *ranked = NULL;
    AppErrorCode code = rank_questions(candidates, 1, &ranked);
    if (code != APP_OK) return questions_result(error, code);
    const size_t size = candidates->count;
    RankedQuestion *picked = malloc(size * sizeof *picked);
    if (!picked) { free(ranked); return questions_result(error, APP_INTERNAL_ERROR); }
    qsort(ranked, size, sizeof *ranked, compare_order);
    size_t count = 0;
    /* Bước 2: Xếp quota có độ khó cụ thể trước. Ví dụ cần một câu đọc mức 3 và một câu đọc bất
     * kỳ thì giữ câu mức 3 cho quota chặt trước.
     */
    for (int wildcard = 0; wildcard < 2 && code == APP_OK; ++wildcard) {
        for (size_t i = 0; i < quota_count && code == APP_OK; ++i) {
            const TypeQuota *q = &quotas[i];
            if (q->difficulty.has_value == (wildcard != 0)) continue;
            int64_t remaining = q->quantity;
            for (size_t j = 0; j < size && remaining; ++j) {
                const QuestionCandidate *candidate = ranked[j].candidate;
                if (!candidate || candidate->question_type != q->question_type ||
                    (!wildcard && candidate->difficulty != q->difficulty.value)) continue;
                picked[count++] = ranked[j];
                /* Một câu đã dùng không được cấp lại cho quota bất kỳ. */
                ranked[j].candidate = NULL;
                --remaining;
            }
            if (remaining) code = APP_INSUFFICIENT_QUESTIONS;
        }
    }
    /* Bước 3: Chỉ giao danh sách đã chọn khi mọi quota đều đủ. Nếu thiếu, trả
     * APP_INSUFFICIENT_QUESTIONS để tầng phòng quyết định bước tiếp.
     */
    if (code == APP_OK) code = make_selection(picked, count, true, out);
    free(picked);
    free(ranked);
    return questions_result(error, code);
}
