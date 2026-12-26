/* T09.2.2 - Đinh Văn Phạm Việt: chuẩn hóa tên và kiểm tra kích thước DTO chủ đề. */
#include "bank_internal.h"
#include "name_whitespace.h"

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
    /* Từ chối byte mở đầu sai hoặc chuỗi UTF-8 bị cắt trước khi đọc các byte còn lại. */
    if (!count || count > text.length - *offset) return false;
    uint32_t value = first & ((1u << (6u - count)) - 1u);
    const uint32_t minimum = count == 1 ? 0x80 : count == 2 ? 0x800 : 0x10000;
    for (size_t i = 0; i < count; ++i) {
        unsigned char next = (unsigned char)text.data[(*offset)++];
        if ((next & 0xc0) != 0x80) return false;
        value = (value << 6) | (next & 0x3f);
    }
    /* Loại mã hóa dài hơn cần thiết, vùng surrogate và giá trị ngoài miền Unicode. */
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
    /* Kiểm tra giới hạn theo byte trước khi duyệt UTF-8 để phân biệt tên quá lớn với tên sai định dạng. */
    if (input.length > NQ_MAX_FRAME_BYTES) return APP_PAYLOAD_TOO_LARGE;
    size_t start = input.length, end = 0;
    for (size_t offset = 0; offset < input.length;) {
        size_t begin = offset;
        uint32_t point;
        if (!codepoint(input, &offset, &point)) return APP_INVALID_PAYLOAD;
        if (!name_whitespace(point)) { if (start == input.length) start = begin; end = offset; }
    }
    /* Sau khi cắt khoảng trắng, tên không có ký tự nào thì không được lưu vào kho. */
    if (end <= start) return APP_INVALID_PAYLOAD;
    *out = (StringView){input.data + start, end - start};
    return APP_OK;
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
    /* Tính cả hai dấu nháy và các byte escape JSON trong tên. */
    size_t name_size = 2;
    for (size_t i = 0; i < topic->name.length; ++i) {
        unsigned char value = (unsigned char)topic->name.data[i];
        name_size += value == '"' || value == '\\' || value == '\b' || value == '\f'
            || value == '\n' || value == '\r' || value == '\t' ? 2 : value < 0x20 ? 6 : 1;
        if (name_size > NQ_MAX_FRAME_BYTES) break;
    }
    return sizeof("{\"id\":,\"name\":}") - 1 + digits(topic->id) + name_size;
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
    const size_t envelope_size = sizeof("{\"version\":1,\"type\":\"response\",\"request_id\":\"\",\"action\":\"\",\"ok\":true,\"server_time\":9007199254740991,\"payload\":}") - 1
        + NQ_MAX_REQUEST_ID_BYTES + NQ_MAX_ACTION_BYTES;
    return envelope_size + sizeof("{\"topic\":}") - 1 + topic_size(topic) <= NQ_MAX_FRAME_BYTES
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
        /* Dừng khi tổng kích thước có cả phần bao JSON vượt giới hạn, tránh tạo phản hồi không gửi được. */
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
    /* Không chạy truy vấn nếu các tham số phân trang hoặc điều kiện lọc mâu thuẫn. */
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
