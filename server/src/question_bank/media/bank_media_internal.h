/* T09.2.6 - Đinh Văn Phạm Việt: tiện ích riêng cho metadata và upload media admin. */
#ifndef NIHONQUIZ_BANK_MEDIA_INTERNAL_H
#define NIHONQUIZ_BANK_MEDIA_INTERNAL_H
#include "../bank_internal.h"

bool bank_media_text(StringView text);
AppErrorCode bank_media_copy(StringView text, OwnedString *out);
AppErrorCode bank_media_authorize(ServiceContext *, const RequestContext *, int64_t now, bool write,
                                 SessionRecord *out, AppError *);
AppErrorCode bank_media_end(sqlite3 *, AppErrorCode, AppError *);
AppErrorCode bank_media_metadata_fits(const AssetMetadata *);
AppErrorCode bank_media_chunk_fits(const BankAssetChunk *);
#endif
