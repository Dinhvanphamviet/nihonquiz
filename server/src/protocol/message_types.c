#include "protocol.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief Đổi action nội bộ sang tên lệnh trên dây.
 * @param[in] action Giá trị action cần tra cứu.
 * @return Chuỗi tĩnh không được giải phóng; NULL khi action không được nhận diện.
 */
const char *protocol_action_string(ProtocolAction action)
{
    /*
     * Bước 1: Dùng bảng NQ_ACTIONS sinh các nhánh switch từ enum action sang tên giao thức.
     * Bước 2: Trả tên tĩnh của action đã biết hoặc NULL khi enum không được hỗ trợ.
     */
    switch (action) {
#define NQ_ACTION_CASE(name) case ACTION_##name: return #name;
    NQ_ACTIONS(NQ_ACTION_CASE)
#undef NQ_ACTION_CASE
    default: return NULL;
    }
}
/**
 * @brief Nhận diện tên action theo đúng số byte, phân biệt hoa/thường.
 * @param[in] action Chuỗi được mượn, không cần NUL kết thúc.
 * @return Action tương ứng hoặc ACTION_UNKNOWN khi không nhận diện được.
 */
ProtocolAction protocol_action_parse(StringView action)
{
    /*
     * Bước 1: Từ chối con trỏ chuỗi NULL; duyệt các tên trong bảng NQ_ACTIONS.
     * Bước 2: Chỉ trả enum khi cả độ dài và nội dung khớp; hết bảng thì trả ACTION_UNKNOWN.
     */
    if (action.data == NULL) return ACTION_UNKNOWN;
#define NQ_ACTION_PARSE(name) \
    if (action.length == sizeof(#name) - 1 && memcmp(action.data, #name, action.length) == 0) return ACTION_##name;
    NQ_ACTIONS(NQ_ACTION_PARSE)
#undef NQ_ACTION_PARSE
    return ACTION_UNKNOWN;
}
/**
 * @brief Giải phóng payload và đặt request về 0.
 * @param[out] value Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung
 *   cấp.
 */
void protocol_request_free(ProtocolRequest *value)
{
    /*
     * Bước 1: Bỏ qua request NULL, giảm tham chiếu payload JSON đang sở hữu.
     * Bước 2: Đặt toàn bộ ProtocolRequest về 0 để không còn giữ dữ liệu cũ.
     */
    if (value == NULL) return;
    json_decref(value->payload);
    *value = (ProtocolRequest){0};
}
/**
 * @brief Giải phóng payload và đặt response về 0.
 * @param[out] value Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp.
 */
void protocol_response_free(ProtocolResponse *value)
{
    /*
     * Bước 1: Bỏ qua response NULL, giảm tham chiếu payload JSON đang sở hữu.
     * Bước 2: Đặt toàn bộ ProtocolResponse về 0 sau khi giải phóng.
     */
    if (value == NULL) return;
    json_decref(value->payload);
    *value = (ProtocolResponse){0};
}
/**
 * @brief Giải phóng dữ liệu sở hữu theo loại event và đặt payload về 0.
 * @param[out] value Dữ liệu nghiệp vụ của sự kiện do bên gọi cung cấp.
 */
static void event_payload_free(EventPayload *value)
{
    /*
     * Bước 1: Nếu là ATTEMPT_SUBMITTED, giải phóng phần ResultSummary bên trong payload.
     * Bước 2: Đặt EventPayload về 0 sau khi dọn dữ liệu theo loại sự kiện.
     */
    if (value->type == EVENT_ATTEMPT_SUBMITTED) result_free(&value->data.attempt_submitted);
    *value = (EventPayload){0};
}
/**
 * @brief Giải phóng dữ liệu sở hữu trong payload và đặt toàn bộ event về 0.
 * @param[out] value Event thuộc bên gọi hoặc NULL; gọi lại an toàn.
 */
void protocol_event_free(ProtocolEvent *value)
{
    /*
     * Bước 1: Bỏ qua event NULL và dọn payload bằng event_payload_free.
     * Bước 2: Đặt toàn bộ ProtocolEvent về 0 để kết thúc quyền sở hữu.
     */
    if (value == NULL) return;
    event_payload_free(&value->payload);
    *value = (ProtocolEvent){0};
}
/**
 * @brief Giải phóng payload từng sự kiện, mảng items và đặt batch về 0; không phát sự kiện.
 * @param[out] value Batch thuộc bên gọi hoặc NULL; gọi lại an toàn.
 */
void event_batch_free(EventBatch *value)
{
    /*
     * Bước 1: Bỏ qua batch NULL; nếu có items thì giải phóng payload của từng sự kiện.
     * Bước 2: Free mảng items và đặt EventBatch về 0, xóa cả con trỏ lẫn count.
     */
    if (value == NULL) return;
    if (value->items != NULL) {
        for (size_t i = 0; i < value->count; ++i) event_payload_free(&value->items[i].payload);
    }
    free(value->items);
    *value = (EventBatch){0};
}
