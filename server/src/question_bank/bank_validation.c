/* T09.2.2 - Đinh Văn Phạm Việt: chuẩn hóa tên và kiểm tra kích thước DTO chủ đề. */
#include "bank_internal.h"

const char *const bank_categories[4] = {"vocabulary", "grammar", "reading", "listening"};
const char *const bank_units[2] = {"question", "group"};
const char *const bank_levels[6] = {NULL, "N1", "N2", "N3", "N4", "N5"};

/**
 * @brief Đọc một code point UTF-8; từ chối NUL, overlong, surrogate và chuỗi dở.
 * @param[in] text Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] offset Vị trí bắt đầu đọc hoặc ghi, tính từ đầu dữ liệu liên quan.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool codepoint(StringView text, size_t *offset, uint32_t *out)
{
    unsigned char first = (unsigned char)text.data[(*offset)++];
    if (!first) return false;
    if (first < 0x80) { *out = first; return true; }
    size_t count = first >= 0xc2 && first <= 0xdf ? 1 : first >= 0xe0 && first <= 0xef ? 2
        : first >= 0xf0 && first <= 0xf4 ? 3 : 0;
    if (!count || count > text.length - *offset) return false;
    uint32_t value = first & ((1u << (6u - count)) - 1u);
    const uint32_t minimum = count == 1 ? 0x80 : count == 2 ? 0x800 : 0x10000;
    for (size_t i = 0; i < count; ++i) {
        unsigned char next = (unsigned char)text.data[(*offset)++];
        if ((next & 0xc0) != 0x80) return false;
        value = (value << 6) | (next & 0x3f);
    }
    if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return false;
    *out = value;
    return true;
}

/**
 * @brief Kiểm tra view UTF-8/NUL không cấp phát; chấp nhận chuỗi rỗng, phân biệt view NULL
 *   lỗi.
 * @param[in] input Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
bool bank_text_valid(StringView input)
{
    if (!input.data) return input.length == 0;
    for (size_t offset = 0; offset < input.length;) {
        uint32_t point;
        if (!codepoint(input, &offset, &point)) return false;
    }
    return true;
}

/**
 * @brief Cùng tập khoảng trắng dùng khi trim tên tài khoản; giữ nguyên chữ và khoảng trắng
 *   giữa tên.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool whitespace(uint32_t value)
{
    return (value >= 9 && value <= 13) || value == 32 || value == 0xa0 || value == 0x1680
        || (value >= 0x2000 && value <= 0x200a) || value == 0x2028 || value == 0x2029
        || value == 0x202f || value == 0x205f || value == 0x3000 || value == 0xfeff;
}

/**
 * @brief Trả view đã trim; không thêm giới hạn ký tự khác với contract frame V1.
 * @param[in] input Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận chuỗi mượn gồm địa chỉ và số byte nội dung khi thao tác
 *   có kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn; mã từ bước được gọi nếu lỗi phát sinh ở
 *   đó.
 */
AppErrorCode bank_name_normalize(StringView input, StringView *out)
{
    if (!out || !input.data || !input.length) return APP_INVALID_PAYLOAD;
    if (input.length > NQ_MAX_FRAME_BYTES) return APP_PAYLOAD_TOO_LARGE;
    size_t start = input.length, end = 0;
    for (size_t offset = 0; offset < input.length;) {
        size_t begin = offset;
        uint32_t point;
        if (!codepoint(input, &offset, &point)) return APP_INVALID_PAYLOAD;
        if (!whitespace(point)) { if (start == input.length) start = begin; end = offset; }
    }
    if (end <= start) return APP_INVALID_PAYLOAD;
    *out = (StringView){input.data + start, end - start};
    return APP_OK;
}

/**
 * @brief Đếm byte JSON_COMPACT, gồm escape ký tự điều khiển, không tạo JSON trong service.
 * @param[in] text Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp.
 * @return Kích thước hoặc số byte đã tính cho <code>quoted</code> kích thước.
 */
static size_t quoted_size(const OwnedString *text)
{
    size_t size = 2;
    for (size_t i = 0; i < text->length; ++i) {
        unsigned char value = (unsigned char)text->data[i];
        size += value == '"' || value == '\\' || value == '\b' || value == '\f'
            || value == '\n' || value == '\r' || value == '\t' ? 2 : value < 0x20 ? 6 : 1;
        if (size > NQ_MAX_FRAME_BYTES) break;
    }
    return size;
}

/**
 * @brief Số chữ số thập phân của số nguyên không âm đã được kiểm tra miền.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return Kích thước hoặc số byte đã tính cho <code>digits</code>.
 */
static size_t digits(int64_t value)
{ size_t count = 1; while (value >= 10) { ++count; value /= 10; } return count; }

/**
 * @brief Kích thước object id/name của một Topic, chưa gồm envelope.
 * @param[in] topic Giá trị chủ đề do bên gọi truyền vào.
 * @return Kích thước hoặc số byte đã tính cho chủ đề kích thước.
 */
static size_t topic_size(const Topic *topic)
{ return sizeof("{\"id\":,\"name\":}") - 1 + digits(topic->id) + quoted_size(&topic->name); }

/**
 * @brief Dự trù envelope với request ID/action dài nhất và server_time lớn nhất của V1.
 * @return Kích thước hoặc số byte đã tính cho <code>envelope</code> kích thước.
 */
static size_t envelope_size(void)
{
    return sizeof("{\"version\":1,\"type\":\"response\",\"request_id\":\"\",\"action\":\"\",\"ok\":true,\"server_time\":9007199254740991,\"payload\":}") - 1
        + NQ_MAX_REQUEST_ID_BYTES + NQ_MAX_ACTION_BYTES;
}

/**
 * @brief Giữ cả tên sau JSON escape vừa một response tạo/sửa với envelope tối đa.
 * @param[in] topic Giá trị chủ đề do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_topic_fits(const Topic *topic)
{
    return envelope_size() + sizeof("{\"topic\":}") - 1 + topic_size(topic) <= NQ_MAX_FRAME_BYTES
        ? APP_OK : APP_PAYLOAD_TOO_LARGE;
}

/**
 * @brief Chặn payload trang đã vượt trần; envelope thực tế được codec kiểm tra tại handler.
 * @param[in] page Giá trị trang dữ liệu do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_topics_payload_fits(const TopicPage *page)
{
    size_t size = sizeof("{\"items\":[],\"limit\":,\"offset\":,\"has_more\":}") - 1
        + digits(page->page.limit) + digits(page->page.offset) + (page->has_more ? 4 : 5);
    for (size_t i = 0; i < page->count; ++i) {
        size += topic_size(&page->items[i]) + (i ? 1 : 0);
        if (size > NQ_MAX_FRAME_BYTES) return APP_PAYLOAD_TOO_LARGE;
    }
    return APP_OK;
}

/**
 * @brief Kiểm tra filter C đã chuẩn hóa; cờ has_* phân biệt omit với null/custom.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_filter_validate(const BankFilter *filter)
{
    if (!filter || !bank_page_valid(&filter->page)
        || filter->entry_kind < BANK_ENTRY_ANY || filter->entry_kind > BANK_ENTRY_GROUP
        || (filter->topic_id.has_value && !bank_id(filter->topic_id.value))
        || (filter->question_difficulty.has_value && (filter->question_difficulty.value < 1 || filter->question_difficulty.value > 5))
        || (filter->has_group_difficulty && filter->group_difficulty.has_value
            && (filter->group_difficulty.value < 1 || filter->group_difficulty.value > 5))
        || (filter->has_jlpt_level && (filter->jlpt_level < LEVEL_NONE || filter->jlpt_level > LEVEL_N5))
        || (filter->has_question_type && (filter->question_type < QUESTION_TYPE_NONE
            || filter->question_type > QUESTION_LISTENING_INTEGRATED))) return APP_INVALID_PAYLOAD;
    return APP_OK;
}
