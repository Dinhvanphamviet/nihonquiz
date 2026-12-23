#include "protocol.h"
#include "password.h"
#include "validation_internal.h"
#include <math.h>
#include <string.h>

/**
 * @brief Kiểm tra trong miền an toàn số nguyên.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @param[in] min Cận dưới được chấp nhận.
 * @param[in] max Cận trên được chấp nhận.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode validate_safe_integer(int64_t value, int64_t min, int64_t max)
{
    /*
     * Bước 1: Kiểm tra hai cận thuộc miền số an toàn và min không lớn hơn max.
     * Bước 2: Trả APP_INVALID_PAYLOAD nếu value ngoài khoảng, nếu không trả APP_OK.
     */
    if (min < -NQ_MAX_SAFE_INTEGER || max > NQ_MAX_SAFE_INTEGER || min > max ||
        value < min || value > max) return APP_INVALID_PAYLOAD;
    return APP_OK;
}

/**
 * @brief Đọc trường số nguyên JSON, không ép chuỗi, boolean hoặc số thực thành số nguyên.
 * @param[in] object Object JSON được mượn.
 * @param[in] field Tên trường cần đọc.
 * @param[in] required true nếu trường bắt buộc; null không được coi là bỏ qua.
 * @param[in] min Cận dưới cho phép, trong miền số an toàn JavaScript.
 * @param[in] max Cận trên cho phép, không nhỏ hơn min.
 * @param[out] present Nhận true khi đọc được giá trị hợp lệ; false khi bỏ qua hoặc lỗi.
 * @param[out] out Nhận giá trị đã kiểm tra; đặt về 0 khi bỏ qua hoặc lỗi.
 * @return APP_OK khi hợp lệ hoặc trường tùy chọn không có; APP_INVALID_PAYLOAD khi dữ
 *   liệu/tham số sai.
 */
AppErrorCode protocol_read_integer(const json_t *object, const char *field, bool required,
                                   int64_t min, int64_t max, bool *present, int64_t *out)
{
    /*
     * Bước 1: Xóa present/out và kiểm tra object, tên trường cùng các con trỏ đầu ra.
     * Bước 2: Đọc trường; phân biệt trường bắt buộc bị thiếu với trường tùy chọn, yêu cầu kiểu
     * INTEGER.
     * Bước 3: Kiểm tra miền giá trị rồi mới đặt present=true và ghi số vào out.
     */
    if (present != NULL) *present = false;
    if (out != NULL) *out = 0;
    if (!json_is_object(object) || field == NULL || present == NULL || out == NULL)
        return APP_INVALID_PAYLOAD;
    const json_t *value = json_object_get(object, field);
    if (value == NULL) return required ? APP_INVALID_PAYLOAD : APP_OK;
    if (!json_is_integer(value)) return APP_INVALID_PAYLOAD;
    int64_t number = json_integer_value(value);
    AppErrorCode code = validate_safe_integer(number, min, max);
    if (code != APP_OK) return code;
    *present = true;
    *out = number;
    return APP_OK;
}

/**
 * @brief Kiểm tra phân trang offset và áp mặc định limit=20, offset=0 khi trường bị bỏ qua.
 * @param[in] input Dữ liệu phân trang được mượn; cờ has_limit/has_offset cho biết trường đã
 *   được gửi.
 * @param[out] out Phân trang đã chuẩn hóa; đặt về 0 khi lỗi. Limit trong 1..100, offset không
 *   âm và an toàn.
 * @return APP_OK hoặc APP_INVALID_PAYLOAD khi dữ liệu/tham số sai.
 */
AppErrorCode validate_pagination(const PaginationInput *input, Pagination *out)
{
    /*
     * Bước 1: Xóa đầu ra, kiểm tra con trỏ và chọn mặc định limit=20, offset=0 cho trường vắng.
     * Bước 2: Kiểm tra limit 1..100 và offset trong miền an toàn; chỉ ghi Pagination khi hợp lệ.
     */
    if (out != NULL) *out = (Pagination){0};
    if (input == NULL || out == NULL) return APP_INVALID_PAYLOAD;
    int64_t limit = input->has_limit ? input->limit : 20;
    int64_t offset = input->has_offset ? input->offset : 0;
    if (validate_safe_integer(limit, 1, 100) != APP_OK ||
        validate_safe_integer(offset, 0, NQ_MAX_SAFE_INTEGER) != APP_OK)
        return APP_INVALID_PAYLOAD;
    *out = (Pagination){ .limit = limit, .offset = offset };
    return APP_OK;
}

/**
 * @brief Kiểm tra phân trang cursor và áp giá trị mặc định khi trường bị bỏ qua.
 * @param[in] has_cursor true khi request có gửi cursor.
 * @param[in] cursor Cursor không âm; bỏ qua khi has_cursor=false.
 * @param[in] has_limit true khi request có gửi limit.
 * @param[in] limit Số mục yêu cầu; bỏ qua khi has_limit=false.
 * @param[in] default_limit Limit mặc định, trong 1..maximum_limit.
 * @param[in] maximum_limit Limit tối đa, là số nguyên dương an toàn JavaScript.
 * @param[out] out_cursor Nhận cursor đã kiểm tra, mặc định 0; đặt về 0 khi lỗi.
 * @param[out] out_limit Nhận limit đã kiểm tra; đặt về 0 khi lỗi.
 * @return APP_OK hoặc APP_INVALID_PAYLOAD khi dữ liệu/tham số sai.
 */
AppErrorCode validate_cursor_page(bool has_cursor, int64_t cursor, bool has_limit, int64_t limit,
                                  int64_t default_limit, int64_t maximum_limit,
                                  int64_t *out_cursor, int64_t *out_limit)
{
    /*
     * Bước 1: Xóa đầu ra và kiểm tra các con trỏ cùng quan hệ default_limit/maximum_limit.
     * Bước 2: Chọn cursor=0 và limit mặc định nếu caller không cung cấp, kiểm tra miền của cả hai.
     * Bước 3: Chỉ bàn giao cursor/limit khi tất cả kiểm tra thành công.
     */
    if (out_cursor != NULL) *out_cursor = 0;
    if (out_limit != NULL) *out_limit = 0;
    if (out_cursor == NULL || out_limit == NULL ||
        validate_safe_integer(maximum_limit, 1, NQ_MAX_SAFE_INTEGER) != APP_OK ||
        validate_safe_integer(default_limit, 1, maximum_limit) != APP_OK) return APP_INVALID_PAYLOAD;
    int64_t chosen_cursor = has_cursor ? cursor : 0;
    int64_t chosen_limit = has_limit ? limit : default_limit;
    if (validate_safe_integer(chosen_cursor, 0, NQ_MAX_SAFE_INTEGER) != APP_OK ||
        validate_safe_integer(chosen_limit, 1, maximum_limit) != APP_OK) return APP_INVALID_PAYLOAD;
    *out_cursor = chosen_cursor;
    *out_limit = chosen_limit;
    return APP_OK;
}

/**
 * @brief Kiểm tra request_id hoặc tên action theo định dạng ASCII của protocol.
 * @param[in] text Byte chuỗi được mượn, không cần NUL kết thúc.
 * @param[in] length Độ dài chuỗi, trong khoảng 1 đến 64 byte.
 * @param[in] action true để kiểm tra tên action; false để kiểm tra request_id.
 * @return true khi đúng định dạng, false khi sai hoặc text là NULL.
 */
bool protocol_identifier_valid(const char *text, size_t length, bool action)
{
    /*
     * Bước 1: Kiểm tra con trỏ, độ dài 1..64; action phải bắt đầu bằng chữ hoa ASCII.
     * Bước 2: Duyệt từng byte theo tập ký tự cho ID hoặc action, trả false ngay khi gặp ký tự cấm.
     */
    if (text == NULL || length == 0 || length > 64) return false;
    if (action && (text[0] < 'A' || text[0] > 'Z')) return false;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'
              || (!action && ((c >= 'a' && c <= 'z') || c == '-')))) return false;
    }
    return true;
}

/**
 * @brief Kiểm tra đệ quy chuỗi UTF-8, NUL và số hữu hạn trước khi dùng JSON trên dây.
 * @param[in] value Cây JSON được mượn, không bị thay đổi.
 * @return true khi dữ liệu hợp lệ; false khi sai dữ liệu hoặc không kiểm tra được chuỗi.
 */
bool protocol_json_wire_valid(const json_t *value)
{
    /* Bước 1: Với chuỗi/số thực, kiểm tra NUL, UTF-8 và tính hữu hạn của giá trị. */
    if (json_is_string(value)) {
        const char *text = json_string_value(value);
        size_t length = json_string_length(value);
        if (memchr(text, 0, length) != NULL) return false;
        /* Jansson cũng kiểm tra UTF-8 khi tạo chuỗi để serialize. */
        json_t *checked = json_stringn(text, length);
        if (checked == NULL) return false;
        json_decref(checked);
        return true;
    }
    if (json_is_real(value)) return isfinite(json_real_value(value));
    /* Bước 2: Với mảng/object, duyệt đệ quy toàn bộ phần tử, giá trị và kiểm tra key UTF-8. */
    if (json_is_array(value)) {
        size_t i; json_t *item;
        json_array_foreach(value, i, item) if (!protocol_json_wire_valid(item)) return false;
    } else if (json_is_object(value)) {
        const char *key; json_t *item;
        json_object_foreach((json_t *)value, key, item) {
            json_t *checked = json_string(key);
            if (checked == NULL) return false;
            json_decref(checked);
            if (!protocol_json_wire_valid(item)) return false;
        }
    } else if (!json_is_string(value) && !json_is_integer(value) && !json_is_real(value)
               && !json_is_boolean(value) && !json_is_null(value)) return false;
    /* Bước 3: Chấp nhận khi nhánh tương ứng hợp lệ; con trỏ không phải giá trị JSON đã bị từ chối. */
    return true;
}

/**
 * @brief Kiểm tra số nguyên JSON, không ép kiểu.
 * @param[in] value Giá trị JSON được mượn.
 * @param[in] minimum Cận dưới bao gồm.
 * @param[in] maximum Cận trên bao gồm.
 * @return true khi đúng kiểu và trong khoảng đã cho.
 */
static bool integer(const json_t *value, int64_t minimum, int64_t maximum)
{
    /*
     * Bước 1: Yêu cầu giá trị JSON là số nguyên trước khi đọc.
     * Bước 2: Chấp nhận khi số nằm trong khoảng minimum..maximum.
     */
    return json_is_integer(value) && json_integer_value(value) >= minimum
        && json_integer_value(value) <= maximum;
}

/**
 * @brief Kiểm tra chuỗi JSON theo số byte UTF-8.
 * @param[in] value Giá trị JSON được mượn.
 * @param[in] minimum Số byte tối thiểu.
 * @param[in] maximum Số byte tối đa.
 * @return true khi đúng kiểu và độ dài.
 */
static bool text(const json_t *value, size_t minimum, size_t maximum)
{
    /*
     * Bước 1: Yêu cầu giá trị JSON là chuỗi trước khi lấy độ dài.
     * Bước 2: So sánh số byte chuỗi với minimum và maximum, trả kết quả kiểm tra.
     */
    return json_is_string(value) && json_string_length(value) >= minimum
        && json_string_length(value) <= maximum;
}

/**
 * @brief So sánh chuỗi JSON với giá trị cố định, phân biệt hoa/thường.
 * @param[in] value Giá trị JSON được mượn.
 * @param[in] expected Chuỗi mong đợi, khác NULL.
 * @return true khi chuỗi khớp chính xác.
 */
static bool equals(const json_t *value, const char *expected)
{
    /*
     * Bước 1: Yêu cầu giá trị có kiểu chuỗi JSON.
     * Bước 2: So sánh nội dung với expected và trả true khi bằng nhau.
     */
    return json_is_string(value) && strcmp(json_string_value(value), expected) == 0;
}

/**
 * @brief Kiểm tra số nguyên JSON dương an toàn.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi hợp lệ.
 */
static bool positive(const json_t *value) {
    /*
     * Bước 1: Chọn miền số nguyên dương từ 1 đến NQ_MAX_SAFE_INTEGER.
     * Bước 2: Ủy quyền kiểm tra kiểu JSON và khoảng giá trị cho integer.
     */
    return integer(value, 1, NQ_MAX_SAFE_INTEGER);
}
/**
 * @brief Kiểm tra số nguyên JSON không âm an toàn.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi hợp lệ.
 */
static bool nonnegative(const json_t *value) {
    /*
     * Bước 1: Chọn miền số nguyên từ 0 đến NQ_MAX_SAFE_INTEGER.
     * Bước 2: Ủy quyền kiểm tra kiểu JSON và khoảng giá trị cho integer.
     */
    return integer(value, 0, NQ_MAX_SAFE_INTEGER);
}
/**
 * @brief Kiểm tra ID nullable.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi là null hoặc số nguyên dương an toàn.
 */
static bool nullable_id(const json_t *value) {
    /*
     * Bước 1: Chấp nhận ngay JSON null cho trường ID tùy chọn.
     * Bước 2: Với giá trị còn lại, yêu cầu ID là số nguyên dương qua positive.
     */
    return json_is_null(value) || positive(value);
}
/**
 * @brief Kiểm tra chuỗi nullable.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi là null hoặc chuỗi JSON.
 */
static bool nullable_text(const json_t *value) {
    /*
     * Bước 1: Chấp nhận JSON null cho trường chuỗi tùy chọn.
     * Bước 2: Nếu không null, yêu cầu kiểu JSON string và trả kết quả.
     */
    return json_is_null(value) || json_is_string(value);
}
/**
 * @brief Kiểm tra cấp JLPT.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi là N1 đến N5.
 */
static bool level(const json_t *value)
{
    /*
     * Bước 1: Lấy chuỗi JSON và yêu cầu đúng hai byte.
     * Bước 2: Kiểm tra ký tự đầu là N, ký tự sau từ 1 đến 5 để nhận cấp JLPT.
     */
    const char *s = json_string_value(value);
    return s != NULL && json_string_length(value) == 2 && s[0] == 'N' && s[1] >= '1' && s[1] <= '5';
}
/**
 * @brief Kiểm tra mã dạng câu hỏi đã biết.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi khớp danh mục wire.
 */
static bool question_type(const json_t *value)
{
    /*
     * Bước 1: Từ chối giá trị không phải chuỗi JSON.
     * Bước 2: Đối chiếu từng tên wire trong NQ_QUESTION_TYPES; trả false nếu không tên nào khớp.
     */
    if (!json_is_string(value)) return false;
#define MATCH_TYPE(symbol, wire) if (equals(value, #wire)) return true;
    NQ_QUESTION_TYPES(MATCH_TYPE)
#undef MATCH_TYPE
    return false;
}
/**
 * @brief Kiểm tra tên trạng thái đề.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi là waiting, running hoặc finished.
 */
static bool status(const json_t *value)
{
    /*
     * Bước 1: Đối chiếu chuỗi trạng thái với waiting và running.
     * Bước 2: Chấp nhận thêm finished; trả false nếu không khớp cả ba giá trị.
     */
    return equals(value, "waiting") || equals(value, "running") || equals(value, "finished");
}
/**
 * @brief Kiểm tra trường số nguyên tùy chọn; null không được coi là bỏ qua.
 * @param[in] object Object JSON được mượn.
 * @param[in] key Tên trường cần kiểm tra.
 * @param[in] min Cận dưới bao gồm.
 * @param[in] max Cận trên bao gồm.
 * @return true khi trường không có hoặc có giá trị nguyên trong khoảng cho phép.
 */
static bool optional_integer(const json_t *object, const char *key, int64_t min, int64_t max)
{
    /*
     * Bước 1: Lấy giá trị của key từ object.
     * Bước 2: Cho phép trường vắng; nếu có thì kiểm tra kiểu và khoảng số nguyên bằng integer.
     */
    const json_t *v = json_object_get(object, key);
    return v == NULL || integer(v, min, max);
}
/**
 * @brief Kiểm tra limit/offset tùy chọn, không áp mặc định.
 * @param[in] p Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi giá trị hợp lệ.
 */
static bool paging(const json_t *p)
{
    /*
     * Bước 1: Kiểm tra trường limit tùy chọn trong khoảng 1..100.
     * Bước 2: Kiểm tra offset tùy chọn trong khoảng 0..NQ_MAX_SAFE_INTEGER và kết hợp hai kết quả.
     */
    return optional_integer(p, "limit", 1, 100)
        && optional_integer(p, "offset", 0, NQ_MAX_SAFE_INTEGER);
}
/**
 * @brief Kiểm tra định dạng token, không xác thực phiên.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi đủ 64 ký tự hex thường.
 */
static bool hex_token(const json_t *value)
{
    /*
     * Bước 1: Yêu cầu token là chuỗi JSON có đúng 64 byte.
     * Bước 2: Kiểm tra toàn bộ 64 ký tự thuộc chữ số hex thường 0..9, a..f.
     */
    if (!text(value, 64, 64)) return false;
    const char *s = json_string_value(value);
    return strspn(s, "0123456789abcdef") == 64;
}

/**
 * @brief Kiểm tra biến thể cấu hình request và tổng quota trong miền số an toàn.
 * @param[in] p Cấu hình JSON được mượn; không đọc kho hoặc chuẩn hóa thời lượng JLPT.
 * @return true khi cấu trúc hợp lệ; khả năng ghép và liên kết catalog do service kiểm tra.
 */
static bool config_shape(const json_t *p)
{
    /* Bước 1: Kiểm tra object, topic_id nullable và định dạng custom/jlpt. */
    if (!json_is_object(p) || !nullable_id(json_object_get(p, "topic_id"))) return false;
    const json_t *format = json_object_get(p, "exam_format");
    const json_t *selection = json_object_get(p, "selection_mode");
    const json_t *jlpt = json_object_get(p, "jlpt_level");
    bool custom = equals(format, "custom");
    if (!custom && !equals(format, "jlpt")) return false;
    /* Bước 2: Custom phải có thời lượng; JLPT request phải bỏ trường này để server tự tính. */
    if (custom ? !positive(json_object_get(p, "duration_seconds"))
               : json_object_get(p, "duration_seconds") != NULL) return false;
    /* Bước 3: Nếu chọn total, kiểm tra cấp, đủ 5 quota và cộng tổng có chống vượt số nguyên an toàn. */
    if (equals(selection, "total")) {
        if (!(level(jlpt) || (custom && json_is_null(jlpt)))
            || json_object_get(p, "type_quotas") != NULL) return false;
        const json_t *quotas = json_object_get(p, "difficulty_quotas");
        if (!json_is_object(quotas)) return false;
        int64_t sum = 0;
        for (char digit = '1'; digit <= '5'; ++digit) {
            char key[] = {digit, 0};
            const json_t *v = json_object_get(quotas, key);
            if (!nonnegative(v) || json_integer_value(v) > NQ_MAX_SAFE_INTEGER - sum) return false;
            sum += json_integer_value(v);
        }
        return sum > 0;
    }
    /* Bước 4: Nếu chọn by_type, yêu cầu custom/cấp JLPT và kiểm tra từng quota rồi cộng tổng đơn vị. */
    if (!custom || !equals(selection, "by_type") || !level(jlpt)
        || json_object_get(p, "difficulty_quotas") != NULL) return false;
    const json_t *quotas = json_object_get(p, "type_quotas");
    if (!json_is_array(quotas) || json_array_size(quotas) == 0) return false;
    size_t i; json_t *q; int64_t sum = 0;
    json_array_foreach(quotas, i, q) {
        const json_t *quantity = json_object_get(q, "quantity");
        const json_t *difficulty = json_object_get(q, "difficulty");
        if (!question_type(json_object_get(q, "question_type")) || !positive(quantity)
            || !(json_is_null(difficulty) || integer(difficulty, 1, 5))
            || json_integer_value(quantity) > NQ_MAX_SAFE_INTEGER - sum) return false;
        sum += json_integer_value(quantity);
    }
    return true;
}

/** Kiểm tra một node nội dung đã biết. @param p Node JSON được mượn. @return true khi đủ trường và đúng kiểu. */
static bool content_node(const json_t *p);
/**
 * @brief Kiểm tra mảng node nội dung.
 * @param[in] array Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi mọi node hợp lệ.
 */
static bool nodes(const json_t *array)
{
    /*
     * Bước 1: Yêu cầu đầu vào là mảng JSON.
     * Bước 2: Duyệt và kiểm tra từng phần tử bằng content_node; dừng ngay khi có node không hợp lệ.
     */
    if (!json_is_array(array)) return false;
    size_t i; json_t *item;
    json_array_foreach(array, i, item) if (!content_node(item)) return false;
    return true;
}
/**
 * @brief Kiểm tra tài liệu có mảng blocks.
 * @param[in] p Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi cấu trúc hợp lệ.
 */
static bool document(const json_t *p) {
    /*
     * Bước 1: Yêu cầu tài liệu là JSON object.
     * Bước 2: Lấy blocks và kiểm tra toàn bộ mảng node bằng nodes.
     */
    return json_is_object(p) && nodes(json_object_get(p, "blocks"));
}
/**
 * @brief Kiểm tra nội dung <code>node</code>.
 * @param[in] p Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool content_node(const json_t *p)
{
    /*
     * Bước 1: Yêu cầu object và đọc type; các node chứa children được kiểm tra đệ quy qua nodes.
     * Bước 2: Kiểm tra label tùy chọn và các trường bắt buộc của text, marked_text, blank, star hoặc
     * ruby.
     * Bước 3: Với image/audio, kiểm tra asset_version_id và alt; loại còn lại chỉ chấp nhận
     * line_break.
     */
    if (!json_is_object(p)) return false;
    const json_t *type = json_object_get(p, "type");
    if (equals(type, "paragraph") || equals(type, "table") || equals(type, "table_row") || equals(type, "table_cell"))
        return nodes(json_object_get(p, "children"));
    const json_t *label = json_object_get(p, "label");
    if ((equals(type, "marked_text") || equals(type, "blank") || equals(type, "star"))
        && label != NULL && !json_is_string(label)) return false;
    if (equals(type, "text")) return json_is_string(json_object_get(p, "text"));
    if (equals(type, "marked_text")) {
        const json_t *underline = json_object_get(p, "underline");
        return text(json_object_get(p, "id"), 1, NQ_MAX_FRAME_BYTES)
            && json_is_string(json_object_get(p, "text"))
            && (underline == NULL || json_is_boolean(underline));
    }
    if (equals(type, "blank") || equals(type, "star")) return text(json_object_get(p, "id"), 1, NQ_MAX_FRAME_BYTES);
    if (equals(type, "ruby")) return json_is_string(json_object_get(p, "base")) && json_is_string(json_object_get(p, "reading"));
    if (equals(type, "image") || equals(type, "audio")) {
        const json_t *alt = json_object_get(p, "alt");
        return text(json_object_get(p, "asset_version_id"), 1, NQ_MAX_FRAME_BYTES)
            && (!equals(type, "image") || alt == NULL || json_is_string(alt));
    }
    return equals(type, "line_break");
}
/**
 * @brief Kiểm tra DTO tư liệu ngân hàng.
 * @param[in] p Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return true khi các trường đúng kiểu.
 */
static bool stimulus(const json_t *p)
{
    /*
     * Bước 1: Kiểm tra position là số nguyên dương và label là chuỗi hoặc JSON null.
     * Bước 2: Kiểm tra content là tài liệu có blocks hợp lệ rồi trả kết quả kết hợp.
     */
    return positive(json_object_get(p, "position")) && nullable_text(json_object_get(p, "label"))
        && document(json_object_get(p, "content"));
}
/**
 * @brief Kiểm tra DTO câu hỏi admin và các lựa chọn trên dây.
 * @param[in] p Câu hỏi JSON được mượn; không kiểm tra ID trong DB hoặc đáp án có tồn tại
 *   trong lựa chọn.
 * @return true khi cấu trúc, kiểu và cặp cấp/dạng nullable hợp lệ.
 */
static bool bank_question(const json_t *p)
{
    /* Bước 1: Kiểm tra trường câu hỏi và cặp cấp/dạng: cùng null hoặc cùng có giá trị hợp lệ. */
    const json_t *jlpt = json_object_get(p, "jlpt_level"), *type = json_object_get(p, "question_type");
    if (!positive(json_object_get(p, "position")) || !positive(json_object_get(p, "topic_id"))
        || !integer(json_object_get(p, "difficulty"), 1, 5) || !document(json_object_get(p, "prompt"))
        || !nullable_text(json_object_get(p, "target_ref_id")) || !positive(json_object_get(p, "correct_option_position"))
        || !json_is_boolean(json_object_get(p, "is_active"))
        || !((json_is_null(jlpt) && json_is_null(type)) || (level(jlpt) && question_type(type)))) return false;
    /* Bước 2: Options phải là mảng; nhóm nháp có thể chưa đủ lựa chọn để đưa vào đề. */
    const json_t *options = json_object_get(p, "options");
    if (!json_is_array(options)) return false;
    size_t i; json_t *option;
    /* Bước 3: Kiểm tra từng lựa chọn: content có tài liệu; number_only bắt buộc content=null. */
    json_array_foreach(options, i, option) {
        const json_t *presentation = json_object_get(option, "presentation"), *content = json_object_get(option, "content");
        if (!positive(json_object_get(option, "position"))
            || !(equals(presentation, "content") ? document(content)
                 : equals(presentation, "number_only") && json_is_null(content))) return false;
    }
    return true;
}
/**
 * @brief Kiểm tra DTO nhóm admin, gồm tài liệu, tư liệu và câu hỏi.
 * @param[in] p Nhóm JSON được mượn; không quyết định nhóm có đủ điều kiện ghép đề.
 * @return true khi các trường và dữ liệu lồng nhau đúng kiểu.
 */
static bool bank_group(const json_t *p)
{
    /* Bước 1: Kiểm tra metadata nhóm, tài liệu hướng dẫn, transcript và độ khó nullable. */
    const json_t *difficulty = json_object_get(p, "difficulty");
    if (!document(json_object_get(p, "instructions")) || !nullable_text(json_object_get(p, "transcript"))
        || !(json_is_null(difficulty) || integer(difficulty, 1, 5))
        || !json_is_boolean(json_object_get(p, "is_active"))) return false;
    /* Bước 2: Tư liệu và câu hỏi phải là mảng, kể cả khi chưa có phần tử. */
    const json_t *stimuli = json_object_get(p, "stimuli"), *questions = json_object_get(p, "questions");
    if (!json_is_array(stimuli) || !json_is_array(questions)) return false;
    size_t i; json_t *item;
    /* Bước 3: Kiểm tra cấu trúc từng tư liệu/câu hỏi; liên kết DB và độ sẵn sàng do service kiểm tra sau. */
    json_array_foreach(stimuli, i, item) if (!stimulus(item)) return false;
    json_array_foreach(questions, i, item) if (!bank_question(item)) return false;
    return true;
}
/**
 * @brief Kiểm tra base64 chuẩn, gồm padding/pad bit và kích thước chunk upload.
 * @param[in] value Chuỗi JSON được mượn.
 * @return true khi biểu diễn chuẩn cho 1 đến 49152 byte, false khi sai định dạng/kích thước.
 */
static bool base64_chunk(const json_t *value)
{
    /* Bước 1: Giới hạn độ dài chuỗi và yêu cầu bội số 4 theo base64 có padding. */
    if (!text(value, 4, 65536)) return false;
    const char *s = json_string_value(value), *alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t n = json_string_length(value);
    if (n % 4 != 0) return false;
    /* Bước 2: Chỉ cho phép 0..2 dấu '=' ở cuối; phần còn lại phải thuộc bảng chữ cái base64. */
    size_t padding = s[n - 1] == '=' ? (s[n - 2] == '=' ? 2 : 1) : 0;
    if (strspn(s, alphabet) != n - padding) return false;
    /* Bước 3: Kiểm tra pad bit bằng 0: hai '=' cần 4 bit thấp bằng 0, một '=' cần 2 bit thấp bằng 0. */
    const char *last = strchr(alphabet, s[n - padding - 1]);
    return last != NULL && (padding == 0 || ((last - alphabet) & (padding == 2 ? 15 : 3)) == 0);
}

/**
 * @brief Kiểm tra kiểu/trường payload JSON đã decode, không serialize/parse lại hoặc cấp
 *   phát.
 * @param[in] action Lệnh cần kiểm tra; không quyết định quyền hoặc dữ liệu DB.
 * @param[in] p Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return APP_OK, INVALID_PAYLOAD hoặc UNKNOWN_ACTION. Không thay đổi payload.
 */
AppErrorCode protocol_validate_request_payload(ProtocolAction action, const json_t *p)
{
    /* Bước 1: Payload luôn phải là object; helper FIELD đọc trường nhưng không thay đổi dữ liệu. */
    bool valid = false;
#define FIELD(name) json_object_get(p, name)
    if (!json_is_object(p)) return APP_INVALID_PAYLOAD;
    /* Bước 2: Chọn bộ kiểm tra theo action. Chỉ kiểm tra wire DTO, không xác thực phiên hoặc truy vấn DB. */
    switch (action) {
    /* Nhóm hệ thống/tài khoản: giới hạn chuỗi, định dạng username/token và trường bắt buộc. */
    case ACTION_HELLO: valid = text(FIELD("client_name"), 1, 64) && text(FIELD("client_version"), 1, 64); break;
    case ACTION_REGISTER: case ACTION_LOGIN: {
        const json_t *username = FIELD("username");
        valid = text(username, 3, 32) && protocol_identifier_valid(json_string_value(username), json_string_length(username), false)
            && text(FIELD("password"), 8, 128)
            && (action != ACTION_REGISTER || (text(FIELD("display_name"), 1, NQ_MAX_FRAME_BYTES)
                && password_registration_valid((StringView){json_string_value(FIELD("password")), json_string_length(FIELD("password"))})));
        break;
    }
    case ACTION_RESUME_SESSION: valid = hex_token(FIELD("resume_token")); break;
    case ACTION_PING: case ACTION_LOGOUT: case ACTION_GET_PROFILE: case ACTION_BANK_GET_TYPE_CATALOG: valid = true; break;
    case ACTION_UPDATE_PROFILE: valid = text(FIELD("display_name"), 1, NQ_MAX_FRAME_BYTES); break;
    /* Nhóm danh mục/phòng/lịch sử: kiểm tra bộ lọc, phân trang và cấu hình đề. */
    case ACTION_LIST_TOPICS: case ACTION_BANK_LIST_TOPICS: case ACTION_BANK_LIST_ASSETS: valid = paging(p); break;
    case ACTION_LIST_QUESTION_TYPES: valid = paging(p) && level(FIELD("jlpt_level")) && nullable_id(FIELD("topic_id")); break;
    case ACTION_LIST_ROOMS: case ACTION_LIST_MY_EXAMS: valid = paging(p) && (FIELD("status") == NULL || status(FIELD("status"))); break;
    case ACTION_GET_HISTORY: valid = paging(p) && (FIELD("mode") == NULL || equals(FIELD("mode"), "room") || equals(FIELD("mode"), "practice")); break;
    case ACTION_CREATE_ROOM: case ACTION_START_PRACTICE: valid = config_shape(FIELD("config")); break;
    case ACTION_JOIN_ROOM: valid = text(FIELD("room_code"), 1, NQ_MAX_FRAME_BYTES); break;
    case ACTION_GET_ROOM: case ACTION_LEAVE_ROOM: case ACTION_START_ROOM: case ACTION_CLOSE_ROOM:
    case ACTION_GET_EXAM: case ACTION_SUBMIT_EXAM: valid = positive(FIELD("exam_id")); break;
    case ACTION_LIST_ROOM_MEMBERS: case ACTION_GET_ROOM_RESULTS: valid = positive(FIELD("exam_id")) && paging(p); break;
    /* Nhóm làm bài/media: kiểm tra ID, revision, cursor, vị trí và độ dài chunk. */
    case ACTION_GET_EXAM_ANSWERS: valid = positive(FIELD("exam_id")) && nonnegative(FIELD("answers_revision"))
        && optional_integer(p, "after_position", 0, NQ_MAX_SAFE_INTEGER) && optional_integer(p, "limit", 1, 100); break;
    case ACTION_GET_EXAM_SECTION: valid = positive(FIELD("exam_id")) && positive(FIELD("section_position"))
        && optional_integer(p, "after_group_position", 0, NQ_MAX_SAFE_INTEGER) && optional_integer(p, "limit", 1, 10)
        && (FIELD("review") == NULL || json_is_boolean(FIELD("review"))); break;
    case ACTION_GET_ASSET: case ACTION_BANK_GET_ASSET_CHUNK: valid = (action != ACTION_GET_ASSET ||
        (positive(FIELD("exam_id")) && (FIELD("review") == NULL || json_is_boolean(FIELD("review")))))
        && text(FIELD("asset_id"), 1, NQ_MAX_FRAME_BYTES) && nonnegative(FIELD("offset")) && optional_integer(p, "length", 1, 49152); break;
    case ACTION_UPDATE_ANSWER: case ACTION_CLEAR_ANSWER: valid = positive(FIELD("exam_id")) && positive(FIELD("position"))
        && (action != ACTION_UPDATE_ANSWER || positive(FIELD("selected_option_position"))); break;
    /* Nhóm admin ngân hàng: kiểm tra DTO nhóm/câu hỏi, bộ lọc và các bước upload. */
    case ACTION_BANK_LIST_GROUPS: valid = paging(p)
        && (FIELD("entry_kind") == NULL || equals(FIELD("entry_kind"), "single") || equals(FIELD("entry_kind"), "group"))
        && (FIELD("is_active") == NULL || json_is_boolean(FIELD("is_active")))
        && (FIELD("topic_id") == NULL || positive(FIELD("topic_id")))
        && (FIELD("jlpt_level") == NULL || json_is_null(FIELD("jlpt_level")) || level(FIELD("jlpt_level")))
        && (FIELD("question_type") == NULL || json_is_null(FIELD("question_type")) || question_type(FIELD("question_type")))
        && optional_integer(p, "question_difficulty", 1, 5)
        && (FIELD("group_difficulty") == NULL || json_is_null(FIELD("group_difficulty")) || integer(FIELD("group_difficulty"), 1, 5)); break;
    case ACTION_BANK_GET_GROUP: valid = positive(FIELD("group_id")); break;
    case ACTION_BANK_CREATE_GROUP: case ACTION_BANK_UPDATE_GROUP: valid = bank_group(FIELD("group"))
        && (action != ACTION_BANK_UPDATE_GROUP || positive(FIELD("group_id"))); break;
    case ACTION_BANK_SET_GROUP_ACTIVE: valid = positive(FIELD("group_id")) && json_is_boolean(FIELD("is_active")); break;
    case ACTION_BANK_UPLOAD_BEGIN: valid = (equals(FIELD("kind"), "image") || equals(FIELD("kind"), "audio"))
        && text(FIELD("media_type"), 1, NQ_MAX_FRAME_BYTES) && positive(FIELD("byte_size")); break;
    case ACTION_BANK_UPLOAD_CHUNK: valid = text(FIELD("upload_id"), 1, NQ_MAX_FRAME_BYTES)
        && nonnegative(FIELD("offset")) && base64_chunk(FIELD("data_base64")); break;
    case ACTION_BANK_UPLOAD_FINISH: case ACTION_BANK_UPLOAD_ABORT: valid = text(FIELD("upload_id"), 1, NQ_MAX_FRAME_BYTES); break;
    default: return APP_UNKNOWN_ACTION;
    }
#undef FIELD
    /* Bước 3: Quy đổi kết quả sang mã lỗi chung; action chưa biết đã trả UNKNOWN_ACTION ở nhánh default. */
    return valid ? APP_OK : APP_INVALID_PAYLOAD;
}
