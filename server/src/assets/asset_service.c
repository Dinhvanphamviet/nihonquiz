/**
 * @file asset_service.c
 * @author Nguyễn Minh Quân
 * @brief Kiểm quyền media theo snapshot và đọc chunk tệp cho người thi.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Kiểm quyền media theo snapshot và đọc chunk tệp cho người thi.
 */

#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#include "../exam/exam_internal.h"
#include "assets.h"
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/**
 * @brief Mở tệp media.
 * @par Luồng gọi
 * asset_read_chunk() → open_asset().
 *
 * @param[in] root Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] key Chuỗi có vùng nhớ riêng và độ dài nội dung do bên gọi cung cấp.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int open_asset(StringView root, const OwnedString *key)
{
    if (!root.data || !root.length || memchr(root.data, 0, root.length) ||
        !key->data || !key->length || memchr(key->data, 0, key->length) ||
        memchr(key->data, '\\', key->length)) return -1;
    OwnedString directory = {0}, relative = {0};
    int fd = -1;
    if (!exam_copy(&directory, root.data, root.length) ||
        !exam_copy(&relative, key->data, key->length)) goto done;
    /* Bước 1: Mở thư mục media từ cấu hình server. O_DIRECTORY yêu cầu đường dẫn gốc là một thư
     * mục.
     */
    fd = open(directory.data, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    /* Duyệt từ descriptor của thư mục gốc tin cậy, bỏ các đoạn là liên kết tượng trưng hoặc dấu chấm. */
    for (char *part = relative.data; fd >= 0;) {
        char *separator = strchr(part, '/');
        if (separator) *separator = '\0';
        int next = -1;
        /* Bước 2: Mở từng đoạn tương đối từ descriptor thư mục hiện tại. Từ chối đoạn rỗng, dấu
         * chấm và hai dấu chấm. O_NOFOLLOW giúp mỗi lần mở không đi theo liên kết tượng trưng.
         */
        if (*part && strcmp(part, ".") && strcmp(part, ".."))
            next = openat(fd, part, O_RDONLY | O_NOFOLLOW | O_CLOEXEC |
                          (separator ? O_DIRECTORY : O_NONBLOCK));
        /* Bước 3: Đóng descriptor của thư mục vừa dùng rồi chuyển sang descriptor mới. Nếu mở
         * thất bại, vòng lặp dừng với fd âm.
         */
        close(fd);
        fd = next;
        if (!separator) break;
        part = separator + 1;
    }
done:
    owned_string_free(&relative);
    owned_string_free(&directory);
    return fd;
}

/**
 * @brief Đọc một đoạn file ở offset yêu cầu và đóng gói đoạn đó dưới dạng base64.
 * @par Luồng gọi
 * service_exam_get_asset() → asset_read_chunk().
 *
 * @param[in] root Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[in] asset Giá trị tệp media do bên gọi truyền vào.
 * @param[in] offset Vị trí bắt đầu đọc hoặc ghi, tính từ đầu dữ liệu liên quan.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_ASSET_NOT_FOUND khi không tìm thấy tệp trong phạm vi truy cập; APP_INTERNAL_ERROR khi
 *   không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode asset_read_chunk(StringView root, const AssetAccess *asset, int64_t offset,
                              int64_t length, AssetChunkData *out, AppError *error)
{
    if (!asset || !out || !asset->metadata.id.data || offset < 0 || offset > asset->metadata.byte_size ||
        length < 1 || length > NQ_MAX_ASSET_CHUNK_BYTES) return exam_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: Mở tệp theo khóa trong snapshot. Chỉ đọc khi tệp thường có đúng kích thước metadata
     * đã chốt.
     */
    int fd = open_asset(root, &asset->storage_key);
    if (fd < 0) return exam_error(error, APP_ASSET_NOT_FOUND);
    struct stat info;
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size != asset->metadata.byte_size) {
        close(fd);
        return exam_error(error, APP_ASSET_NOT_FOUND);
    }
    /* Bước 2: Cắt độ dài theo số byte còn lại. Ví dụ tệp 100 byte, offset 96 và length 10 thì chỉ
     * đọc 4 byte.
     */
    int64_t remaining = asset->metadata.byte_size - offset;
    size_t wanted = (size_t)(remaining < length ? remaining : length);
    unsigned char buffer[NQ_MAX_ASSET_CHUNK_BYTES];
    size_t received = 0;
    while (received < wanted) {
        /* Bước 3: Đọc từ offset + received và ghi vào buffer + received. Nếu mới đọc được 2 trên
         * 4 byte, lượt sau đọc tiếp 2 byte còn lại. EINTR thử lại ở cùng vị trí.
         */
        ssize_t n = pread(fd, buffer + received, wanted - received, (off_t)(offset + (int64_t)received));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        received += (size_t)n;
    }
    close(fd);
    /* Nếu kết thúc vòng đọc mà còn thiếu byte, trả lỗi thay vì trả một chunk bị cụt. */
    if (received != wanted) return exam_error(error, APP_ASSET_NOT_FOUND);
    /* Bước 4: Đổi đúng số byte đã đọc sang Base64. Cấp thêm một ô cho '\0' ngoài độ dài nội dung,
     * và đặt eof nếu chunk chạm cuối tệp.
     */
    AssetChunkData result = {.offset=offset,.byte_size=asset->metadata.byte_size,.eof=(int64_t)wanted == remaining};
    result.data_base64.length = 4 * ((wanted + 2) / 3);
    result.data_base64.data = malloc(result.data_base64.length + 1);
    if (!result.data_base64.data ||
        !exam_copy(&result.asset_id, asset->metadata.id.data, asset->metadata.id.length)) {
        asset_chunk_data_free(&result);
        return exam_error(error, APP_INTERNAL_ERROR);
    }
    if (wanted) EVP_EncodeBlock((unsigned char *)result.data_base64.data, buffer, (int)wanted);
    result.data_base64.data[result.data_base64.length] = '\0';
    *out = result;
    return exam_error(error, APP_OK);
}

/**
 * @brief Kiểm quyền rồi đọc một đoạn ảnh hoặc audio trong bản đề.
 * @par Luồng gọi
 * handle_get_asset() → service_exam_get_asset() → service_exam_begin_owned() → service_exam_require_review_tx() → service_exam_require_active_section_tx() → repo_asset_find_for_section_tx() → service_exam_finish_request().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] in Giá trị <code>in</code> do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in,out] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần
 *   đã commit.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_get_asset(ServiceContext *services, const RequestContext *context, const AssetChunkInput *in,
                            int64_t now, AssetChunk *out, EventBatch *events, AppError *error)
{
    if (!in || !out || !exam_events_ready(events) || in->offset < 0 || in->length < 1 ||
        in->length > NQ_MAX_ASSET_CHUNK_BYTES || !services || !services->config)
        return exam_error(error, APP_INVALID_PAYLOAD);
    EventBatch pending = {0};
    int64_t user = 0;
    /* Bước 1: Kiểm phiên và quyền sở hữu lượt thi, lấy ID người làm từ server. */
    AppErrorCode code = service_exam_begin_owned(services, context, in->exam_id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    AssetAccess asset = {0};
    SectionWindow part = {0};
    /* Bước 2: Kiểm quyền xem lại hoặc phần đang thi. Sau đó tìm tệp trong bản đề của chính người
     * làm.
     */
    code = in->review ? service_exam_require_review_tx(services, user, in->exam_id)
        : service_exam_require_active_section_tx(services, user, in->exam_id, now, &part, NULL);
    if (code == APP_OK)
        code = repo_asset_find_for_section_tx(services, in->exam_id, user, part.section.position, in->asset_id, &asset);
    /* Bước 3: Kết thúc giao dịch trước khi đọc tệp. Nếu quyền và metadata hợp lệ, mới đọc chunk
     * từ thư mục media.
     */
    code = service_exam_finish_request(services, in->exam_id, now, code, &pending, events, error);
    AssetChunkData chunk = {0};
    if (code == APP_OK) {
        const OwnedString *root = &services->config->media_root;
        code = asset_read_chunk((StringView){root->data,root->length}, &asset, in->offset, in->length, &chunk, error);
    }
    asset_access_free(&asset);
    if (code == APP_OK)
        *out = (AssetChunk){.exam_id=in->exam_id,.asset_id=chunk.asset_id,.offset=chunk.offset,
            .byte_size=chunk.byte_size,.data_base64=chunk.data_base64,.eof=chunk.eof};
    return code;
}
