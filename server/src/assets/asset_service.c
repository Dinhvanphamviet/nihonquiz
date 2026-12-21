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

static int open_asset(StringView root, const OwnedString *key)
{
    if (!root.data || !root.length || memchr(root.data, 0, root.length) ||
        !key->data || !key->length || memchr(key->data, 0, key->length) ||
        memchr(key->data, '\\', key->length)) return -1;
    OwnedString directory = {0}, relative = {0};
    int fd = -1;
    if (!exam_copy(&directory, root.data, root.length) ||
        !exam_copy(&relative, key->data, key->length)) goto done;
    fd = open(directory.data, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    /* Walk from the trusted root descriptor, rejecting links and dot components. */
    for (char *part = relative.data; fd >= 0;) {
        char *separator = strchr(part, '/');
        if (separator) *separator = '\0';
        int next = -1;
        if (*part && strcmp(part, ".") && strcmp(part, ".."))
            next = openat(fd, part, O_RDONLY | O_NOFOLLOW | O_CLOEXEC |
                          (separator ? O_DIRECTORY : O_NONBLOCK));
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

AppErrorCode asset_read_chunk(StringView root, const AssetAccess *asset, int64_t offset,
                              int64_t length, AssetChunkData *out, AppError *error)
{
    if (!asset || !out || !asset->metadata.id.data || offset < 0 || offset > asset->metadata.byte_size ||
        length < 1 || length > NQ_MAX_ASSET_CHUNK_BYTES) return exam_error(error, APP_INVALID_PAYLOAD);
    int fd = open_asset(root, &asset->storage_key);
    if (fd < 0) return exam_error(error, APP_ASSET_NOT_FOUND);
    struct stat info;
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size != asset->metadata.byte_size) {
        close(fd);
        return exam_error(error, APP_ASSET_NOT_FOUND);
    }
    int64_t remaining = asset->metadata.byte_size - offset;
    size_t wanted = (size_t)(remaining < length ? remaining : length);
    unsigned char buffer[NQ_MAX_ASSET_CHUNK_BYTES];
    size_t received = 0;
    while (received < wanted) {
        ssize_t n = pread(fd, buffer + received, wanted - received, (off_t)(offset + (int64_t)received));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        received += (size_t)n;
    }
    close(fd);
    if (received != wanted) return exam_error(error, APP_ASSET_NOT_FOUND);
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

AppErrorCode exam_get_asset(ServiceContext *services, const RequestContext *context, const AssetChunkInput *in,
                            int64_t now, AssetChunk *out, EventBatch *events, AppError *error)
{
    if (!in || !out || !exam_events_ready(events) || in->offset < 0 || in->length < 1 ||
        in->length > NQ_MAX_ASSET_CHUNK_BYTES || !services || !services->config)
        return exam_error(error, APP_INVALID_PAYLOAD);
    EventBatch pending = {0};
    int64_t user = 0;
    AppErrorCode code = exam_begin_owned(services, context, in->exam_id, now, &user, &pending);
    if (code != APP_OK) return exam_error(error, code);
    AssetAccess asset = {0};
    SectionWindow part = {0};
    code = in->review ? exam_require_practice_review_tx(services, user, in->exam_id)
        : exam_require_active_section_tx(services, user, in->exam_id, now, &part, NULL);
    if (code == APP_OK)
        code = asset_find_for_section_tx(services, in->exam_id, part.section.position, in->asset_id, &asset);
    code = exam_finish_request(services, in->exam_id, now, code, &pending, events, error);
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
