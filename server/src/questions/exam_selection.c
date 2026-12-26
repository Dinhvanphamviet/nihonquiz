#include "questions_internal.h"

#include <sodium.h>
#include <stdlib.h>
#include <string.h>

#define LEVEL_COUNT 5
#define MAX_SECTIONS 3
#define MEMO_SIZE 4096u

typedef struct {
    const GroupCandidate *group;
    uint32_t order;
} RankedGroup;

typedef struct {
    size_t first, count;
    int64_t levels[LEVEL_COUNT];
    unsigned mask;
} Bucket;

typedef struct {
    int64_t need[LEVEL_COUNT];
    unsigned covered;
    size_t next, minimum, maximum, taken;
    bool entered, exhausted, descending;
} SearchFrame;

typedef struct {
    size_t depth;
    SearchFrame state;
    bool valid;
} FailedState;

/**
 * @brief So sánh <code>ids</code>.
 * @param[in] a Địa chỉ phần tử thứ nhất do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @param[in] b Địa chỉ phần tử thứ hai do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int compare_ids(const void *a, const void *b)
{
    /*
     * Bước 1: Lấy GroupCandidate từ hai RankedGroup.
     * Bước 2: So group_id và trả -1/0/1 để các nhóm trùng ID nằm cạnh nhau khi sắp xếp.
     */
    const RankedGroup *left = a, *right = b;
    return (left->group->group_id > right->group->group_id) -
           (left->group->group_id < right->group->group_id);
}

/**
 * @brief So sánh thứ tự.
 * @param[in] a Địa chỉ phần tử thứ nhất do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @param[in] b Địa chỉ phần tử thứ hai do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int compare_order(const void *a, const void *b)
{
    /*
     * Bước 1: Đọc giá trị order của hai RankedGroup.
     * Bước 2: Trả dấu so sánh để sắp theo thứ tự ngẫu nhiên đã gán.
     */
    const RankedGroup *left = a, *right = b;
    return (left->order > right->order) - (left->order < right->order);
}

/**
 * @brief So sánh <code>buckets</code>.
 * @param[in] a Địa chỉ phần tử thứ nhất do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @param[in] b Địa chỉ phần tử thứ hai do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int compare_buckets(const void *a, const void *b)
{
    /*
     * Bước 1: So section_position trước để tách ứng viên theo phần thi.
     * Bước 2: Nếu cùng section, so lần lượt các lượng câu theo độ khó; trả 0 khi toàn bộ cấu hình
     * giống nhau.
     */
    const GroupCandidate *left = ((const RankedGroup *)a)->group;
    const GroupCandidate *right = ((const RankedGroup *)b)->group;
    if (left->section_position != right->section_position)
        return left->section_position < right->section_position ? -1 : 1;
    for (int level = 0; level < LEVEL_COUNT; ++level) {
        if (left->difficulty_counts[level] != right->difficulty_counts[level])
            return left->difficulty_counts[level] < right->difficulty_counts[level] ? -1 : 1;
    }
    return 0;
}

/**
 * @brief So sánh <code>placement</code>.
 * @param[in] a Địa chỉ phần tử thứ nhất do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @param[in] b Địa chỉ phần tử thứ hai do qsort chuyển vào, được đọc theo kiểu phần tử của
 *   mảng sắp xếp.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int compare_placement(const void *a, const void *b)
{
    /*
     * Bước 1: So section_position rồi type_position để giữ thứ tự phần/loại câu.
     * Bước 2: Nếu cả hai bằng nhau, dùng compare_order để thay đổi thứ tự giữa các nhóm cùng loại.
     */
    const GroupCandidate *left = ((const RankedGroup *)a)->group;
    const GroupCandidate *right = ((const RankedGroup *)b)->group;
    if (left->section_position != right->section_position)
        return left->section_position < right->section_position ? -1 : 1;
    if (left->type_position != right->type_position)
        return left->type_position < right->type_position ? -1 : 1;
    return compare_order(a, b);
}

/**
 * @brief Xếp thứ tự <code>groups</code>.
 * @param[in] candidates Các nhóm câu đủ điều kiện từ kho do bên gọi cung cấp.
 * @param[in] sections Số phần thi trong cấu hình, dùng để giới hạn vị trí phần của mỗi nhóm
 *   ứng viên.
 * @param[out] out Nhận mảng RankedGroup mới có candidates->count ô. Bên gọi phải giải phóng
 *   mảng khi dùng xong.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INSUFFICIENT_QUESTIONS khi kho không đủ câu phù hợp; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode rank_groups(const CandidateList *candidates, size_t sections, RankedGroup **out)
{
    /*
     * Bước 1: Kiểm tra ứng viên, số section, danh sách không rỗng, giới hạn cấp phát và libsodium.
     * Bước 2: Cấp phát RankedGroup; kiểm tra từng nhóm có ID/section hợp lệ, tổng độ khó khớp
     * question_count rồi gán order ngẫu nhiên.
     * Bước 3: Sắp theo group_id để phát hiện ID trùng; dọn mảng khi lỗi, chỉ bàn giao mảng đã kiểm tra
     * đầy đủ.
     */
    if (!candidates || (candidates->count && !candidates->items) || sections == 0 || sections > MAX_SECTIONS)
        return APP_INVALID_PAYLOAD;
    if (!candidates->count) return APP_INSUFFICIENT_QUESTIONS;
    if (candidates->count > SIZE_MAX / sizeof **out || sodium_init() < 0) return APP_INTERNAL_ERROR;
    RankedGroup *ranked = malloc(candidates->count * sizeof *ranked);
    if (!ranked) return APP_INTERNAL_ERROR;
    for (size_t i = 0; i < candidates->count; ++i) {
        const GroupCandidate *group = &candidates->items[i];
        int64_t count = 0;
        for (int level = 0; level < LEVEL_COUNT; ++level) {
            const int64_t n = group->difficulty_counts[level];
            if (n < 0 || n > NQ_MAX_SAFE_INTEGER - count) { free(ranked); return APP_INVALID_PAYLOAD; }
            count += n;
        }
        if (group->group_id <= 0 || group->section_position < 1 ||
            group->section_position > (int64_t)sections || count <= 0 || count != group->question_count) {
            free(ranked);
            return APP_INVALID_PAYLOAD;
        }
        /* Gán một giá trị ngẫu nhiên cho từng ứng viên. Các bước chọn sau dùng giá trị này để
         * thay đổi thứ tự thử giữa những nhóm cùng điều kiện.
         */
        ranked[i] = (RankedGroup){ group, randombytes_random() };
    }
    /* Xếp theo ID để hai bản ghi trùng ID nằm cạnh nhau. Nếu phát hiện trùng, trả lỗi đầu vào
     * thay vì cho cùng nhóm tham gia bốc hai lần.
     */
    qsort(ranked, candidates->count, sizeof *ranked, compare_ids);
    for (size_t i = 1; i < candidates->count; ++i) {
        if (ranked[i - 1].group->group_id == ranked[i].group->group_id) {
            free(ranked);
            return APP_INVALID_PAYLOAD;
        }
    }
    *out = ranked;
    return APP_OK;
}

/**
 * @brief Tạo <code>selection</code>.
 * @param[in] picked Giá trị <code>picked</code> do bên gọi truyền vào.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @param[in] order_types Giá trị thứ tự <code>types</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận các vị trí và ID nhóm câu đã chọn khi thao tác có kết
 *   quả.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode make_selection(RankedGroup *picked, size_t count, bool order_types, GroupSelection *out)
{
    /*
     * Bước 1: Gán lại order ngẫu nhiên và sắp các nhóm đã chọn theo placement hoặc order theo cờ
     * order_types.
     * Bước 2: Cấp phát SelectedGroup, đánh số position tăng riêng trong từng section.
     * Bước 3: Bàn giao GroupSelection gồm mảng và count; lỗi cấp phát trả lỗi nội bộ.
     */
    for (size_t i = 0; i < count; ++i) picked[i].order = randombytes_random();
    qsort(picked, count, sizeof *picked, order_types ? compare_placement : compare_order);
    SelectedGroup *items = malloc(count * sizeof *items);
    if (!items) return APP_INTERNAL_ERROR;
    int64_t positions[MAX_SECTIONS] = {0};
    /* Khi ghép theo tổng, đề JLPT có nhiều phần; custom chỉ có một phần. */
    for (size_t i = 0; i < count; ++i) {
        const GroupCandidate *group = picked[i].group;
        items[i] = (SelectedGroup){ group->group_id, group->section_position,
                                   ++positions[group->section_position - 1] };
    }
    *out = (GroupSelection){ items, count };
    return APP_OK;
}

/**
 * @brief Chừa chỗ cho <code>sections</code>.
 * @param[in] first Giá trị <code>first</code> do bên gọi truyền vào.
 * @param[in] sections Các phần thi của cấu hình; nếu tham số là số, đây là số phần được phép
 *   khi ghép.
 * @param[in] section Giá trị phần thi do bên gọi truyền vào.
 * @param[in] covered Giá trị <code>covered</code> do bên gọi truyền vào.
 * @param[in] need Giá trị <code>need</code> do bên gọi truyền vào.
 * @param[out] picked Ô nhận <code>picked</code> do hàm tính từ dữ liệu đầu vào.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool reserve_sections(const RankedGroup *first[MAX_SECTIONS][LEVEL_COUNT], size_t sections,
                             size_t section, unsigned covered, int64_t need[LEVEL_COUNT],
                             RankedGroup *picked, size_t *count)
{
    /*
     * Bước 1: Nếu đã xét hết section thì thành công; section đã được covered được bỏ qua.
     * Bước 2: Với section còn trống, thử một nhóm ở độ khó còn quota, giảm need và thêm vào picked.
     * Bước 3: Đệ quy sang section tiếp theo; nếu nhánh không khả thi thì phục hồi need/count để thử độ
     * khó khác.
     */
    if (section == sections) return true;
    if (covered & (1u << section))
        return reserve_sections(first, sections, section + 1, covered, need, picked, count);
    for (int level = 0; level < LEVEL_COUNT; ++level) {
        if (!need[level] || !first[section][level]) continue;
        --need[level];
        picked[(*count)++] = *first[section][level];
        if (reserve_sections(first, sections, section + 1, covered, need, picked, count)) return true;
        ++need[level];
        --*count;
    }
    return false;
}

/**
 * @brief Tìm vị trí độ khó có một câu trong nhóm chứa một câu.
 * @param[in] group Ứng viên từ kho, giữ số câu của nhóm ở mỗi độ khó.
 * @return Chỉ số đầu tiên có số câu bằng 1, đếm từ 0. Trả 0 mặc định nếu không tìm thấy.
 */
static int singleton_level(const GroupCandidate *group)
{
    /*
     * Bước 1: Duyệt các mức độ khó của nhóm singleton để tìm mức có đúng một câu.
     * Bước 2: Trả chỉ số mức tìm được, hoặc 0 theo giá trị dự phòng hiện tại nếu không có mức khớp.
     */
    for (int i = 0; i < LEVEL_COUNT; ++i)
        if (group->difficulty_counts[i] == 1) return i;
    return 0;
}

/**
 * @brief Kiểm tra <code>fill</code> <code>singletons</code>.
 * @param[in] pool Giá trị tập ứng viên do bên gọi truyền vào.
 * @param[in] size Số byte của đối tượng hoặc vùng dữ liệu được truyền vào.
 * @param[in] sections Các phần thi của cấu hình; nếu tham số là số, đây là số phần được phép
 *   khi ghép.
 * @param[in] frame Giá trị khung bản tin do bên gọi truyền vào.
 * @param[out] picked Ô nhận <code>picked</code> do hàm tính từ dữ liệu đầu vào.
 * @param[out] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @return true khi hoàn thành việc đọc hoặc ghi được yêu cầu; false khi không thể hoàn thành.
 */
static bool fill_singletons(const RankedGroup *pool, size_t size, size_t sections,
                           const SearchFrame *frame, RankedGroup *picked, size_t *count)
{
    /*
     * Bước 1: Lập bảng ứng viên đầu tiên theo section/độ khó và sao chép quota còn thiếu từ frame.
     * Bước 2: Gọi reserve_sections để mỗi section chưa covered có ít nhất một nhóm.
     * Bước 3: Duyệt pool để bù quota còn lại, bỏ qua nhóm đã đặt trước; chỉ thành công khi không độ
     * khó nào còn thiếu.
     */
    const RankedGroup *first[MAX_SECTIONS][LEVEL_COUNT] = {{0}};
    for (size_t i = 0; i < size; ++i) {
        const GroupCandidate *group = pool[i].group;
        const int level = singleton_level(group);
        if (!first[group->section_position - 1][level]) first[group->section_position - 1][level] = &pool[i];
    }
    int64_t need[LEVEL_COUNT];
    memcpy(need, frame->need, sizeof need);
    *count = 0;
    /* Đặt trước một nhóm cho mỗi phần chưa có câu. Nếu dùng hết quota của một độ khó quá sớm,
     * phần còn trống có thể không còn nhóm phù hợp.
     */
    if (!reserve_sections(first, sections, 0, frame->covered, need, picked, count)) return false;

    /* Bù đúng số câu từng độ khó còn thiếu rồi bỏ qua nhóm đã đặt trước để một nhóm không được
     * tính hai lần.
     */
    const size_t reserved = *count;
    for (size_t i = 0; i < size; ++i) {
        const int level = singleton_level(pool[i].group);
        if (!need[level]) continue;
        bool already_picked = false;
        for (size_t j = 0; j < reserved; ++j)
            if (picked[j].group == pool[i].group) already_picked = true;
        if (!already_picked) { --need[level]; picked[(*count)++] = pool[i]; }
    }
    for (int level = 0; level < LEVEL_COUNT; ++level)
        if (need[level]) return false;
    return true;
}

/**
 * @brief Tìm ô ghi nhớ cho trạng thái tìm kiếm theo độ sâu, số phần đã phủ và số câu còn thiếu.
 * @param[in] memo Bảng MEMO_SIZE ô do hàm tìm kiếm quản lý.
 * @param[in] depth Vị trí nhóm phân loại đang xét trong lượt tìm.
 * @param[in] frame Trạng thái hiện tại, cung cấp tập phần đã phủ và số câu còn cần theo từng độ
 *   khó.
 * @return Địa chỉ ô trong memo. Hai trạng thái có thể rơi vào một ô, nên bên gọi cần kiểm tra
 *   khóa trước khi dùng kết quả cũ.
 */
static FailedState *memo_slot(FailedState *memo, size_t depth, const SearchFrame *frame)
{
    /*
     * Bước 1: Khởi tạo hash từ depth và tập section đã covered.
     * Bước 2: Trộn từng quota need theo cơ số 31, lấy modulo MEMO_SIZE và trả địa chỉ ô nhớ trạng thái
     * tương ứng.
     */
    size_t hash = depth * 31 + frame->covered;
    for (int i = 0; i < LEVEL_COUNT; ++i) hash = hash * 31 + (size_t)frame->need[i];
    return &memo[hash % MEMO_SIZE];
}

/**
 * @brief Tính số nhóm tối thiểu và tối đa có thể chọn từ loại đang xét.
 * @param[in,out] frame Trạng thái chứa số câu còn thiếu theo độ khó. Hàm ghi cận dưới, cận trên
 *   và hướng thử.
 * @param[in] bucket Các nhóm cùng kiểu phân bố độ khó, cho biết số nhóm và số câu mỗi độ khó
 *   trong một nhóm.
 * @param[in] suffix Số câu tối đa còn có thể lấy từ các loại nhóm ở phía sau, theo từng độ khó.
 * @return true nếu còn khoảng hợp lệ để thử. false nếu các nhóm còn lại không bù được số câu
 *   thiếu hoặc cận dưới lớn hơn cận trên.
 */
static bool set_range(SearchFrame *frame, const Bucket *bucket, const int64_t *suffix)
{
    /*
     * Bước 1: Bắt đầu maximum bằng số nhóm trong bucket, xét từng độ khó với quota còn thiếu và phần
     * suffix có thể bù.
     * Bước 2: Thu hẹp maximum theo quota và nâng minimum theo số câu suffix không đáp ứng; trả false
     * nếu bucket không thể bù thiếu.
     * Bước 3: Lưu minimum, chọn chiều duyệt ngẫu nhiên và trả khoảng chọn có khả thi hay không.
     */
    size_t minimum = 0;
    frame->maximum = bucket->count;
    for (int level = 0; level < LEVEL_COUNT; ++level) {
        const int64_t per_group = bucket->levels[level];
        const int64_t deficit = frame->need[level] - suffix[level];
        if (!per_group) {
            if (deficit > 0) return false;
            continue;
        }
        const size_t maximum = (size_t)(frame->need[level] / per_group);
        if (maximum < frame->maximum) frame->maximum = maximum;
        if (deficit > 0) {
            const size_t needed = (size_t)(1 + (deficit - 1) / per_group);
            if (needed > minimum) minimum = needed;
        }
    }
    frame->minimum = minimum;
    frame->descending = randombytes_uniform(2) != 0;
    return minimum <= frame->maximum;
}

/**
 * @brief Khớp tổng mỗi độ khó, giữ nguyên nhóm và chọn ít nhất một nhóm cho mỗi phần.
 * @param[in] candidates Các nhóm câu đủ điều kiện từ kho do bên gọi cung cấp.
 * @param[in] quotas Giá trị <code>quotas</code> do bên gọi truyền vào.
 * @param[in] sections Các phần thi của cấu hình; nếu tham số là số, đây là số phần được phép
 *   khi ghép.
 * @param[out] out Ô của bên gọi nhận các vị trí và ID nhóm câu đã chọn khi thao tác có kết
 *   quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; APP_INSUFFICIENT_QUESTIONS khi
 *   kho không đủ câu phù hợp; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode select_groups_total(const CandidateList *candidates, const int64_t quotas[5], size_t sections,
                                 GroupSelection *out, AppError *error)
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

    RankedGroup *ranked = NULL;
    AppErrorCode code = rank_groups(candidates, sections, &ranked);
    if (code != APP_OK) return questions_result(error, code);
    const size_t size = candidates->count;
    size_t singles = 0, end = size;
    /* Gom câu lẻ sang đầu, nhóm nhiều câu sang cuối; bỏ nhóm đã vượt quota. */
    /* Bước 2: Bỏ nhóm vượt bất kỳ quota nào rồi đưa nhóm một câu lên đầu để dùng bù số câu còn
     * thiếu.
     */
    for (size_t i = 0; i < end;) {
        const GroupCandidate *group = ranked[i].group;
        bool fits = true;
        for (int j = 0; j < LEVEL_COUNT; ++j)
            if (group->difficulty_counts[j] > quotas[j]) fits = false;
        if (!fits) ranked[i] = ranked[--end];
        else {
            if (group->question_count == 1) {
                RankedGroup item = ranked[i];
                ranked[i] = ranked[singles];
                ranked[singles++] = item;
            }
            ++i;
        }
    }
    qsort(ranked, singles, sizeof *ranked, compare_order);
    qsort(ranked + singles, end - singles, sizeof *ranked, compare_buckets);

    Bucket *buckets = calloc(end - singles + 1, sizeof *buckets);
    SearchFrame *stack = calloc(end - singles + 1, sizeof *stack);
    FailedState *memo = calloc(MEMO_SIZE, sizeof *memo);
    RankedGroup *picked = malloc(size * sizeof *picked);
    if (!buckets || !stack || !memo || !picked) { code = APP_INTERNAL_ERROR; goto done; }

    /* Bước 3: Gom các nhóm nhiều câu theo cùng phần thi và phân bố độ khó. Trong mỗi nhóm phân
     * loại, thử theo thứ tự đã xáo ngẫu nhiên.
     */
    size_t bucket_count = 0;
    for (size_t first = singles; first < end;) {
        size_t last = first + 1;
        while (last < end && compare_buckets(&ranked[first], &ranked[last]) == 0) ++last;
        qsort(ranked + first, last - first, sizeof *ranked, compare_order);
        Bucket *bucket = &buckets[bucket_count++];
        bucket->first = first;
        bucket->count = last - first;
        bucket->mask = 1u << (ranked[first].group->section_position - 1);
        memcpy(bucket->levels, ranked[first].group->difficulty_counts, sizeof bucket->levels);
        first = last;
    }
    /* Bước 4: Tính lượng câu còn có thể lấy ở phần kho chưa xét. Nếu đang thiếu 3 câu mức 2 mà
     * phần còn lại chỉ có 2, bỏ nhánh này ngay.
     */
    int64_t (*caps)[LEVEL_COUNT] = calloc(bucket_count + 1, sizeof *caps);
    unsigned *coverage = calloc(bucket_count + 1, sizeof *coverage);
    if (!caps || !coverage) { free(caps); free(coverage); code = APP_INTERNAL_ERROR; goto done; }
    for (size_t i = 0; i < singles; ++i) {
        ++caps[bucket_count][singleton_level(ranked[i].group)];
        coverage[bucket_count] |= 1u << (ranked[i].group->section_position - 1);
    }
    for (size_t i = bucket_count; i-- > 0;) {
        coverage[i] = coverage[i + 1] | buckets[i].mask;
        for (int level = 0; level < LEVEL_COUNT; ++level) {
            const int64_t need = quotas[level] - caps[i + 1][level];
            const int64_t per_group = buckets[i].levels[level];
            int64_t addition = 0;
            if (need > 0 && per_group > 0) {
                const int64_t needed_groups = 1 + (need - 1) / per_group;
                addition = buckets[i].count >= (uint64_t)needed_groups ? need : (int64_t)buckets[i].count * per_group;
            }
            caps[i][level] = caps[i + 1][level] + addition;
        }
    }

    /* Bước 5: Thử số nhóm cần lấy ở từng loại. Khi không thể phủ đủ phần thi hoặc đủ số câu, quay
     * lui để thử số lượng khác.
     */
    memcpy(stack[0].need, quotas, sizeof stack[0].need);
    const unsigned full_mask = (1u << sections) - 1;
    code = APP_INSUFFICIENT_QUESTIONS;
    for (size_t depth = 0;;) {
        SearchFrame *frame = &stack[depth];
        FailedState *entry = memo_slot(memo, depth, frame);
        if (!frame->entered) {
            frame->entered = true;
            bool possible = (frame->covered | coverage[depth]) == full_mask;
            if (entry->valid && entry->depth == depth && entry->state.covered == frame->covered &&
                memcmp(entry->state.need, frame->need, sizeof frame->need) == 0) possible = false;
            for (int level = 0; level < LEVEL_COUNT; ++level)
                if (frame->need[level] > caps[depth][level]) possible = false;
            /* Khi đã xét hết nhóm nhiều câu, thử bù bằng nhóm một câu. Chỉ trả kết quả nếu các
             * phần và toàn bộ quota đều khớp.
             */
            if (possible && depth == bucket_count) {
                size_t count = 0;
                if (fill_singletons(ranked, singles, sections, frame, picked, &count)) {
                    for (size_t i = 0; i < depth; ++i) {
                        const size_t take = stack[i].taken;
                        for (size_t j = 0; j < take; ++j) picked[count++] = ranked[buckets[i].first + j];
                    }
                    code = make_selection(picked, count, sections > 1, out);
                    break;
                }
            }
            frame->exhausted = !possible || depth == bucket_count ||
                !set_range(frame, &buckets[depth], caps[depth + 1]);
        }
        if (frame->exhausted || frame->next > frame->maximum - frame->minimum) {
            *entry = (FailedState){ .depth = depth, .state = *frame, .valid = true };
            if (depth == 0) break;
            --depth;
            continue;
        }
        frame->taken = frame->descending ? frame->maximum - frame->next : frame->minimum + frame->next;
        ++frame->next;
        const int64_t take = (int64_t)frame->taken;
        const Bucket *bucket = &buckets[depth];
        SearchFrame child = { .covered = frame->covered | (take ? bucket->mask : 0u) };
        for (int level = 0; level < LEVEL_COUNT; ++level)
            child.need[level] = frame->need[level] - take * bucket->levels[level];
        stack[++depth] = child;
    }
    free(caps);
    free(coverage);

done:
    free(picked);
    free(memo);
    free(stack);
    free(buckets);
    free(ranked);
    return questions_result(error, code);
}

/**
 * @brief Chọn theo dạng và đơn vị kho; dùng quota độ khó trước quota wildcard.
 * @param[in] candidates Các nhóm câu đủ điều kiện từ kho do bên gọi cung cấp.
 * @param[in] quotas Giá trị <code>quotas</code> do bên gọi truyền vào.
 * @param[in] quota_count Giá trị số chỉ tiêu do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận các vị trí và ID nhóm câu đã chọn khi thao tác có kết
 *   quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; APP_INSUFFICIENT_QUESTIONS khi
 *   kho không đủ câu phù hợp; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode select_groups_by_type(const CandidateList *candidates, const TypeQuota *quotas,
                                   size_t quota_count, GroupSelection *out, AppError *error)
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

    RankedGroup *ranked = NULL;
    AppErrorCode code = rank_groups(candidates, 1, &ranked);
    if (code != APP_OK) return questions_result(error, code);
    const size_t size = candidates->count;
    RankedGroup *picked = malloc(size * sizeof *picked);
    if (!picked) { free(ranked); return questions_result(error, APP_INTERNAL_ERROR); }
    qsort(ranked, size, sizeof *ranked, compare_order);
    size_t count = 0;
    /* Bước 2: Xếp quota có độ khó cụ thể trước. Ví dụ cần một nhóm đọc mức 3 và một nhóm đọc bất
     * kỳ thì giữ nhóm mức 3 cho quota chặt trước.
     */
    for (int wildcard = 0; wildcard < 2 && code == APP_OK; ++wildcard) {
        for (size_t i = 0; i < quota_count && code == APP_OK; ++i) {
            const TypeQuota *q = &quotas[i];
            if (q->difficulty.has_value == (wildcard != 0)) continue;
            int64_t remaining = q->quantity;
            for (size_t j = 0; j < size && remaining; ++j) {
                const GroupCandidate *group = ranked[j].group;
                if (!group || group->question_type != q->question_type ||
                    (group->selection_unit == UNIT_QUESTION && group->question_count != 1) ||
                    (!wildcard && (!group->selection_difficulty.has_value ||
                                   group->selection_difficulty.value != q->difficulty.value))) continue;
                picked[count++] = ranked[j];
                /* Đánh dấu nhóm vừa lấy để quota sau không lấy lại. Với dạng chọn theo nhóm, nhận
                 * một nhóm làm giảm số lượng cần đúng một đơn vị.
                 */
                ranked[j].group = NULL;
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
