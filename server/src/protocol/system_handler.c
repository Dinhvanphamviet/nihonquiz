#include "router.h"

/**
 * @brief Xử lý HELLO: thương lượng giao thức sau khi mở TLS.
 * @param[in] services Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] context Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in] events Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_hello(ServiceContext *services, const RequestContext *context,
                          const ProtocolRequest *request, int64_t now,
                          ProtocolResponse *out, EventBatch *events, AppError *error)
{
    (void)services;
    (void)context;
    (void)events;
    /* Bước 1: Báo phiên bản giao thức và giới hạn của server. Client dùng chu kỳ heartbeat để
     * biết bao lâu nên gửi PING.
     */
    json_t *payload = json_pack("{s:i,s:i,s:i,s:i}",
                               "protocol_version", NQ_PROTOCOL_VERSION,
                               "max_frame_bytes", (int)NQ_MAX_FRAME_BYTES,
                               "heartbeat_interval_seconds", NQ_HEARTBEAT_SECONDS,
                               "idle_timeout_seconds", NQ_IDLE_TIMEOUT_SECONDS);
    if (payload == NULL) {
        app_error_set(error, APP_INTERNAL_ERROR);
        return APP_INTERNAL_ERROR;
    }
    /* Bước 2: Phản hồi mang lại ID và action của yêu cầu HELLO. Sau khi xếp phản hồi thành công
     * vào hàng gửi, respond mới đánh dấu socket đã HELLO.
     */
    const AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}

/**
 * @brief Xử lý PING: kiểm tra đường truyền còn phản hồi.
 * @param[in] services Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] context Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in] events Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_ping(ServiceContext *services, const RequestContext *context,
                         const ProtocolRequest *request, int64_t now,
                         ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /*
     * Bước 1: Tạo payload JSON rỗng; lỗi cấp phát thì đặt AppError và trả lỗi nội bộ.
     * Bước 2: Dựng response mang request ID/action và thời gian server, giảm tham chiếu payload tạm
     * rồi trả mã kết quả.
     */
    (void)services;
    (void)context;
    (void)events;
    /* PING chỉ cần phản hồi mang đúng mã yêu cầu. Payload rỗng vì client dùng kết quả để kiểm tra
     * kết nối còn hoạt động.
     */
    json_t *payload = json_object();
    if (payload == NULL) {
        app_error_set(error, APP_INTERNAL_ERROR);
        return APP_INTERNAL_ERROR;
    }
    const AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}
