/*
 * Tệp: assets.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: Kiểu dữ liệu và API kiểm tra quyền, tra cứu, đọc media theo từng chunk.
 * Server cấp media từ snapshot đúng quyền/phần thi; Việt tải và hiển thị ở client.
 */

#ifndef NIHONQUIZ_ASSETS_H
#define NIHONQUIZ_ASSETS_H
#include "content.h"
#include "events.h"
#define NQ_MAX_ASSET_CHUNK_BYTES 49152u
typedef struct { int64_t exam_id; StringView asset_id; int64_t offset, length; bool review; } AssetChunkInput;
typedef struct { AssetMetadata metadata; OwnedString storage_key; } AssetAccess;

typedef struct {
    OwnedString asset_id; int64_t offset, byte_size;
    OwnedString data_base64; bool eof;
} AssetChunkData;
typedef struct {
    int64_t exam_id; OwnedString asset_id; int64_t offset, byte_size;
    OwnedString data_base64; bool eof;
} AssetChunk;

/** @brief Tìm tệp media <code>authorized</code>. */
AppErrorCode service_asset_find_authorized_tx(ServiceContext *, const RequestContext *, int64_t exam_id,
                                      StringView asset_id, int64_t now, AssetAccess *out, AppError *);
AppErrorCode asset_read_chunk(StringView media_root, const AssetAccess *, int64_t offset,
                              int64_t length, AssetChunkData *out, AppError *);
/** @brief Kiểm quyền rồi đọc một đoạn ảnh hoặc audio trong bản đề. */
AppErrorCode service_exam_get_asset(ServiceContext *, const RequestContext *, const AssetChunkInput *,
                            int64_t now, AssetChunk *out, EventBatch *events, AppError *);
void asset_access_free(AssetAccess *value);
void asset_chunk_data_free(AssetChunkData *value);
void asset_chunk_free(AssetChunk *value);
#endif
