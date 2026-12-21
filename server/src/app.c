#define _POSIX_C_SOURCE 200809L

#include "service_context.h"

#include "database.h"
#include "net.h"
#include "question_bank.h"

#include <signal.h>
#include <stdlib.h>

struct Application {
    ServerConfig config;
    ServiceContext services;
    TlsContext *tls;
    NetServer *network;
    bool ran;
};

AppErrorCode app_init(const ServerConfig *config, Application **out, AppError *error)
{
    Application *app = calloc(1, sizeof *app);
    const char *message = "Cannot allocate server application";
    AppErrorCode code = APP_INTERNAL_ERROR;
    if (app == NULL) goto fail;

    code = config_copy(config, &app->config);
    if (code != APP_OK) goto fail;
    app->services.config = &app->config;

    code = logger_open(&app->config, &app->services.logger, error);
    if (code != APP_OK) {
        app_shutdown(&app);
        return code;
    }

    app->services.db = database_open(app->config.database_path.data);
    if (app->services.db == NULL) {
        code = APP_INTERNAL_ERROR;
        message = "Cannot initialize server database";
        logger_write(app->services.logger, LOG_ERROR, LOG_APPLICATION, NULL,
                     (StringView){ "database_open_failed", sizeof "database_open_failed" - 1 });
        goto fail;
    }

    code = session_registry_create(&app->services.sessions, error);
    if (code != APP_OK) {
        app_shutdown(&app);
        return code;
    }

    code = bank_upload_registry_create(&NQ_BANK_UPLOAD_DEFAULT_LIMITS, &app->services.bank_uploads, error);
    if (code != APP_OK) {
        app_shutdown(&app);
        return code;
    }

    if (app->config.certificate_path.data != NULL || app->config.private_key_path.data != NULL) {
        code = tls_context_create(&app->config, &app->tls, error);
        if (code == APP_OK)
            code = net_server_listen(&app->config, &app->services, app->tls, &app->network, error);
        if (code != APP_OK) {
            app_shutdown(&app);
            return code;
        }
    }

    *out = app;
    app_error_set(error, APP_OK);
    return APP_OK;

fail:
    app_shutdown(&app);
    if (error != NULL) *error = (AppError){ .code = code, .message = message };
    return code;
}

static volatile sig_atomic_t stop_requested;

static void request_stop(int signal)
{
    (void)signal;
    stop_requested = 1;
}

static AppErrorCode run_network(Application *app, AppError *error)
{
    struct sigaction stop = { .sa_handler = request_stop };
    struct sigaction ignore = { .sa_handler = SIG_IGN };
    struct sigaction previous[3];
    const int signals[] = { SIGINT, SIGTERM, SIGPIPE };
    size_t installed = 0;
    AppErrorCode code = APP_OK;
    sigemptyset(&stop.sa_mask);
    sigemptyset(&ignore.sa_mask);
    stop_requested = 0;
    for (; installed < sizeof signals / sizeof signals[0]; ++installed) {
        if (sigaction(signals[installed], installed == 2 ? &ignore : &stop, &previous[installed]) != 0) {
            code = APP_INTERNAL_ERROR;
            app_error_set(error, code);
            if (error != NULL) error->message = "Cannot configure server shutdown signals";
            break;
        }
    }
    if (code == APP_OK) {
        code = logger_write(app->services.logger, LOG_INFO, LOG_APPLICATION, NULL,
                            (StringView){ "server_listening", sizeof "server_listening" - 1 });
        if (code != APP_OK) {
            app_error_set(error, code);
            if (error != NULL) error->message = "Cannot write listener startup log";
        }
    }
    while (code == APP_OK && !stop_requested)
        code = net_server_run_once(app->network, 1000, error);

    net_server_destroy(&app->network);
    while (installed > 0) {
        --installed;
        sigaction(signals[installed], &previous[installed], NULL);
    }
    return code;
}

AppErrorCode app_run(Application *app, AppError *error)
{
    if (app == NULL || app->ran) {
        app_error_set(error, APP_INVALID_STATE);
        return APP_INVALID_STATE;
    }
    app->ran = true;
    AppErrorCode code = logger_write(app->services.logger, LOG_INFO, LOG_APPLICATION, NULL,
                                     (StringView){ "server_ready", sizeof "server_ready" - 1 });
    app_error_set(error, code);
    if (code != APP_OK && error != NULL) error->message = "Cannot write server startup log";
    if (code == APP_OK && app->network != NULL) return run_network(app, error);
    return code;
}

void app_shutdown(Application **value)
{
    if (value == NULL || *value == NULL) return;
    Application *app = *value;
    net_server_destroy(&app->network);
    tls_context_destroy(&app->tls);
    bank_upload_registry_destroy(&app->services.bank_uploads);
    session_registry_destroy(&app->services.sessions);
    if (app->services.db != NULL) {
        sqlite3_close_v2(app->services.db);
        logger_write(app->services.logger, LOG_INFO, LOG_APPLICATION, NULL,
                     (StringView){ "server_stopped", sizeof "server_stopped" - 1 });
    }
    logger_close(&app->services.logger);
    config_free(&app->config);
    free(app);
    *value = NULL;
}
