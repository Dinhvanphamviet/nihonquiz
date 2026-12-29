#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
/*
 * Tệp: bank_upload.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Registry upload media admin, tệp tạm, kiểm tra nội dung và đăng ký phiên bản mới.
 */
#include "bank_media_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define UPLOAD_ID_BYTES 32u
#define UPLOAD_ID_CHARS (UPLOAD_ID_BYTES * 2u)
#define UPLOAD_TMP_DIR ".bank-upload"
#define UPLOAD_ASSET_DIR "bank-assets"

typedef struct {
    char id[UPLOAD_ID_CHARS + 1], name[UPLOAD_ID_CHARS + 1], mime[32];
    int file, temporary, assets;
    dev_t device; ino_t inode;
    int64_t user_id, session_id, byte_size, next_offset, expires_at;
    AssetKind kind;
} BankUpload;

struct BankUploadRegistry {
    BankUploadLimits limits;
    BankUpload *items;
};

/**
 * @brief Sinh ID ngẫu nhiên dạng hex để đặt mã lượt upload hoặc tên phiên bản media mới mà không sử dụng tên
 *   tệp từ client.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 */
static void random_id(char out[UPLOAD_ID_CHARS + 1])
{
    /* Bước 1: Sinh UPLOAD_ID_BYTES byte ngẫu nhiên bằng randombytes_buf. */
    unsigned char bytes[UPLOAD_ID_BYTES]; randombytes_buf(bytes, sizeof bytes);
    /* Bước 2: Mã hóa sang hex bằng sodium_bin2hex vào buffer đủ chỗ cho UPLOAD_ID_CHARS và NUL. */
    sodium_bin2hex(out, UPLOAD_ID_CHARS + 1, bytes, sizeof bytes);
}

/**
 * @brief Thử xóa tệp theo tên trong thư mục đã mở, nhưng chỉ xóa khi thiết bị và inode vẫn khớp tệp do lượt
 *   upload sở hữu.
 * @param[in] directory Giá trị thư mục do bên gọi truyền vào.
 * @param[in] name Tên của đối tượng đang đọc hoặc ghi trong thao tác này.
 * @param[in] upload Giá trị lượt tải tệp lên do bên gọi truyền vào.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool unlink_owned(int directory, const char *name, const BankUpload *upload)
{
    /* Bước 1: Bỏ qua descriptor/tên trống; dùng fstatat không theo symlink để đọc danh tính tệp. */
    struct stat info;
    if (directory < 0 || !*name) return true;
    /* ENOENT nghĩa là tệp đã biến mất. Nếu không kiểm tra được vì lý do khác, báo lỗi để bên gọi quyết định giữ lượt tải. */
    if (fstatat(directory, name, &info, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT;
    /* Tên có thể đã được dùng lại cho tệp khác. Chỉ xóa khi cả thiết bị và inode khớp với tệp đã mở. */
    /* Bước 2: Bỏ qua tệp không thường hoặc không còn đúng device/inode của upload. */
    if (!S_ISREG(info.st_mode) || info.st_dev != upload->device || info.st_ino != upload->inode) return true;
    /* Bước 3: Xóa tệp đúng quyền sở hữu; chấp nhận ENOENT, trả false khi unlinkat báo lỗi khác. */
    return !unlinkat(directory, name, 0) || errno == ENOENT;
}

/**
 * @brief Dọn tài nguyên của một lượt upload: thử xóa tệp tạm, đóng các descriptor và đặt slot về trạng thái
 *   rỗng.
 * @param[out] upload Ô nhận lượt tải tệp lên do hàm tính từ dữ liệu đầu vào.
 */
static void release_upload(BankUpload *upload)
{
    /* Bước 1: Bỏ qua slot không có ID; thử xóa tệp tạm đúng quyền sở hữu qua unlink_owned. */
    if (!upload->id[0]) return;
    /* Khi hủy lượt tải, vẫn phải đóng các descriptor dù không gỡ được tên tệp tạm. */
    (void)unlink_owned(upload->temporary, upload->id, upload);
    /* Bước 2: Đóng từng descriptor file/thư mục còn mở rồi đặt toàn bộ BankUpload về 0. */
    if (upload->file >= 0) close(upload->file);
    if (upload->temporary >= 0) close(upload->temporary);
    if (upload->assets >= 0) close(upload->assets);
    *upload = (BankUpload){0};
}

/**
 * @brief Cấp phát registry quản lý các lượt upload theo giới hạn dung lượng, thời gian chờ và số slot; chưa
 *   tạo tệp media.
 * @param[in] limits Giá trị <code>limits</code> do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
AppErrorCode bank_upload_registry_create(const BankUploadLimits *limits, BankUploadRegistry **out, AppError *error)
{
    /* Kiểm tra giới hạn số lượt trước khi nhân với kích thước mỗi phần tử để tránh tràn số. */
    /* Bước 1: Kiểm tra giới hạn byte, timeout, số slot, tràn kích thước và out đang rỗng; khởi tạo libsodium. */
    if (!limits || !out || *out || limits->maximum_file_bytes < 1 || limits->maximum_file_bytes > NQ_MAX_SAFE_INTEGER
        || limits->idle_timeout_seconds < 1 || limits->idle_timeout_seconds > NQ_MAX_SAFE_INTEGER
        || !limits->maximum_uploads || limits->maximum_uploads > SIZE_MAX / sizeof(BankUpload))
        return bank_error(error, APP_INVALID_PAYLOAD);
    /* Không tạo registry nếu chưa khởi tạo được nguồn sinh ID ngẫu nhiên. */
    if (sodium_init() < 0) return bank_error(error, APP_INTERNAL_ERROR);
    /* Bước 2: Cấp phát registry và mảng slot bằng calloc; lỗi mảng thì free registry đã tạo. */
    BankUploadRegistry *registry = calloc(1, sizeof *registry);
    if (!registry) return bank_error(error, APP_INTERNAL_ERROR);
    registry->items = calloc(limits->maximum_uploads, sizeof *registry->items);
    /* Mảng lượt tải chưa cấp được nên phải trả lại cả vùng nhớ của registry. */
    if (!registry->items) { free(registry); return bank_error(error, APP_INTERNAL_ERROR); }
    /* Bước 3: Sao chép limits và chỉ bàn giao registry khi cả hai cấp phát thành công. */
    registry->limits = *limits; *out = registry;
    return bank_error(error, APP_OK);
}

/**
 * @brief Hủy registry upload, dọn tài nguyên của từng lượt đang quản lý và đặt con trỏ registry về NULL.
 * @param[out] value Ô nhận <code>value</code> do hàm tính từ dữ liệu đầu vào.
 */
void bank_upload_registry_destroy(BankUploadRegistry **value)
{
    /* Bước 1: Bỏ qua registry NULL; duyệt các slot và release_upload để dọn tệp tạm/descriptor. */
    if (!value || !*value) return;
    BankUploadRegistry *registry = *value;
    for (size_t i = 0; i < registry->limits.maximum_uploads; ++i) release_upload(&registry->items[i]);
    /* Bước 2: Free mảng slot, free registry và đặt con trỏ caller về NULL. */
    free(registry->items); free(registry); *value = NULL;
}

/**
 * @brief Duyệt registry để dọn các lượt upload đã hết hạn; chỉ giải phóng slot khi bước xóa tệp tạm không báo
 *   lỗi.
 * @param[in,out] registry Giá trị bảng đăng ký của bên gọi, được cập nhật trong lượt này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 */
void bank_upload_expire(BankUploadRegistry *registry, int64_t now)
{
    /* Bước 1: Kiểm tra registry và thời gian hợp lệ rồi duyệt các slot đang có ID. */
    if (!registry || now < 0 || now > NQ_MAX_SAFE_INTEGER) return;
    for (size_t i = 0; i < registry->limits.maximum_uploads; ++i)
        /* Nếu xóa tệp tạm thất bại, giữ thông tin lượt tải để lần quét sau thử lại. */
        /* Bước 2: Với slot đã hết hạn, xóa tệp tạm theo inode; chỉ release slot khi bước xóa được xác nhận thành công. */
        if (registry->items[i].id[0] && now >= registry->items[i].expires_at
            && unlink_owned(registry->items[i].temporary, registry->items[i].id, &registry->items[i]))
            release_upload(&registry->items[i]);
}

/**
 * @brief Đối chiếu loại asset và chuỗi MIME với danh sách định dạng hỗ trợ, đồng thời chuẩn hóa các tên MIME
 *   audio tương đương.
 * @param[in] kind Giá trị <code>kind</code> do bên gọi truyền vào.
 * @param[in] mime Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
static const char *supported_mime(AssetKind kind, StringView mime)
{
    /* Bước 1: Chọn danh sách MIME theo kind, từ chối kind lạ hoặc chuỗi NULL. */
    static const char *const images[] = {"image/png", "image/jpeg", "image/gif", "image/webp"};
    static const char *const audio[] = {"audio/wav", "audio/mpeg", "audio/ogg", "audio/flac"};
    const char *const *values = kind == ASSET_IMAGE ? images : audio;
    if ((kind != ASSET_IMAGE && kind != ASSET_AUDIO) || !mime.data) return NULL;
    /* Bước 2: Chuẩn hóa các alias audio/x-wav, audio/wave, audio/x-flac, audio/mp3. */
    if (kind == ASSET_AUDIO) {
        if ((mime.length == 11 && !memcmp(mime.data, "audio/x-wav", 11))
            || (mime.length == 10 && !memcmp(mime.data, "audio/wave", 10))) return "audio/wav";
        if (mime.length == 12 && !memcmp(mime.data, "audio/x-flac", 12)) return "audio/flac";
        if (mime.length == 9 && !memcmp(mime.data, "audio/mp3", 9)) return "audio/mpeg";
    }
    /* Bước 3: So khớp độ dài/nội dung với MIME hỗ trợ, trả tên chuẩn hoặc NULL. */
    for (size_t i = 0; i < 4; ++i)
        if (mime.length == strlen(values[i]) && !memcmp(mime.data, values[i], mime.length)) return values[i];
    return NULL;
}

/**
 * @brief Tạo nếu cần và mở một thư mục con cố định dưới media_root; không đi theo symlink tại thư mục con đó.
 * @param[in] root Giá trị <code>root</code> do bên gọi truyền vào.
 * @param[in] name Tên của đối tượng đang đọc hoặc ghi trong thao tác này.
 * @return Giá trị đã tìm hoặc tính được; -1 ở nhánh không tìm thấy hoặc phép tính thất bại.
 */
static int media_directory(int root, const char *name)
{
    /* EEXIST có thể do thư mục đã được tạo trước đó. Lệnh mở bên dưới sẽ kiểm tra lại loại tệp. */
    /* Bước 1: Tạo thư mục con quyền 0700 nếu chưa có; chỉ bỏ qua lỗi EEXIST. */
    if (mkdirat(root, name, 0700) && errno != EEXIST) return -1;
    /* Bước 2: Mở descriptor thư mục bằng openat với O_NOFOLLOW/O_CLOEXEC, trả -1 nếu mở lỗi. */
    return openat(root, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
}

/**
 * @brief Mở các thư mục lưu media và tạo tệp tạm mới cho lượt upload; lưu descriptor cùng thiết bị/inode để
 *   các bước sau thao tác đúng tệp.
 * @param[in] config Cấu hình cổng, đường dẫn DB, TLS, media và số client do bên gọi cung cấp.
 * @param[in,out] upload Giá trị lượt tải tệp lên của bên gọi, được cập nhật trong lượt này.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu
 *   lỗi phát sinh ở đó.
 */
static AppErrorCode open_upload(const ServerConfig *config, BankUpload *upload)
{
    /* Thiếu đường dẫn lưu trữ là lỗi cấu hình. Nếu có đường dẫn nhưng mở thất bại, báo lỗi I/O. */
    /* Bước 1: Kiểm tra media root, mở thư mục gốc và các thư mục tạm/assets, fsync gốc rồi đóng descriptor gốc. */
    if (!config || !bank_media_text((StringView){config->media_root.data, config->media_root.length})) return APP_INVALID_STATE;
    int root = open(config->media_root.data, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) return APP_INTERNAL_ERROR;
    upload->temporary = media_directory(root, UPLOAD_TMP_DIR);
    upload->assets = media_directory(root, UPLOAD_ASSET_DIR);
    /* Đồng bộ entry thư mục con trước khi nhận upload, kể cả thư mục còn lại từ BEGIN lỗi trước. */
    const int synced = upload->temporary >= 0 && upload->assets >= 0 ? fsync(root) : -1;
    close(root);
    /* Dừng trước khi tạo tệp nếu thiếu thư mục hoặc chưa đồng bộ được thư mục gốc. */
    if (synced != 0) return APP_INTERNAL_ERROR;
    /* Bước 2: Thử tối đa 8 ID ngẫu nhiên để tạo tệp tạm độc quyền bằng O_EXCL/O_NOFOLLOW. */
    for (int attempt = 0; attempt < 8; ++attempt) {
        random_id(upload->id);
        upload->file = openat(upload->temporary, upload->id, O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        /* Chỉ sinh lại ID khi trùng tên. Thử lại với ID khác không khắc phục được lỗi quyền hoặc lỗi đĩa. */
        if (upload->file >= 0 || errno != EEXIST) break;
    }
    /* Khi hết lượt thử hoặc gặp lỗi khác trùng tên, trả lỗi để bên gọi dọn tài nguyên đã mở. */
    /* Bước 3: Đọc device/inode bằng fstat và lưu vào upload để các bước dọn/xuất bản kiểm tra đúng tệp. */
    if (upload->file < 0) return APP_INTERNAL_ERROR;
    struct stat info;
    /* Cần lưu thiết bị và inode để nhận diện đúng tệp khi công bố hoặc dọn dẹp. */
    if (fstat(upload->file, &info)) return APP_INTERNAL_ERROR;
    upload->device = info.st_dev; upload->inode = info.st_ino;
    return APP_OK;
}

/**
 * @brief Tạo bản sao trạng thái upload gồm ID, số byte tiếp theo, tổng kích thước và hạn dùng để trả tiến độ
 *   cho client.
 * @param[in] upload Giá trị lượt tải tệp lên do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode upload_state(const BankUpload *upload, BankUploadState *out)
{
    /* Bước 1: Sao chép next_offset, byte_size, expires_at sang DTO tạm. */
    BankUploadState result = {.next_offset = upload->next_offset, .byte_size = upload->byte_size, .expires_at = upload->expires_at};
    /* Bước 2: Tạo bản sao upload_id; chỉ bàn giao BankUploadState khi sao chép thành công. */
    AppErrorCode code = bank_media_copy((StringView){upload->id, strlen(upload->id)}, &result.upload_id);
    if (code == APP_OK) *out = result;
    return code;
}

/**
 * @brief Mở giao dịch đọc hoặc ghi và xác minh admin cho thao tác upload, đồng thời kiểm tra thời gian hết
 *   hạn không tràn miền số; thành công giữ giao dịch mở.
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in,out] registry Giá trị bảng đăng ký của bên gọi, được cập nhật trong lượt này.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[in] write Giá trị ghi do bên gọi truyền vào.
 * @param[in] session Bản ghi phiên đang được lưu trong SQLite do bên gọi cung cấp.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode authorize_upload(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
                                    int64_t now, bool write, SessionRecord *session, AppError *error)
{
    /* Bước 1: Yêu cầu registry tồn tại rồi mở giao dịch và xác minh admin/phiên qua bank_media_authorize. */
    if (!registry) return bank_error(error, APP_INVALID_STATE);
    AppErrorCode code = bank_media_authorize(services, context, now, write, session, error);
    /* Nếu cộng thời gian chờ sẽ vượt giới hạn số của giao thức, hoàn tác giao dịch vừa mở. */
    /* Bước 2: Kiểm tra now+idle_timeout không tràn miền số an toàn; nếu tràn thì rollback và trả lỗi payload. */
    if (code == APP_OK && now > NQ_MAX_SAFE_INTEGER - registry->limits.idle_timeout_seconds) {
        code = APP_INVALID_PAYLOAD; database_rollback(services->db);
    }
    return bank_error(error, code);
}

/**
 * @brief Dọn lượt hết hạn rồi tìm upload theo ID, kiểm tra hạn dùng và quyền sở hữu bằng user_id/session_id
 *   của phiên đã xác thực.
 * @param[in,out] registry Giá trị bảng đăng ký của bên gọi, được cập nhật trong lượt này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] session Bản ghi phiên đang được lưu trong SQLite do bên gọi cung cấp.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_FORBIDDEN khi người gọi không có quyền; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
static AppErrorCode find_upload(BankUploadRegistry *registry, StringView id, const SessionRecord *session,
                               int64_t now, BankUpload **out)
{
    /* Bước 1: Dọn các upload hết hạn và kiểm tra độ dài upload_id. */
    bank_upload_expire(registry, now);
    /* Từ chối ID sai độ dài trước khi so sánh đúng UPLOAD_ID_CHARS byte. */
    if (!id.data || id.length != UPLOAD_ID_CHARS) return APP_INVALID_STATE;
    /* Bước 2: Tìm slot theo ID, từ chối slot hết hạn hoặc thuộc user/session khác. */
    for (size_t i = 0; i < registry->limits.maximum_uploads; ++i) {
        BankUpload *upload = &registry->items[i];
        if (upload->id[0] && !memcmp(upload->id, id.data, id.length)) {
            /* ID hết hạn không còn dùng được. Cả người dùng và phiên phải trùng để một lần đăng nhập khác không thể ghi tiếp. */
            if (now >= upload->expires_at) return APP_INVALID_STATE;
            if (upload->user_id != session->user_id || upload->session_id != session->id) return APP_FORBIDDEN;
            /* Bước 3: Chỉ bàn giao con trỏ slot khi cả thời hạn và quyền sở hữu hợp lệ; không có slot trả lỗi trạng thái. */
            *out = upload; return APP_OK;
        }
    }
    return APP_INVALID_STATE;
}

/**
 * @brief Bắt đầu lượt upload của admin: kiểm tra MIME và dung lượng khai báo, tìm slot trống, tạo tệp tạm và
 *   trả trạng thái ban đầu.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_BEGIN → handle_bank_upload_begin() → upload_handler() → service_bank_upload_begin() → open_upload()
 *
 * Mở tệp tạm sau khi xác minh phiên admin. Metadata được ghi ở BANK_UPLOAD_FINISH.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in,out] registry Giá trị bảng đăng ký của bên gọi, được cập nhật trong lượt này.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn; APP_SERVER_BUSY khi server hoặc DB đang
 *   bận; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_bank_upload_begin(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    const BankUploadInput *input, int64_t now, BankUploadState *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    SessionRecord session = {0};
    AppErrorCode code = authorize_upload(services, context, registry, now, false, &session, error);
    /* Dừng trước khi đặt chỗ hoặc tạo tệp nếu bước kiểm tra quyền thất bại. */
    if (code != APP_OK) return code;
    const char *mime = input ? supported_mime(input->kind, input->media_type) : NULL;
    /* Phân biệt khai báo sai với tệp hợp lệ nhưng vượt giới hạn dung lượng của server. */
    if (!input || !mime || input->byte_size < 1 || input->byte_size > NQ_MAX_SAFE_INTEGER) code = APP_INVALID_PAYLOAD;
    else if (input->byte_size > registry->limits.maximum_file_bytes) code = APP_PAYLOAD_TOO_LARGE;
    code = bank_media_end(services->db, code, error);
    if (code != APP_OK) return code;
    bank_upload_expire(registry, now);
    BankUpload *slot = NULL;
    for (size_t i = 0; i < registry->limits.maximum_uploads; ++i)
        if (!registry->items[i].id[0]) { slot = &registry->items[i]; break; }
    /* Không ghi đè lượt tải đang chạy. Client có thể thử lại sau khi một vị trí được giải phóng. */
    if (!slot) return bank_error(error, APP_SERVER_BUSY);
    BankUpload upload = {.file = -1, .temporary = -1, .assets = -1, .user_id = session.user_id,
        .session_id = session.id, .byte_size = input->byte_size, .kind = input->kind,
        .expires_at = now + registry->limits.idle_timeout_seconds};
    /* Bước 1: đánh dấu local để mọi đường lỗi đều đóng descriptor được mở một phần. */
    upload.id[0] = 'x'; memcpy(upload.mime, mime, strlen(mime) + 1);
    code = open_upload(services->config, &upload);
    BankUploadState result = {0};
    if (code == APP_OK) code = upload_state(&upload, &result);
    /* Bước 2: chỉ công bố slot và output sau khi file/DTO đều sẵn sàng. */
    if (code == APP_OK) { *slot = upload; *out = result; }
    else release_upload(&upload);
    return bank_error(error, code);
}

/**
 * @brief Ghi tuần tự một đoạn byte vào tệp upload sau khi xác minh chủ phiên và offset; chỉ cập nhật tiến độ,
 *   gia hạn khi ghi đủ đoạn.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_CHUNK → handle_bank_upload_chunk() → upload_handler() → service_bank_upload_chunk() → find_upload() → pwrite()
 *
 * Ghi từng phần vào tệp tạm sau khi kiểm tra phiên, chủ tải lên và offset.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in,out] registry Giá trị bảng đăng ký của bên gọi, được cập nhật trong lượt này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] offset Vị trí bắt đầu đọc hoặc ghi, tính từ đầu dữ liệu liên quan.
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
AppErrorCode service_bank_upload_chunk(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView id, int64_t offset, const unsigned char *bytes, size_t length, int64_t now,
    BankUploadState *out, AppError *error)
{
    /* Thiếu nơi nhận tiến độ thì dừng trước khi đụng đến tệp, tránh ghi thành công mà không trả được offset. */
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    SessionRecord session = {0}; BankUpload *upload = NULL;
    AppErrorCode code = authorize_upload(services, context, registry, now, false, &session, error);
    /* Không có quyền hoặc phiên không hợp lệ thì trả lỗi trước khi tra cứu lượt tải. */
    if (code != APP_OK) return code;
    code = find_upload(registry, id, &session, now, &upload);
    /* Chỉ đọc con trỏ upload khi tìm thấy lượt tải. Từ chối phần rỗng, quá lớn, sai vị trí hoặc vượt số byte còn lại. */
    if (code == APP_OK && (!bytes || !length || length > NQ_MAX_ASSET_CHUNK_BYTES || offset != upload->next_offset
        || (int64_t)length > upload->byte_size - upload->next_offset)) code = APP_INVALID_PAYLOAD;
    /* Đóng giao dịch kiểm tra quyền trước khi ghi đĩa. Nếu kiểm tra hoặc kết thúc giao dịch lỗi, giữ nguyên tệp và offset. */
    code = bank_media_end(services->db, code, error);
    if (code != APP_OK) return code;
    BankUploadState result = {0};
    code = upload_state(upload, &result);
    /* Chưa ghi byte nào nên lỗi tạo kết quả tạm không làm thay đổi offset hoặc hủy lượt tải. */
    if (code != APP_OK) return bank_error(error, code);
    /* Bước 1: xử lý EINTR/ghi một phần; lỗi I/O hủy slot vì byte trên đĩa có thể đã thay đổi. */
    size_t written = 0;
    while (written < length) {
        ssize_t count = pwrite(upload->file, bytes + written, length - written, (off_t)(offset + (int64_t)written));
        /* EINTR cho biết lần gọi này chưa ghi byte nào. Thử lại tại cùng vị trí, giữ phần đã ghi ở các lần trước. */
        if (count < 0 && errno == EINTR) continue;
        /* Giá trị âm là lỗi khác, còn 0 nghĩa là không tiến thêm được. Dừng để tránh lặp vô hạn. */
        if (count <= 0) { code = APP_INTERNAL_ERROR; break; }
        /* pwrite có thể chỉ ghi một phần. Lần sau chỉ ghi số byte còn thiếu, dịch cả con trỏ dữ liệu và vị trí ghi. */
        written += (size_t)count;
    }
    /* Bước 2: tiến độ/thời hạn chỉ đổi sau ghi đủ; không tự retry chunk đã được xác nhận. */
    /* Nếu ghi lỗi sau một phần chunk, phải bỏ kết quả tạm và hủy lượt tải để không dùng lại tệp dở. */
    if (code == APP_OK) {
        upload->next_offset += (int64_t)length;
        upload->expires_at = now + registry->limits.idle_timeout_seconds;
        result.next_offset = upload->next_offset; result.expires_at = upload->expires_at; *out = result;
    } else { bank_upload_state_free(&result); release_upload(upload); }
    return bank_error(error, code);
}

/**
 * @brief Đọc đủ số byte yêu cầu tại một vị trí trong tệp để kiểm tra hoặc băm dữ liệu; thử lại khi bị ngắt và
 *   báo lỗi nếu đọc thiếu.
 * @param[in] fd Descriptor socket hoặc tệp đang mở do hệ điều hành cấp.
 * @param[in] offset Vị trí bắt đầu đọc hoặc ghi, tính từ đầu dữ liệu liên quan.
 * @param[in,out] buffer Bộ đệm do bên gọi chuẩn bị; số byte dùng được xác định bởi tham số đi
 *   kèm.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode header_at(int fd, off_t offset, unsigned char *buffer, size_t length)
{
    /* Bước 1: Đọc lặp bằng pread, thử lại khi EINTR; EOF sớm hoặc lỗi đọc khác trả lỗi nội bộ. */
    size_t used = 0;
    while (used < length) {
        ssize_t count = pread(fd, buffer + used, length - used, offset + (off_t)used);
        /* Khi bị ngắt, đọc lại từ byte còn thiếu. EOF sớm hoặc lỗi khác khiến phần đầu tệp không đủ để nhận diện. */
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return APP_INTERNAL_ERROR;
        used += (size_t)count;
    }
    /* Bước 2: Trả APP_OK sau khi đã nhận đủ length byte. */
    return APP_OK;
}

/**
 * @brief Kiểm tra các bit nhận diện và trường version/layer/bitrate/sample-rate của header MPEG audio để hỗ
 *   trợ nhận diện tệp MP3.
 * @param[in] p Chuỗi hoặc dãy byte <code>p</code> do bên gọi cung cấp.
 * @return true khi điều kiện kiểm tra trong hàm được thỏa; false khi điều kiện không đúng.
 */
static bool mpeg_header(const unsigned char *p)
{
    /* Bước 1: Kiểm tra sync MPEG và các bit version/layer hợp lệ trong hai byte đầu. Loại bitrate và sample-rate dành riêng/không hợp lệ ở byte tiếp theo, trả kết quả kết hợp. */
    return p[0] == 0xff && (p[1] & 0xe0) == 0xe0 && (p[1] & 0x18) != 0x08 && (p[1] & 6)
        && (p[2] & 0xf0) != 0 && (p[2] & 0xf0) != 0xf0 && (p[2] & 0x0c) != 0x0c;
}

/**
 * @brief Đọc chữ ký định dạng trong tệp upload để nhận diện MIME thực; phân biệt tệp không nhận diện được với
 *   lỗi đọc tệp.
 * @param[in] upload Giá trị lượt tải tệp lên do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode detect_mime(const BankUpload *upload, const char **out)
{
    /* Bước 1: Xóa out và đọc tối đa 32 byte đầu từ tệp upload. */
    *out = NULL;
    unsigned char p[32] = {0};
    size_t count = upload->byte_size < (int64_t)sizeof p ? (size_t)upload->byte_size : sizeof p;
    AppErrorCode code = header_at(upload->file, 0, p, count);
    /* Phân biệt lỗi đọc với trường hợp đọc được nhưng không nhận diện được định dạng. */
    if (code != APP_OK) return code;
    /* Bước 2: Nhận diện chữ ký các định dạng ảnh và WAV/FLAC/MPEG; với Ogg đọc thêm phần đầu codec hỗ trợ. */
    if (count >= 24 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8) && !memcmp(p + 8, "\0\0\0\rIHDR", 8)
        && (p[16] || p[17] || p[18] || p[19]) && (p[20] || p[21] || p[22] || p[23])) *out = "image/png";
    else if (count >= 4 && p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff && p[3] != 0 && p[3] != 0xff) *out = "image/jpeg";
    else if (count >= 13 && (!memcmp(p, "GIF87a", 6) || !memcmp(p, "GIF89a", 6)) && (p[6] || p[7]) && (p[8] || p[9])) *out = "image/gif";
    else if (count >= 16 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WEBP", 4)
        && (!memcmp(p + 12, "VP8 ", 4) || !memcmp(p + 12, "VP8L", 4) || !memcmp(p + 12, "VP8X", 4))) *out = "image/webp";
    else if (count >= 12 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WAVE", 4)) *out = "audio/wav";
    else if (count >= 28 && !memcmp(p, "OggS", 4) && p[4] == 0 && p[26] > 0) {
        unsigned char codec[8];
        if (upload->byte_size >= 27 + p[26] + (int64_t)sizeof codec) {
            code = header_at(upload->file, (off_t)(27 + p[26]), codec, sizeof codec);
            if (code != APP_OK) return code;
            if (!memcmp(codec, "OpusHead", 8) || !memcmp(codec, "\x01vorbis", 7) || !memcmp(codec, "Speex   ", 8))
                *out = "audio/ogg";
        }
    }
    else if (count >= 8 && !memcmp(p, "fLaC", 4)) *out = "audio/flac";
    else if (count >= 4 && mpeg_header(p)) *out = "audio/mpeg";
    /* Bước 3: Với ID3, tính offset sau tag rồi kiểm tra MPEG header; không nhận diện được giữ out=NULL, lỗi đọc được trả riêng. */
    else if (count >= 10 && !memcmp(p, "ID3", 3) && p[3] >= 2 && p[3] <= 4 && p[4] != 0xff
        && !(p[6] & 0x80) && !(p[7] & 0x80) && !(p[8] & 0x80) && !(p[9] & 0x80)) {
        int64_t offset = 10 + ((int64_t)p[6] << 21) + ((int64_t)p[7] << 14) + ((int64_t)p[8] << 7) + p[9];
        if (p[3] == 4 && (p[5] & 0x10)) offset += 10;
        if (offset <= upload->byte_size - 4) {
            code = header_at(upload->file, (off_t)offset, p, 4);
            if (code != APP_OK) return code;
            if (mpeg_header(p)) *out = "audio/mpeg";
        }
    }
    return APP_OK;
}

/**
 * @brief Kiểm tra tệp upload đúng tệp sở hữu, đúng kích thước và MIME khai báo; đọc từng đoạn để tính SHA-256
 *   và dựng metadata thực tế.
 * @param[in] upload Giá trị lượt tải tệp lên do bên gọi truyền vào.
 * @param[in,out] metadata Giá trị thông tin mô tả của bên gọi, được cập nhật trong lượt này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode inspect_file(const BankUpload *upload, AssetMetadata *metadata)
{
    /* Bước 1: kiểm tra inode/kích thước thật rồi đối chiếu MIME đã nhận diện từ header. */
    struct stat info;
    /* Từ chối tệp đã bị thay thế. Sai độ dài khai báo là lỗi dữ liệu đầu vào. */
    if (fstat(upload->file, &info) || !S_ISREG(info.st_mode) || info.st_dev != upload->device || info.st_ino != upload->inode)
        return APP_INTERNAL_ERROR;
    if (info.st_size != upload->byte_size) return APP_INVALID_PAYLOAD;
    const char *mime = NULL;
    AppErrorCode code = detect_mime(upload, &mime);
    if (code != APP_OK) return code;
    /* Không chấp nhận MIME client tự khai nếu nội dung tệp không xác nhận được loại đó. */
    if (!mime || strcmp(mime, upload->mime)) return APP_INVALID_PAYLOAD;
    unsigned char buffer[49152], hash[crypto_hash_sha256_BYTES];
    crypto_hash_sha256_state state;
    /* Nếu khởi tạo, cập nhật hoặc kết thúc băm thất bại, không công bố metadata thiếu giá trị kiểm tra. */
    if (crypto_hash_sha256_init(&state)) return APP_INTERNAL_ERROR;
    int64_t offset = 0;
    /* Bước 2: đọc từng block cố định để băm cả tệp, kể cả file lớn, không cấp phát theo byte_size. */
    while (offset < upload->byte_size) {
        size_t length = upload->byte_size - offset < (int64_t)sizeof buffer
            ? (size_t)(upload->byte_size - offset) : sizeof buffer;
        code = header_at(upload->file, (off_t)offset, buffer, length);
        if (code != APP_OK) return code;
        if (crypto_hash_sha256_update(&state, buffer, (unsigned long long)length)) return APP_INTERNAL_ERROR;
        offset += (int64_t)length;
    }
    if (crypto_hash_sha256_final(&state, hash)) return APP_INTERNAL_ERROR;
    /* Bước 3: lưu hash hex/kích thước thực vào DTO mới; không dùng metadata do client tự tính. */
    sodium_bin2hex(metadata->sha256, sizeof metadata->sha256, hash, sizeof hash);
    metadata->kind = upload->kind; metadata->byte_size = upload->byte_size;
    return bank_media_copy((StringView){mime, strlen(mime)}, &metadata->media_type);
}

/**
 * @brief Công bố tệp upload thành tên asset mới bằng hard link không ghi đè, đồng thời đồng bộ tệp và thư mục
 *   trước khi lưu metadata.
 * @param[in,out] upload Giá trị lượt tải tệp lên của bên gọi, được cập nhật trong lượt này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode publish_file(BankUpload *upload)
{
    /* Dừng trước khi tạo liên kết công khai nếu dữ liệu tệp chưa được đồng bộ xuống đĩa. */
    /* Bước 1: fsync tệp rồi xác minh lại tên tạm là tệp thường có device/inode ban đầu. */
    if (fsync(upload->file)) return APP_INTERNAL_ERROR;
    struct stat source;
    /* Kiểm tra lại tên tệp tạm ngay trước khi tạo liên kết để tránh công bố nhầm tệp đã bị thay thế. */
    if (fstatat(upload->temporary, upload->id, &source, AT_SYMLINK_NOFOLLOW) || !S_ISREG(source.st_mode)
        || source.st_dev != upload->device || source.st_ino != upload->inode) return APP_INTERNAL_ERROR;
    /* Bước 2: Thử tối đa 8 tên ngẫu nhiên để hard link sang assets mà không ghi đè tệp có sẵn. */
    for (int attempt = 0; attempt < 8; ++attempt) {
        random_id(upload->name);
        if (!linkat(upload->temporary, upload->id, upload->assets, upload->name, 0))
            /* Bước 3: Khi tạo link thành công, fsync thư mục assets rồi trả kết quả đồng bộ. */
            return fsync(upload->assets) ? APP_INTERNAL_ERROR : APP_OK;
        /* Chỉ thử tên khác khi đích đã tồn tại. Xóa tên bị trùng khỏi trạng thái để không dọn nhầm tệp của lượt khác. */
        if (errno != EEXIST) return APP_INTERNAL_ERROR;
        upload->name[0] = 0;
    }
    return APP_INTERNAL_ERROR;
}

/**
 * @brief Hoàn tất upload đủ byte bằng cách kiểm tra tệp, công bố và lưu metadata trong giao dịch ghi; giữ
 *   upload nếu gửi FINISH sớm, dọn lượt khi đã vào giai đoạn hoàn tất.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_FINISH → handle_bank_upload_finish() → upload_handler() → service_bank_upload_finish() → inspect_file() → publish_file() → repo_bank_insert_asset_tx() → repo_bank_find_asset_tx()
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in,out] registry Giá trị bảng đăng ký của bên gọi, được cập nhật trong lượt này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INVALID_STATE khi trạng thái hiện tại không cho phép; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode service_bank_upload_finish(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView id, int64_t now, AssetMetadata *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    SessionRecord session = {0}; BankUpload *upload = NULL;
    AppErrorCode code = authorize_upload(services, context, registry, now, true, &session, error);
    if (code != APP_OK) return code;
    code = find_upload(registry, id, &session, now, &upload);
    /* Bước 1: FINISH sớm chỉ báo sai trạng thái, giữ upload để caller gửi phần còn thiếu. */
    if (code == APP_OK && upload->next_offset != upload->byte_size) code = APP_INVALID_STATE;
    if (code != APP_OK) return bank_media_end(services->db, code, error);
    AssetAccess version = {0}; AssetMetadata result = {0};
    /* Bước 2: xác minh file thực và hoàn tất file mới trước khi INSERT metadata. */
    code = inspect_file(upload, &version.metadata);
    if (code == APP_OK) code = publish_file(upload);
    char key[sizeof UPLOAD_ASSET_DIR + UPLOAD_ID_CHARS + 1];
    if (code == APP_OK) {
        int length = snprintf(key, sizeof key, "%s/%s", UPLOAD_ASSET_DIR, upload->name);
        code = bank_media_copy((StringView){upload->name, strlen(upload->name)}, &version.metadata.id);
        if (code == APP_OK) code = bank_media_copy((StringView){key, (size_t)length}, &version.storage_key);
    }
    if (code == APP_OK) code = repo_bank_insert_asset_tx(services->db, &version, &result, error);
    code = bank_media_end(services->db, code, error);
    /* Bước 3: rollback dọn đúng file mới; COMMIT thành công giữ phiên bản mãi, hủy registry không đụng nó. */
    if (code != APP_OK) { (void)unlink_owned(upload->assets, upload->name, upload); asset_metadata_free(&result); }
    else *out = result;
    asset_access_free(&version); release_upload(upload);
    return bank_error(error, code);
}

/**
 * @brief Hủy lượt upload chưa hoàn tất của đúng phiên admin sở hữu: xóa tệp tạm và giải phóng slot khi xóa
 *   thành công.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_ABORT → handle_bank_upload_abort() → upload_handler() → service_bank_upload_abort() → find_upload() → unlink_owned() → release_upload()
 *
 * Hủy tệp tạm và giải phóng lượt tải sau khi kiểm tra phiên và quyền sở hữu.
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in,out] registry Giá trị bảng đăng ký của bên gọi, được cập nhật trong lượt này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] now Thời gian UTC theo giây, server dùng để kiểm hạn phiên hoặc hạn bài.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_bank_upload_abort(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView id, int64_t now, AppError *error)
{
    /* Bước 1: Xác minh quyền/phiên upload, tìm slot đúng chủ sở hữu rồi kết thúc giao dịch đọc. */
    SessionRecord session = {0}; BankUpload *upload = NULL;
    AppErrorCode code = authorize_upload(services, context, registry, now, false, &session, error);
    if (code != APP_OK) return code;
    code = find_upload(registry, id, &session, now, &upload);
    code = bank_media_end(services->db, code, error);
    /* Nếu chưa xóa được tệp, giữ lượt tải để còn thông tin dọn lại và báo lỗi cho client. */
    /* Bước 2: Khi thành công, xóa tệp tạm đúng inode và release slot; lỗi xóa trả lỗi nội bộ, giữ slot để xử lý tiếp. */
    if (code == APP_OK && !unlink_owned(upload->temporary, upload->id, upload)) code = APP_INTERNAL_ERROR;
    if (code == APP_OK) release_upload(upload);
    return bank_error(error, code);
}
