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

static int compare_ids(const void *a, const void *b)
{
    const RankedGroup *left = a, *right = b;
    return (left->group->group_id > right->group->group_id) -
           (left->group->group_id < right->group->group_id);
}

static int compare_order(const void *a, const void *b)
{
    const RankedGroup *left = a, *right = b;
    return (left->order > right->order) - (left->order < right->order);
}

static int compare_buckets(const void *a, const void *b)
{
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

static int compare_placement(const void *a, const void *b)
{
    const GroupCandidate *left = ((const RankedGroup *)a)->group;
    const GroupCandidate *right = ((const RankedGroup *)b)->group;
    if (left->section_position != right->section_position)
        return left->section_position < right->section_position ? -1 : 1;
    if (left->type_position != right->type_position)
        return left->type_position < right->type_position ? -1 : 1;
    return compare_order(a, b);
}

static AppErrorCode rank_groups(const CandidateList *candidates, size_t sections, RankedGroup **out)
{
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
        ranked[i] = (RankedGroup){ group, randombytes_random() };
    }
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

static AppErrorCode make_selection(RankedGroup *picked, size_t count, bool order_types, GroupSelection *out)
{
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

static bool reserve_sections(const RankedGroup *first[MAX_SECTIONS][LEVEL_COUNT], size_t sections,
                             size_t section, unsigned covered, int64_t need[LEVEL_COUNT],
                             RankedGroup *picked, size_t *count)
{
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

static int singleton_level(const GroupCandidate *group)
{
    for (int i = 0; i < LEVEL_COUNT; ++i)
        if (group->difficulty_counts[i] == 1) return i;
    return 0;
}

static bool fill_singletons(const RankedGroup *pool, size_t size, size_t sections,
                           const SearchFrame *frame, RankedGroup *picked, size_t *count)
{
    const RankedGroup *first[MAX_SECTIONS][LEVEL_COUNT] = {{0}};
    for (size_t i = 0; i < size; ++i) {
        const GroupCandidate *group = pool[i].group;
        const int level = singleton_level(group);
        if (!first[group->section_position - 1][level]) first[group->section_position - 1][level] = &pool[i];
    }
    int64_t need[LEVEL_COUNT];
    memcpy(need, frame->need, sizeof need);
    *count = 0;
    if (!reserve_sections(first, sections, 0, frame->covered, need, picked, count)) return false;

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

static FailedState *memo_slot(FailedState *memo, size_t depth, const SearchFrame *frame)
{
    size_t hash = depth * 31 + frame->covered;
    for (int i = 0; i < LEVEL_COUNT; ++i) hash = hash * 31 + (size_t)frame->need[i];
    return &memo[hash % MEMO_SIZE];
}

static bool set_range(SearchFrame *frame, const Bucket *bucket, const int64_t *suffix)
{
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

AppErrorCode select_groups_total(const CandidateList *candidates, const int64_t quotas[5], size_t sections,
                                 GroupSelection *out, AppError *error)
{
    if (!quotas || !out) return questions_result(error, APP_INVALID_PAYLOAD);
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

AppErrorCode select_groups_by_type(const CandidateList *candidates, const TypeQuota *quotas,
                                   size_t quota_count, GroupSelection *out, AppError *error)
{
    if (!out || !quotas || !quota_count) return questions_result(error, APP_INVALID_PAYLOAD);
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
                ranked[j].group = NULL;
                --remaining;
            }
            if (remaining) code = APP_INSUFFICIENT_QUESTIONS;
        }
    }
    if (code == APP_OK) code = make_selection(picked, count, true, out);
    free(picked);
    free(ranked);
    return questions_result(error, code);
}
