/**
 * @file asset_handler.c
 * @author Nguyễn Minh Quân
 * @brief Kiểm quyền media theo snapshot và đọc chunk tệp cho người thi.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Kiểm quyền media theo snapshot và đọc chunk tệp cho người thi.
 */

#include "../exam/exam_internal.h"
#include "assets.h"
#include "router.h"

/**
 * @brief Xử lý GET_ASSET: lấy một đoạn ảnh hoặc âm thanh.
 * @par Luồng gọi
 * Electron Main → TLS → router_dispatch() → handle_get_asset() → service_exam_get_asset().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_get_asset(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Bước 1: Đọc ID tệp, offset và số byte yêu cầu. Nếu không có length, dùng giới hạn một chunk
     * của giao thức.
     */
    json_t *id = json_object_get(request->payload, "asset_id");
    json_t *length = json_object_get(request->payload, "length");
    AssetChunkInput in = {
        .exam_id = json_integer_value(json_object_get(request->payload, "exam_id")),
        .asset_id = {json_string_value(id), json_string_length(id)},
        .offset = json_integer_value(json_object_get(request->payload, "offset")),
        .length = length ? json_integer_value(length) : NQ_MAX_ASSET_CHUNK_BYTES,
        .review = json_is_true(json_object_get(request->payload, "review"))
    };
    AssetChunk chunk = {0};
    /* Bước 2: Lõi bài thi kiểm quyền trên snapshot của người dùng trước khi đọc. Nếu hợp lệ thì
     * trả một đoạn tệp.
     */
    AppErrorCode code = service_exam_get_asset(services, context, &in, now, &chunk, events, error);
    /* Bước 3: Trả Base64, vị trí đoạn, tổng kích thước và cờ eof để client biết có cần lấy tiếp
     * hay không.
     */
    if (code == APP_OK)
        code = exam_respond(request, json_pack("{s:I,s:s%,s:I,s:I,s:s%,s:b}",
            "exam_id",(json_int_t)chunk.exam_id,"asset_id",chunk.asset_id.data,chunk.asset_id.length,
            "offset",(json_int_t)chunk.offset,"byte_size",(json_int_t)chunk.byte_size,
            "data_base64",chunk.data_base64.data,chunk.data_base64.length,"eof",(int)chunk.eof), now, out, error);
    asset_chunk_free(&chunk);
    return code;
}
