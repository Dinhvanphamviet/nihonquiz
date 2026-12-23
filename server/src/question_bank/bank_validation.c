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
    /*
     * Bước 1: Đọc byte đầu, từ chối NUL; ASCII được trả ngay, byte đầu UTF-8 nhiều byte quyết định số
     * byte còn lại.
     * Bước 2: Kiểm tra độ dài và từng continuation byte, ghép các bit thành code point.
     * Bước 3: Loại mã hóa dư byte, surrogate và giá trị vượt U+10FFFF; chỉ ghi out khi hợp lệ.
     */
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
    /*
     * Bước 1: Nếu data NULL, chỉ chấp nhận length=0.
     * Bước 2: Duyệt hết chuỗi bằng codepoint; trả false khi gặp UTF-8 sai hoặc NUL, true khi toàn bộ
     * hợp lệ.
     */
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
    /*
     * Bước 1: Đối chiếu code point với khoảng trắng ASCII và các code point/range Unicode được liệt
     * kê.
     * Bước 2: Trả true nếu có một điều kiện khớp, false cho các giá trị còn lại.
     */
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
    /*
     * Bước 1: Kiểm tra out, dữ liệu không rỗng và giới hạn frame.
     * Bước 2: Duyệt UTF-8 hợp lệ, tìm biên đầu/cuối của phần không phải khoảng trắng Unicode.
     * Bước 3: Từ chối tên chỉ có khoảng trắng; trả StringView mượn phần tên đã cắt biên.
     */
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
    /*
     * Bước 1: Khởi tạo kích thước bằng 2 cho cặp dấu nháy JSON.
     * Bước 2: Duyệt từng byte và cộng số byte sau escape JSON; dừng sớm khi tổng đã vượt giới hạn
     * frame.
     */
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
{
    /*
     * Bước 1: Khởi tạo một chữ số để cả giá trị dưới 10 có độ dài đúng.
     * Bước 2: Chia lần lượt cho 10 và tăng bộ đếm cho đến khi không còn chữ số cao hơn.
     */
    size_t count = 1; while (value >= 10) { ++count; value /= 10; } return count;
}

/**
 * @brief Kích thước object id/name của một Topic, chưa gồm envelope.
 * @param[in] topic Giá trị chủ đề do bên gọi truyền vào.
 * @return Kích thước hoặc số byte đã tính cho chủ đề kích thước.
 */
static size_t topic_size(const Topic *topic)
{
    /*
     * Bước 1: Tính số byte cố định của object id/name và độ dài thập phân của ID.
     * Bước 2: Cộng kích thước tên đã escape JSON qua quoted_size, trả tổng byte của một topic.
     */
    return sizeof("{\"id\":,\"name\":}") - 1 + digits(topic->id) + quoted_size(&topic->name);
}

/**
 * @brief Dự trù envelope với request ID/action dài nhất và server_time lớn nhất của V1.
 * @return Kích thước hoặc số byte đã tính cho <code>envelope</code> kích thước.
 */
static size_t envelope_size(void)
{
    /*
     * Bước 1: Lấy số byte cố định của envelope thành công với timestamp lớn nhất.
     * Bước 2: Cộng độ dài tối đa request ID và action để dự phòng phần header JSON.
     */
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
    /*
     * Bước 1: Cộng envelope dự phòng, wrapper topic và kích thước topic sau escape.
     * Bước 2: So tổng với NQ_MAX_FRAME_BYTES, trả APP_OK hoặc APP_PAYLOAD_TOO_LARGE.
     */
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
    /*
     * Bước 1: Tính byte khung payload phân trang, số chữ số limit/offset và độ dài boolean has_more.
     * Bước 2: Cộng lần lượt topic đã escape cùng dấu phẩy giữa item; vượt giới hạn frame thì trả lỗi
     * ngay.
     */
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
    /*
     * Bước 1: Kiểm tra filter, phân trang, entry_kind, topic ID và các miền độ khó nếu có.
     * Bước 2: Kiểm tra miền enum JLPT/question_type theo cờ hiện diện; mọi điều kiện hợp lệ thì trả
     * APP_OK.
     */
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
