#include "../exam/exam_internal.h"
#include "assets.h"
#include "router.h"

AppErrorCode handle_get_asset(ServiceContext *services, const RequestContext *context,
    const ProtocolRequest *request, int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{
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
    AppErrorCode code = exam_get_asset(services, context, &in, now, &chunk, events, error);
    if (code == APP_OK)
        code = exam_respond(request, json_pack("{s:I,s:s%,s:I,s:I,s:s%,s:b}",
            "exam_id",(json_int_t)chunk.exam_id,"asset_id",chunk.asset_id.data,chunk.asset_id.length,
            "offset",(json_int_t)chunk.offset,"byte_size",(json_int_t)chunk.byte_size,
            "data_base64",chunk.data_base64.data,chunk.data_base64.length,"eof",(int)chunk.eof), now, out, error);
    asset_chunk_free(&chunk);
    return code;
}
