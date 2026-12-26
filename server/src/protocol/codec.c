#include "protocol.h"
#include <stdlib.h>
#include <string.h>

struct FrameDecoder {
    unsigned char header[4];
    size_t header_used, expected, received;
    unsigned char *payload;
    bool failed, feeding;
};

/**
 * @brief Tạo bộ tách frame trống cho một kết nối.
 * @param[out] out Ô của bên gọi nhận trạng thái header và payload dở được giữ theo từng kết
 *   nối khi thao tác có kết quả.
 * @return APP_OK khi tạo được, APP_INVALID_PAYLOAD nếu thiếu out, APP_INTERNAL_ERROR khi cấp
 *   phát thất bại.
 */
AppErrorCode frame_decoder_create(FrameDecoder **out)
{
    /*
     * Bước 1: Kiểm tra ô đầu ra và cấp phát decoder được điền bằng 0.
     * Bước 2: Trả APP_OK nếu có decoder, nếu không trả lỗi cấp phát.
     */
    if (out == NULL) return APP_INVALID_PAYLOAD;
    *out = calloc(1, sizeof **out);
    return *out != NULL ? APP_OK : APP_INTERNAL_ERROR;
}

/**
 * @brief Xem decoder đã nhận một phần frame nhưng chưa giao payload đủ chưa.
 * @param[in] decoder Decoder cần kiểm tra, có thể là NULL.
 * @return true nếu còn frame dở; false nếu decoder là NULL hoặc chưa tích lũy byte nào.
 */
bool frame_decoder_has_pending(const FrameDecoder *decoder)
{
    /*
     * Bước 1: Kiểm tra decoder tồn tại trước khi đọc trạng thái header.
     * Bước 2: Trả true khi header_used khác 0, biểu thị decoder đang giữ frame chưa hoàn tất.
     */
    return decoder != NULL && decoder->header_used != 0;
}

/**
 * @brief Giải phóng payload đang giữ và decoder rồi đặt con trỏ phía gọi về NULL.
 * @param[in,out] decoder Trạng thái header và payload dở được giữ theo từng kết nối do bên
 *   gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 */
void frame_decoder_destroy(FrameDecoder **decoder)
{
    /*
     * Bước 1: Bỏ qua con trỏ NULL hoặc decoder đã bị hủy.
     * Bước 2: Free payload đang giữ, free decoder và đặt con trỏ caller về NULL.
     */
    if (decoder == NULL || *decoder == NULL) return;
    free((*decoder)->payload);
    free(*decoder);
    *decoder = NULL;
}

/**
 * @brief Tách các frame đủ, đồng thời giữ byte dở cho lần nhận sau.
 * @param[in,out] decoder Decoder đang hoạt động, chưa gặp lỗi frame/callback.
 * @param[in] bytes Byte đầu vào được mượn; có thể là NULL nếu length bằng 0.
 * @param[in] length Số byte đầu vào.
 * @param[in] consumer Callback đồng bộ nhận từng payload hoàn chỉnh.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK kể cả còn frame dở. APP_INVALID_PAYLOAD khi tham số hoặc độ dài sai,
 *   APP_INVALID_STATE khi decoder bị khóa, APP_PAYLOAD_TOO_LARGE khi vượt trần,
 *   APP_INTERNAL_ERROR khi thiếu bộ nhớ, hoặc mã lỗi từ consumer.
 * @details Nếu mảng đích còn thiếu 6 byte mà TLS chỉ giao 4 byte, decoder giữ 4 byte đó và
 *   chờ thêm 2 byte ở lượt sau. Callback mượn payload trong lời gọi; decoder giải phóng nó
 *   sau khi callback trả.
 */
AppErrorCode frame_decoder_feed(FrameDecoder *decoder, const unsigned char *bytes, size_t length,
                               FrameConsumer consumer, void *context, AppError *error)
{
    /* Bước 1: Kiểm tra tham số và chặn dùng lại decoder đã lỗi hoặc feed đệ quy từ callback. */
    AppErrorCode code = APP_OK;
    /* Độ dài khác 0 đòi hỏi vùng nhớ hợp lệ. Từ chối trước khi thay đổi tiến độ ghép frame. */
    if (decoder == NULL || consumer == NULL || (length != 0 && bytes == NULL)) {
        app_error_set(error, APP_INVALID_PAYLOAD);
        return APP_INVALID_PAYLOAD;
    }
    /* Không cho callback gọi lồng feed hoặc tiếp tục trên bộ giải mã đã mất ranh giới frame. */
    if (decoder->failed || decoder->feeding) {
        app_error_set(error, APP_INVALID_STATE);
        return APP_INVALID_STATE;
    }
    decoder->feeding = true;
    while (length != 0) {
        if (decoder->header_used < 4) {
            /* Bước 2: Ghép đủ 4 byte header; nếu thiếu thì giữ trạng thái cho lần feed sau. */
            size_t take = 4 - decoder->header_used;
            if (take > length) take = length;
            memcpy(decoder->header + decoder->header_used, bytes, take);
            decoder->header_used += take;
            bytes += take;
            length -= take;
            if (decoder->header_used < 4) break;
            /* Bước 3: Đọc độ dài big-endian và kiểm tra giới hạn trước khi cấp phát payload. */
            decoder->expected = ((uint32_t)decoder->header[0] << 24)
                | ((uint32_t)decoder->header[1] << 16)
                | ((uint32_t)decoder->header[2] << 8) | decoder->header[3];
            /* Kiểm tra tiền tố trước khi cấp phát. Độ dài 0 là sai định dạng, quá giới hạn là lỗi kích thước. */
            if (decoder->expected == 0 || decoder->expected > NQ_MAX_FRAME_BYTES) {
                code = decoder->expected == 0 ? APP_INVALID_PAYLOAD : APP_PAYLOAD_TOO_LARGE;
                break;
            }
            decoder->payload = malloc(decoder->expected);
            /* Hết bộ nhớ thì dừng ở frame này. Nhánh cuối hàm sẽ đánh dấu decoder đã lỗi. */
            if (decoder->payload == NULL) { code = APP_INTERNAL_ERROR; break; }
        }
        /* Bước 4: Chép số byte còn thiếu của payload; không lấy lẫn byte của frame kế tiếp. */
        size_t take = decoder->expected - decoder->received;
        if (take > length) take = length;
        if (take != 0) memcpy(decoder->payload + decoder->received, bytes, take);
        decoder->received += take;
        bytes += take;
        length -= take;
        if (decoder->received == decoder->expected) {
            /* Bước 5: Giao payload đủ cho callback, thu hồi buffer rồi nhận frame kế tiếp nếu còn byte. */
            code = consumer(decoder->payload, decoder->expected, context);
            free(decoder->payload);
            decoder->payload = NULL;
            decoder->header_used = decoder->received = decoder->expected = 0;
            /* Nếu nơi nhận từ chối frame, không chuyển tiếp các frame còn lại trong cùng lần đọc. */
            if (code != APP_OK) break;
        }
    }
    /* Bước 6: Giữ frame dở khi thành công; khi lỗi thì dọn buffer và khóa decoder đến lúc hủy. */
    decoder->feeding = false;
    /* Bỏ payload dở và khóa decoder vì không thể coi byte tiếp theo là đầu một frame mới. */
    if (code != APP_OK) {
        free(decoder->payload);
        decoder->payload = NULL;
        decoder->failed = true;
    }
    app_error_set(error, code);
    return code;
}

/**
 * @brief Ghép header độ dài bốn byte big-endian trước payload.
 * @param[in] payload Byte payload được mượn.
 * @param[in] length Số byte payload, trong khoảng 1 đến NQ_MAX_FRAME_BYTES.
 * @param[out] out Buffer frame thuộc bên gọi, giải phóng bằng owned_bytes_free.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK khi tạo frame. APP_INVALID_PAYLOAD khi đầu vào thiếu hoặc rỗng,
 *   APP_PAYLOAD_TOO_LARGE khi vượt giới hạn, APP_INTERNAL_ERROR khi thiếu bộ nhớ.
 */
AppErrorCode frame_encode(const unsigned char *payload, size_t length, OwnedBytes *out, AppError *error)
{
    /* Bước 1: Kiểm tra length là số byte payload hợp lệ, chưa tính header 4 byte. */
    AppErrorCode code = APP_OK;
    /* Phân biệt vùng dữ liệu thiếu hoặc rỗng với frame hợp lệ nhưng quá lớn để gửi. */
    if (out == NULL || payload == NULL || length == 0) code = APP_INVALID_PAYLOAD;
    else if (length > NQ_MAX_FRAME_BYTES) code = APP_PAYLOAD_TOO_LARGE;
    if (code == APP_OK) {
        /* Bước 2: Cấp một buffer chứa cả header và payload; caller sẽ sở hữu buffer này. */
        unsigned char *bytes = malloc(length + 4);
        if (bytes == NULL) code = APP_INTERNAL_ERROR;
        else {
            /* Bước 3: Ghi byte cao trước theo big-endian, rồi nối nguyên byte payload phía sau. */
            bytes[0] = (unsigned char)(length >> 24);
            bytes[1] = (unsigned char)(length >> 16);
            bytes[2] = (unsigned char)(length >> 8);
            bytes[3] = (unsigned char)length;
            memcpy(bytes + 4, payload, length);
            *out = (OwnedBytes){bytes, length + 4};
        }
    }
    app_error_set(error, code);
    return code;
}
