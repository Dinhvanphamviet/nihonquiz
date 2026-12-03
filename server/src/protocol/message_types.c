#include "protocol.h"
#include <stdlib.h>
#include <string.h>

const char *protocol_action_string(ProtocolAction action)
{
    switch (action) {
#define NQ_ACTION_CASE(name) case ACTION_##name: return #name;
    NQ_ACTIONS(NQ_ACTION_CASE)
#undef NQ_ACTION_CASE
    default: return NULL;
    }
}
ProtocolAction protocol_action_parse(StringView action)
{
    if (action.data == NULL) return ACTION_UNKNOWN;
#define NQ_ACTION_PARSE(name) \
    if (action.length == sizeof(#name) - 1 && memcmp(action.data, #name, action.length) == 0) return ACTION_##name;
    NQ_ACTIONS(NQ_ACTION_PARSE)
#undef NQ_ACTION_PARSE
    return ACTION_UNKNOWN;
}
void protocol_request_free(ProtocolRequest *value)
{
    if (value == NULL) return;
    json_decref(value->payload);
    *value = (ProtocolRequest){0};
}
void protocol_response_free(ProtocolResponse *value)
{
    if (value == NULL) return;
    json_decref(value->payload);
    *value = (ProtocolResponse){0};
}
/** Giải phóng dữ liệu sở hữu theo loại event và đặt payload về 0. @param value Payload khác NULL, thuộc bên gọi. */
static void event_payload_free(EventPayload *value)
{
    if (value->type == EVENT_ATTEMPT_SUBMITTED) result_free(&value->data.attempt_submitted);
    *value = (EventPayload){0};
}
void protocol_event_free(ProtocolEvent *value)
{
    if (value == NULL) return;
    event_payload_free(&value->payload);
    *value = (ProtocolEvent){0};
}
void event_batch_free(EventBatch *value)
{
    if (value == NULL) return;
    if (value->items != NULL) {
        for (size_t i = 0; i < value->count; ++i) event_payload_free(&value->items[i].payload);
    }
    free(value->items);
    *value = (EventBatch){0};
}
