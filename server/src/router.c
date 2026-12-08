#include "router.h"
#include "service_context.h"

AppErrorCode router_rejection(const RequestContext *context, const ProtocolRequest *request)
{
    if (!context->hello_complete && request->action != ACTION_HELLO) return APP_HANDSHAKE_REQUIRED;
    if (request->action == ACTION_UNKNOWN) return APP_UNKNOWN_ACTION;
    if (request->action == ACTION_HELLO && context->hello_complete) return APP_INVALID_STATE;
    if (request->action != ACTION_HELLO && request->action != ACTION_PING &&
        request->action != ACTION_REGISTER && request->action != ACTION_LOGIN &&
        request->action != ACTION_RESUME_SESSION && !context->has_session) return APP_AUTH_REQUIRED;
    return APP_OK;
}

AppErrorCode router_dispatch(ServiceContext *services, const RequestContext *context,
                             const ProtocolRequest *request, int64_t now,
                             ProtocolResponse *out, EventBatch *events, AppError *error)
{
    AppErrorCode code = router_rejection(context, request);
    if (code == APP_OK) {
        if (request->action == ACTION_HELLO) return handle_hello(services, context, request, now, out, events, error);
        if (request->action == ACTION_PING) return handle_ping(services, context, request, now, out, events, error);
        if (request->action == ACTION_LIST_TOPICS)
            return handle_list_topics(services, context, request, now, out, events, error);
        if (request->action == ACTION_LIST_QUESTION_TYPES)
            return handle_list_question_types(services, context, request, now, out, events, error);

        /* T07 and later tasks register their handlers when their services are available. */
        code = APP_INTERNAL_ERROR;
    }
    app_error_set(error, code);
    if (code == APP_INTERNAL_ERROR && error != NULL) error->message = "Action is not available yet";
    return code;
}
