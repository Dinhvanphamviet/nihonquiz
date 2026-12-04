#include "router.h"

AppErrorCode handle_hello(ServiceContext *services, const RequestContext *context,
                          const ProtocolRequest *request, int64_t now,
                          ProtocolResponse *out, EventBatch *events, AppError *error)
{
    (void)services;
    (void)context;
    (void)events;
    json_t *payload = json_pack("{s:i,s:i,s:i,s:i}",
                               "protocol_version", NQ_PROTOCOL_VERSION,
                               "max_frame_bytes", (int)NQ_MAX_FRAME_BYTES,
                               "heartbeat_interval_seconds", NQ_HEARTBEAT_SECONDS,
                               "idle_timeout_seconds", NQ_IDLE_TIMEOUT_SECONDS);
    if (payload == NULL) {
        app_error_set(error, APP_INTERNAL_ERROR);
        return APP_INTERNAL_ERROR;
    }
    const AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}

AppErrorCode handle_ping(ServiceContext *services, const RequestContext *context,
                         const ProtocolRequest *request, int64_t now,
                         ProtocolResponse *out, EventBatch *events, AppError *error)
{
    (void)services;
    (void)context;
    (void)events;
    json_t *payload = json_object();
    if (payload == NULL) {
        app_error_set(error, APP_INTERNAL_ERROR);
        return APP_INTERNAL_ERROR;
    }
    const AppErrorCode code = protocol_build_success(request, payload, now, out, error);
    json_decref(payload);
    return code;
}
