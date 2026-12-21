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

/** Sinh ID độc lập, không mang token đăng nhập hoặc tên file phía client. */
static void random_id(char out[UPLOAD_ID_CHARS + 1])
{
    unsigned char bytes[UPLOAD_ID_BYTES]; randombytes_buf(bytes, sizeof bytes);
    sodium_bin2hex(out, UPLOAD_ID_CHARS + 1, bytes, sizeof bytes);
}

/** Chỉ xóa đường dẫn còn trỏ đúng inode mà upload sở hữu, không xóa tệp thay thế hoặc symlink. */
static bool unlink_owned(int directory, const char *name, const BankUpload *upload)
{
    struct stat info;
    if (directory < 0 || !*name) return true;
    if (fstatat(directory, name, &info, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT;
    if (!S_ISREG(info.st_mode) || info.st_dev != upload->device || info.st_ino != upload->inode) return true;
    return !unlinkat(directory, name, 0) || errno == ENOENT;
}

/** Dọn duy nhất tệp tạm đang sở hữu; tuyệt đối không xóa phiên bản asset đã đăng ký. */
static void release_upload(BankUpload *upload)
{
    if (!upload->id[0]) return;
    (void)unlink_owned(upload->temporary, upload->id, upload);
    if (upload->file >= 0) close(upload->file);
    if (upload->temporary >= 0) close(upload->temporary);
    if (upload->assets >= 0) close(upload->assets);
    *upload = (BankUpload){0};
}

/** Khởi tạo registry một luồng, chỉ giữ tối đa maximum_uploads slot, chưa mở thư mục media. */
AppErrorCode bank_upload_registry_create(const BankUploadLimits *limits, BankUploadRegistry **out, AppError *error)
{
    if (!limits || !out || *out || limits->maximum_file_bytes < 1 || limits->maximum_file_bytes > NQ_MAX_SAFE_INTEGER
        || limits->idle_timeout_seconds < 1 || limits->idle_timeout_seconds > NQ_MAX_SAFE_INTEGER
        || !limits->maximum_uploads || limits->maximum_uploads > SIZE_MAX / sizeof(BankUpload))
        return bank_error(error, APP_INVALID_PAYLOAD);
    if (sodium_init() < 0) return bank_error(error, APP_INTERNAL_ERROR);
    BankUploadRegistry *registry = calloc(1, sizeof *registry);
    if (!registry) return bank_error(error, APP_INTERNAL_ERROR);
    registry->items = calloc(limits->maximum_uploads, sizeof *registry->items);
    if (!registry->items) { free(registry); return bank_error(error, APP_INTERNAL_ERROR); }
    registry->limits = *limits; *out = registry;
    return bank_error(error, APP_OK);
}

/** App caller hủy khi shutdown; gọi lặp an toàn, dọn tệp tạm của registry đang sống. */
void bank_upload_registry_destroy(BankUploadRegistry **value)
{
    if (!value || !*value) return;
    BankUploadRegistry *registry = *value;
    for (size_t i = 0; i < registry->limits.maximum_uploads; ++i) release_upload(&registry->items[i]);
    free(registry->items); free(registry); *value = NULL;
}

/** Dọn slot hết hạn theo Unix giây; không quét/xóa tệp từ registry cũ hoặc asset đã đăng ký. */
void bank_upload_expire(BankUploadRegistry *registry, int64_t now)
{
    if (!registry || now < 0 || now > NQ_MAX_SAFE_INTEGER) return;
    for (size_t i = 0; i < registry->limits.maximum_uploads; ++i)
        if (registry->items[i].id[0] && now >= registry->items[i].expires_at
            && unlink_owned(registry->items[i].temporary, registry->items[i].id, &registry->items[i]))
            release_upload(&registry->items[i]);
}

/** Bộ định dạng V1 được nhận diện từ header thực; không thực thi/giải mã nội dung media. */
static const char *supported_mime(AssetKind kind, StringView mime)
{
    static const char *const images[] = {"image/png", "image/jpeg", "image/gif", "image/webp"};
    static const char *const audio[] = {"audio/wav", "audio/mpeg", "audio/ogg", "audio/flac"};
    const char *const *values = kind == ASSET_IMAGE ? images : audio;
    if ((kind != ASSET_IMAGE && kind != ASSET_AUDIO) || !mime.data) return NULL;
    if (kind == ASSET_AUDIO) {
        if ((mime.length == 11 && !memcmp(mime.data, "audio/x-wav", 11))
            || (mime.length == 10 && !memcmp(mime.data, "audio/wave", 10))) return "audio/wav";
        if (mime.length == 12 && !memcmp(mime.data, "audio/x-flac", 12)) return "audio/flac";
        if (mime.length == 9 && !memcmp(mime.data, "audio/mp3", 9)) return "audio/mpeg";
    }
    for (size_t i = 0; i < 4; ++i)
        if (mime.length == strlen(values[i]) && !memcmp(mime.data, values[i], mime.length)) return values[i];
    return NULL;
}

/** Tạo/mở thư mục con cố định; từ chối symlink và thư mục không phải directory. */
static int media_directory(int root, const char *name)
{
    if (mkdirat(root, name, 0700) && errno != EEXIST) return -1;
    return openat(root, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
}

/** Tạo file O_EXCL trong gốc tin cậy, giữ descriptor thư mục để không dùng lại đường dẫn client. */
static AppErrorCode open_upload(const ServerConfig *config, BankUpload *upload)
{
    if (!config || !bank_media_text((StringView){config->media_root.data, config->media_root.length})) return APP_INVALID_STATE;
    int root = open(config->media_root.data, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) return APP_INTERNAL_ERROR;
    upload->temporary = media_directory(root, UPLOAD_TMP_DIR);
    upload->assets = media_directory(root, UPLOAD_ASSET_DIR);
    /* Đồng bộ entry thư mục con trước khi nhận upload, kể cả thư mục còn lại từ BEGIN lỗi trước. */
    const int synced = upload->temporary >= 0 && upload->assets >= 0 ? fsync(root) : -1;
    close(root);
    if (synced != 0) return APP_INTERNAL_ERROR;
    for (int attempt = 0; attempt < 8; ++attempt) {
        random_id(upload->id);
        upload->file = openat(upload->temporary, upload->id, O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (upload->file >= 0 || errno != EEXIST) break;
    }
    if (upload->file < 0) return APP_INTERNAL_ERROR;
    struct stat info;
    if (fstat(upload->file, &info)) return APP_INTERNAL_ERROR;
    upload->device = info.st_dev; upload->inode = info.st_ino;
    return APP_OK;
}

/** Dựng output độc lập trước khi thay đổi trạng thái/tệp để lỗi cấp phát không mất tiến độ đã xác nhận. */
static AppErrorCode upload_state(const BankUpload *upload, BankUploadState *out)
{
    BankUploadState result = {.next_offset = upload->next_offset, .byte_size = upload->byte_size, .expires_at = upload->expires_at};
    AppErrorCode code = bank_media_copy((StringView){upload->id, strlen(upload->id)}, &result.upload_id);
    if (code == APP_OK) *out = result;
    return code;
}

/** Xác minh phiên/admin và chốt snapshot đọc; caller upload không giữ transaction giữa các chunk. */
static AppErrorCode authorize_upload(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
                                    int64_t now, bool write, SessionRecord *session, AppError *error)
{
    if (!registry) return bank_error(error, APP_INVALID_STATE);
    AppErrorCode code = bank_media_authorize(services, context, now, write, session, error);
    if (code == APP_OK && now > NQ_MAX_SAFE_INTEGER - registry->limits.idle_timeout_seconds) {
        code = APP_INVALID_PAYLOAD; database_rollback(services->db);
    }
    return bank_error(error, code);
}

/** Sau xác minh DB, tra ID trong registry và kiểm chủ bằng session thật, không dùng snapshot context. */
static AppErrorCode find_upload(BankUploadRegistry *registry, StringView id, const SessionRecord *session,
                               int64_t now, BankUpload **out)
{
    bank_upload_expire(registry, now);
    if (!id.data || id.length != UPLOAD_ID_CHARS) return APP_INVALID_STATE;
    for (size_t i = 0; i < registry->limits.maximum_uploads; ++i) {
        BankUpload *upload = &registry->items[i];
        if (upload->id[0] && !memcmp(upload->id, id.data, id.length)) {
            if (now >= upload->expires_at) return APP_INVALID_STATE;
            if (upload->user_id != session->user_id || upload->session_id != session->id) return APP_FORBIDDEN;
            *out = upload; return APP_OK;
        }
    }
    return APP_INVALID_STATE;
}

/** BEGIN xác minh quyền, dung lượng và slot trước khi tạo tệp; không nhận tên file/đường dẫn client. */
AppErrorCode bank_upload_begin(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    const BankUploadInput *input, int64_t now, BankUploadState *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    SessionRecord session = {0};
    AppErrorCode code = authorize_upload(services, context, registry, now, false, &session, error);
    if (code != APP_OK) return code;
    const char *mime = input ? supported_mime(input->kind, input->media_type) : NULL;
    if (!input || !mime || input->byte_size < 1 || input->byte_size > NQ_MAX_SAFE_INTEGER) code = APP_INVALID_PAYLOAD;
    else if (input->byte_size > registry->limits.maximum_file_bytes) code = APP_PAYLOAD_TOO_LARGE;
    code = bank_media_end(services->db, code, error);
    if (code != APP_OK) return code;
    bank_upload_expire(registry, now);
    BankUpload *slot = NULL;
    for (size_t i = 0; i < registry->limits.maximum_uploads; ++i)
        if (!registry->items[i].id[0]) { slot = &registry->items[i]; break; }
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

/** CHUNK nhận byte đã giải mã; đúng offset, không giữ cả file trong RAM và chỉ gia hạn khi ghi đủ. */
AppErrorCode bank_upload_write_chunk(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView id, int64_t offset, const unsigned char *bytes, size_t length, int64_t now,
    BankUploadState *out, AppError *error)
{
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    SessionRecord session = {0}; BankUpload *upload = NULL;
    AppErrorCode code = authorize_upload(services, context, registry, now, false, &session, error);
    if (code != APP_OK) return code;
    code = find_upload(registry, id, &session, now, &upload);
    if (code == APP_OK && (!bytes || !length || length > NQ_MAX_ASSET_CHUNK_BYTES || offset != upload->next_offset
        || (int64_t)length > upload->byte_size - upload->next_offset)) code = APP_INVALID_PAYLOAD;
    code = bank_media_end(services->db, code, error);
    if (code != APP_OK) return code;
    BankUploadState result = {0};
    code = upload_state(upload, &result);
    if (code != APP_OK) return bank_error(error, code);
    /* Bước 1: xử lý EINTR/ghi một phần; lỗi I/O hủy slot vì byte trên đĩa có thể đã thay đổi. */
    size_t written = 0;
    while (written < length) {
        ssize_t count = pwrite(upload->file, bytes + written, length - written, (off_t)(offset + (int64_t)written));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { code = APP_INTERNAL_ERROR; break; }
        written += (size_t)count;
    }
    /* Bước 2: tiến độ/thời hạn chỉ đổi sau ghi đủ; không tự retry chunk đã được xác nhận. */
    if (code == APP_OK) {
        upload->next_offset += (int64_t)length;
        upload->expires_at = now + registry->limits.idle_timeout_seconds;
        result.next_offset = upload->next_offset; result.expires_at = upload->expires_at; *out = result;
    } else { bank_upload_state_free(&result); release_upload(upload); }
    return bank_error(error, code);
}

/** Đọc đúng vùng đã kiểm kích thước; EIO/EOF bất ngờ là lỗi server, EINTR được thử lại. */
static AppErrorCode header_at(int fd, off_t offset, unsigned char *buffer, size_t length)
{
    size_t used = 0;
    while (used < length) {
        ssize_t count = pread(fd, buffer + used, length - used, offset + (off_t)used);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return APP_INTERNAL_ERROR;
        used += (size_t)count;
    }
    return APP_OK;
}

/** MPEG audio frame có version/layer/bitrate/sample-rate không phải giá trị reserved. */
static bool mpeg_header(const unsigned char *p)
{
    return p[0] == 0xff && (p[1] & 0xe0) == 0xe0 && (p[1] & 0x18) != 0x08 && (p[1] & 6)
        && (p[2] & 0xf0) != 0 && (p[2] & 0xf0) != 0xf0 && (p[2] & 0x0c) != 0x0c;
}

/** Phân biệt lỗi đọc với định dạng không nhận diện: APP_OK + out=NULL chỉ có nghĩa không khớp MIME. */
static AppErrorCode detect_mime(const BankUpload *upload, const char **out)
{
    *out = NULL;
    unsigned char p[32] = {0};
    size_t count = upload->byte_size < (int64_t)sizeof p ? (size_t)upload->byte_size : sizeof p;
    AppErrorCode code = header_at(upload->file, 0, p, count);
    if (code != APP_OK) return code;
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

/** FINISH tự đọc file, so kích thước và băm streaming bằng thư viện có sẵn, không tin hash client. */
static AppErrorCode inspect_file(const BankUpload *upload, AssetMetadata *metadata)
{
    /* Bước 1: kiểm tra inode/kích thước thật rồi đối chiếu MIME đã nhận diện từ header. */
    struct stat info;
    if (fstat(upload->file, &info) || !S_ISREG(info.st_mode) || info.st_dev != upload->device || info.st_ino != upload->inode)
        return APP_INTERNAL_ERROR;
    if (info.st_size != upload->byte_size) return APP_INVALID_PAYLOAD;
    const char *mime = NULL;
    AppErrorCode code = detect_mime(upload, &mime);
    if (code != APP_OK) return code;
    if (!mime || strcmp(mime, upload->mime)) return APP_INVALID_PAYLOAD;
    unsigned char buffer[49152], hash[crypto_hash_sha256_BYTES];
    crypto_hash_sha256_state state;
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

/** Công bố bằng hard link tên mới, không ghi đè; fsync thư mục trước khi INSERT DB. */
static AppErrorCode publish_file(BankUpload *upload)
{
    if (fsync(upload->file)) return APP_INTERNAL_ERROR;
    struct stat source;
    if (fstatat(upload->temporary, upload->id, &source, AT_SYMLINK_NOFOLLOW) || !S_ISREG(source.st_mode)
        || source.st_dev != upload->device || source.st_ino != upload->inode) return APP_INTERNAL_ERROR;
    for (int attempt = 0; attempt < 8; ++attempt) {
        random_id(upload->name);
        if (!linkat(upload->temporary, upload->id, upload->assets, upload->name, 0))
            return fsync(upload->assets) ? APP_INTERNAL_ERROR : APP_OK;
        if (errno != EEXIST) return APP_INTERNAL_ERROR;
        upload->name[0] = 0;
    }
    return APP_INTERNAL_ERROR;
}

/** FINISH giữ transaction ghi trong phép kiểm tra/đăng ký; mọi lỗi sau tra upload sẽ hủy file mới. */
AppErrorCode bank_upload_finish(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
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
    if (code == APP_OK) code = bank_asset_insert_tx(services->db, &version, &result, error);
    code = bank_media_end(services->db, code, error);
    /* Bước 3: rollback dọn đúng file mới; COMMIT thành công giữ phiên bản mãi, hủy registry không đụng nó. */
    if (code != APP_OK) { (void)unlink_owned(upload->assets, upload->name, upload); asset_metadata_free(&result); }
    else *out = result;
    asset_access_free(&version); release_upload(upload);
    return bank_error(error, code);
}

/** ABORT chỉ chủ phiên upload, giữ nguyên asset đã đăng ký; ID đã hoàn tất/hết hạn trả INVALID_STATE. */
AppErrorCode bank_upload_abort(ServiceContext *services, const RequestContext *context, BankUploadRegistry *registry,
    StringView id, int64_t now, AppError *error)
{
    SessionRecord session = {0}; BankUpload *upload = NULL;
    AppErrorCode code = authorize_upload(services, context, registry, now, false, &session, error);
    if (code != APP_OK) return code;
    code = find_upload(registry, id, &session, now, &upload);
    code = bank_media_end(services->db, code, error);
    if (code == APP_OK && !unlink_owned(upload->temporary, upload->id, upload)) code = APP_INTERNAL_ERROR;
    if (code == APP_OK) release_upload(upload);
    return bank_error(error, code);
}
