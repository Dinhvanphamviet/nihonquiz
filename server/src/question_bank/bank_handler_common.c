/* Helper JSON/envelope dùng chung cho handler câu hỏi và media. */
#include "bank_internal.h"
#include <string.h>
/**
 * @brief Kiểm tra thông tin bao ngoài của request và khả năng tạo phản hồi trước khi handler xử lý nghiệp vụ.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
AppErrorCode bank_handler_prepare(const ProtocolRequest *request, ProtocolAction action, int64_t now,
                           ProtocolResponse *out, EventBatch *events, AppError *error)
{
    /* Chặn action sai hoặc đầu ra đã chứa dữ liệu trước khi cấp tài nguyên cho phản hồi. */
    /* Bước 1: Kiểm tra request/out/events, action, version, action_name và payload object. */
    if (!request || !out || !events || request->action != action || request->version != NQ_PROTOCOL_VERSION
        || strcmp(request->action_name, protocol_action_string(action)) || !json_is_object(request->payload))
        return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 2: Dựng thử response với payload rỗng để kiểm tra envelope/thời gian; dọn probe và JSON tạm trước khi trả. */
    json_t *empty = json_object();
    if (!empty) return bank_error(error, APP_INTERNAL_ERROR);
    ProtocolResponse probe = {0};
    AppErrorCode code = protocol_build_success(request, empty, now, &probe, error);
    json_decref(empty);
    protocol_response_free(&probe);
    return code;
}


/**
 * @brief Đóng gói JSON kết quả thành phản hồi thành công và mã hóa thử để kiểm tra giới hạn kích thước trước
 *   khi giao cho router.
 * @param[in] request Request đã giải mã ở tầng giao thức, được mượn trong lời gọi này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận phản hồi chứa ID/action của request và nội dung hoặc mã
 *   lỗi khi thao tác có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_handler_respond(const ProtocolRequest *request, int64_t now, json_t *payload,
                           ProtocolResponse *out, AppError *error)
{
    /* Không đóng gói thành công nếu bước dựng JSON hết bộ nhớ. */
    if (!payload) return bank_error(error, APP_INTERNAL_ERROR);
    ProtocolResponse response = {0};
    AppErrorCode code = protocol_build_success(request, payload, now, &response, error);
    json_decref(payload);
    OwnedBytes encoded = {0};
    if (code == APP_OK) code = protocol_response_encode(&response, &encoded, error);
    owned_bytes_free(&encoded);
    /* Chỉ chuyển phản hồi cho router sau khi mã hóa thử thành công. Nếu lỗi, dọn dữ liệu tạm. */
    if (code == APP_OK) *out = response;
    else protocol_response_free(&response);
    return code;
}


/* Mượn items để bên gọi vẫn dọn được mảng nếu đóng gói trang thất bại. */
/**
 * @brief Dựng JSON cho một trang dữ liệu gồm danh sách items, giới hạn limit, vị trí offset và cờ còn trang
 *   tiếp theo has_more.
 */
json_t *bank_handler_page_json(json_t *items, Pagination page, bool has_more)
{
    return json_pack("{s:O,s:I,s:I,s:b}", "items", items,
        "limit", (json_int_t)page.limit, "offset", (json_int_t)page.offset, "has_more", (int)has_more);
}


/**
 * @brief Đọc và kiểm tra limit/offset trong request để tạo tham số phân trang; chỉ áp dụng mặc định cho
 *   trường không được gửi.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @param[out] out Ô của bên gọi nhận giới hạn số dòng và vị trí bắt đầu trang khi thao tác có
 *   kết quả.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode bank_handler_read_page(const json_t *payload, Pagination *out)
{
    /* Bước 1: Đọc limit/offset và từ chối trường có mặt nhưng không phải số nguyên. */
    const json_t *limit = json_object_get(payload, "limit"), *offset = json_object_get(payload, "offset");
    /* Không ép kiểu chuỗi hoặc null thành số 0 vì sẽ làm sai trang mà client yêu cầu. */
    if ((limit && !json_is_integer(limit)) || (offset && !json_is_integer(offset))) return APP_INVALID_PAYLOAD;
    /* Bước 2: Gắn cờ hiện diện vào PaginationInput, gọi validate_pagination để áp dụng mặc định và kiểm tra miền. */
    const PaginationInput input = {.has_limit = limit != NULL, .has_offset = offset != NULL,
        .limit = json_integer_value(limit), .offset = json_integer_value(offset)};
    return validate_pagination(&input, out);
}


/* Cùng một DTO media cho chi tiết câu hỏi, danh sách và kết quả upload. */
/**
 * @brief Chuyển metadata của một tệp media thành JSON công khai, gồm ID, loại, MIME, mã băm và kích thước,
 *   không xuất khóa lưu trữ.
 */
json_t *bank_handler_asset_json(const AssetMetadata *asset)
{
    return json_pack("{s:s%,s:s,s:s%,s:s,s:I}", "id", asset->id.data, asset->id.length,
        "kind", asset->kind == ASSET_IMAGE ? "image" : "audio", "media_type", asset->media_type.data,
        asset->media_type.length, "sha256", asset->sha256, "byte_size", (json_int_t)asset->byte_size);
}


/**
 * @brief Chuyển danh sách metadata media thành mảng JSON; trả NULL và dọn mảng đang dựng nếu có phần tử không
 *   chuyển đổi được.
 */
json_t *bank_handler_assets_json(const AssetMetadata *assets, size_t count)
{
    json_t *items = json_array();
    if (!items) return NULL;
    for (size_t i = 0; i < count; ++i) {
        json_t *item = bank_handler_asset_json(&assets[i]);
        /* Một mục lỗi làm cả danh sách không hợp lệ. */
        if (!item || json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    return items;
}

/**
 * @brief Lấy con trỏ và độ dài của chuỗi JSON dưới dạng StringView mượn để truyền xuống service mà không sao
 *   chép chuỗi.
 * @param[in] value Nút dữ liệu JSON gồm object, mảng hoặc một giá trị do bên gọi cung cấp.
 * @return Giá trị kiểu <code>StringView</code> tương ứng với kết quả xử lý.
 */
StringView bank_handler_wire_text(const json_t *value)
{
    /* Bước 1: Lấy con trỏ chuỗi JSON và độ dài byte tương ứng. Trả StringView mượn từ JSON; vòng đời dữ liệu do JSON gốc quản lý. */
    return (StringView){json_string_value(value),json_string_length(value)};
}
